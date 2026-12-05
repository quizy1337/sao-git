// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoSkillComponent.h"

#include "Audio/SaoAudioSubsystem.h"

#include "AbilitySystemComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Curves/RichCurve.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameplayAbilitySpec.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Haptics/HapticFeedbackEffect_Base.h"
#include "Haptics/HapticFeedbackEffect_Curve.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "Skills/SaoBladeTrailComponent.h"
#include "Skills/SaoCrossStrikeAbility.h"
#include "Skills/SaoCrossWaveActor.h"
#include "Skills/SaoMotionSlotComponent.h"
#include "Skills/SaoScabbardActor.h"
#include "Skills/SaoSkillChargeAbility.h"
#include "Skills/SaoSkillSelfTestComponent.h"
#include "Skills/SaoSkillTags.h"
#include "Skills/SaoSwordLungeAbility.h"
#include "Skills/SaoWeaponActor.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "Inventory/SaoInventoryComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoSkills, Log, All);

namespace
{
	const TCHAR* const GSkillsSection = TEXT("SaoVR.Skills");
	const TCHAR* const GDefaultWeaponMesh = TEXT("/Game/Skills/Weapons/SM_SaoTestSword.SM_SaoTestSword");
	const TCHAR* const GDefaultHaptic = TEXT("/Game/XRFramework/Haptics/PistolFireHapticEffect.PistolFireHapticEffect");
	const TCHAR* const GDefaultReadySound = TEXT("/Game/SaoAssets/Audio/Skills/S_Skill_Ready.S_Skill_Ready");
	const TCHAR* const GDefaultDashSound = TEXT("/Game/SaoAssets/Audio/Skills/S_Skill_Dash.S_Skill_Dash");
	const TCHAR* const GDefaultChargeSound = TEXT("/Game/SaoAssets/Audio/Skills/S_Skill_Charge.S_Skill_Charge");

	ESaoWeaponSlotAnchor ParseAnchor(const FString& Value)
	{
		if (Value.Equals(TEXT("BladeMid"), ESearchCase::IgnoreCase))
		{
			return ESaoWeaponSlotAnchor::BladeMid;
		}
		if (Value.Equals(TEXT("BladeTip"), ESearchCase::IgnoreCase))
		{
			return ESaoWeaponSlotAnchor::BladeTip;
		}
		return ESaoWeaponSlotAnchor::Grip;
	}

	ESaoSlotSkill ParseSlotSkill(const FString& Value, const FName SlotName)
	{
		const FString Trimmed = Value.TrimStartAndEnd();
		if (Trimmed.Equals(TEXT("CrossStrike"), ESearchCase::IgnoreCase)
			|| Trimmed.Equals(TEXT("Cross"), ESearchCase::IgnoreCase))
		{
			return ESaoSlotSkill::CrossStrike;
		}
		if (Trimmed.Equals(TEXT("Lunge"), ESearchCase::IgnoreCase))
		{
			return ESaoSlotSkill::Lunge;
		}
		if (Trimmed.Equals(TEXT("None"), ESearchCase::IgnoreCase))
		{
			return ESaoSlotSkill::None;
		}

		// Фолбэк по стороне, если 4-е поле в ini опущено.
		return SlotName.ToString().StartsWith(TEXT("Left")) ? ESaoSlotSkill::CrossStrike : ESaoSlotSkill::Lunge;
	}

	ESaoSlotTriggerMode ParseTriggerMode(const FString& Value)
	{
		const FString Trimmed = Value.TrimStartAndEnd();
		if (Trimmed.Equals(TEXT("MotionOnly"), ESearchCase::IgnoreCase))
		{
			return ESaoSlotTriggerMode::MotionOnly;
		}
		return ESaoSlotTriggerMode::RequireTrigger;
	}

	const TCHAR* SkillToString(ESaoSlotSkill Skill)
	{
		switch (Skill)
		{
		case ESaoSlotSkill::Lunge: return TEXT("Lunge");
		case ESaoSlotSkill::CrossStrike: return TEXT("CrossStrike");
		default: return TEXT("None");
		}
	}

	FString DescribeSlots(const USaoMotionSlotComponent* SlotsComp, const FSaoSkillSettings& Settings)
	{
		if (!SlotsComp || SlotsComp->Slots.Num() == 0)
		{
			return FString(TEXT("  (слоты не настроены)"));
		}

		FString Out;
		for (int32 Index = 0; Index < SlotsComp->Slots.Num(); ++Index)
		{
			const FSaoMotionSlot& Slot = SlotsComp->Slots[Index];

			bool bHasNearest = false;
			float NearestGapCm = 0.0f;
			FName NearestName = NAME_None;
			for (int32 Other = 0; Other < SlotsComp->Slots.Num(); ++Other)
			{
				if (Other == Index)
				{
					continue;
				}

				const float GapCm = Slot.GetPlayerBoxGapCm(SlotsComp->Slots[Other]);
				if (!bHasNearest || GapCm < NearestGapCm)
				{
					bHasNearest = true;
					NearestGapCm = GapCm;
					NearestName = SlotsComp->Slots[Other].SlotName;
				}
			}

			const FVector SizeCm = Slot.GetSizeCm();
			Out += FString::Printf(
				TEXT("  [%d] %-12s скилл=%-11s центр=(%.1f, %.1f, %.1f) r_xy=%.1f см | %.0fx%.0fx%.0f | курок=%s | ближайший '%s' %.1f см\n"),
				Index, *Slot.SlotName.ToString(), SkillToString(Slot.Skill),
				Slot.Center.X, Slot.Center.Y, Slot.Center.Z, Slot.GetHorizontalRadiusCm(),
				SizeCm.X, SizeCm.Y, SizeCm.Z,
				Slot.TriggerMode == ESaoSlotTriggerMode::RequireTrigger ? TEXT("ДА") : TEXT("нет"),
				*NearestName.ToString(), NearestGapCm);
		}

		Out += FString::Printf(
			TEXT("  контракт: слотов %d | полуразмер %.1f–%.1f см | диагональ r=%.1f±%.1f см | порог курка %.2f/%.2f\n"),
			Settings.RequiredSlotCount, Settings.SlotCubeHalfSizeMinCm, Settings.SlotCubeHalfSizeMaxCm,
			Settings.SlotDiagonalDistCm, Settings.SlotDiagonalToleranceCm,
			Settings.TriggerActivationThreshold, Settings.TriggerReleaseThreshold);
		return Out;
	}
}

USaoSkillComponent::USaoSkillComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	ChargeAbilityClass = USaoSkillChargeAbility::StaticClass();
	LungeAbilityClass = USaoSwordLungeAbility::StaticClass();
	CrossStrikeAbilityClass = USaoCrossStrikeAbility::StaticClass();
	WeaponClass = ASaoWeaponActor::StaticClass();
	ScabbardClass = ASaoScabbardActor::StaticClass();
}

void USaoSkillComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CrossWaveSecondTimerHandle);
	}

	if (Scabbard)
	{
		Scabbard->UnsheathWeapon(/*bPlaySound=*/false);
		Scabbard->Destroy();
		Scabbard = nullptr;
	}

	if (Weapon)
	{
		Weapon->Destroy();
		Weapon = nullptr;
	}

	if (AbilitySystem.IsValid())
	{
		if (ChargeAbilityHandle.IsValid())
		{
			AbilitySystem->ClearAbility(ChargeAbilityHandle);
		}
		if (LungeAbilityHandle.IsValid())
		{
			AbilitySystem->ClearAbility(LungeAbilityHandle);
		}
		if (CrossStrikeAbilityHandle.IsValid())
		{
			AbilitySystem->ClearAbility(CrossStrikeAbilityHandle);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void USaoSkillComponent::Initialize(UAbilitySystemComponent* InASC, USceneComponent* InLeftHand, USceneComponent* InRightHand,
	USceneComponent* FrameOrigin, USceneComponent* FrameFacing, USaoMotionSlotComponent* InMotionSlots)
{
	AbilitySystem = InASC;
	PlayerOrigin = FrameOrigin;
	PlayerFacing = FrameFacing;
	LeftHand = InLeftHand;
	RightHand = InRightHand;
	MotionSlots = InMotionSlots;

	LoadSettings();

	if (USaoMotionSlotComponent* Slots = MotionSlots.Get())
	{
		Slots->SetPlayerFrame(FrameOrigin, FrameFacing);
		Slots->AnchorMode = SlotAnchorMode;
		Slots->SpeedSmoothingWindow = SlotSpeedSmoothing;
		Slots->SetTriggerThresholds(Settings.TriggerActivationThreshold, Settings.TriggerReleaseThreshold);
		if (ParsedSlots.Num() > 0)
		{
			Slots->Slots = ParsedSlots;
		}
	}

	SpawnWeapon();
	SpawnScabbard();
	// Предзагружаем Niagara-ассет серповидных волн на старте, чтобы при первом Двойном ударе
	// не было задержки загрузки меша/материала и вторая волна вылетела ровно через +300 мс.
	ASaoCrossWaveActor::PreloadNiagaraSystem();

	if (USaoMotionSlotComponent* Slots = MotionSlots.Get())
	{
		Slots->SetWeapon(Weapon);
	}

	GrantAbilities();

	UE_LOG(LogSaoSkills, Log, TEXT("Motion-слоты (система игрока: X вперёд, Y вправо, Z от пола):\n%s"),
		*DescribeSlots(MotionSlots.Get(), Settings));

	UE_LOG(LogSaoSkills, Log, TEXT("Скиллы готовы: заряд %.2f с, порог взмаха %.0f см/с, слотов %d, курок>=%.2f, двойной удар %.0f%%x2 (+%.0f мс), путь>=%.0f см"),
		Settings.ChargeDuration, Settings.FastExitSpeed,
		MotionSlots.IsValid() ? MotionSlots->Slots.Num() : 0,
		Settings.TriggerActivationThreshold,
		Settings.CrossStrikeDamageMultiplier * 100.0f,
		Settings.CrossWaveSecondDelaySec * 1000.0f,
		Settings.CrossSwingMinPathCm);
}

void USaoSkillComponent::ReloadSettings()
{
	const FSaoSkillSettings Before = Settings;
	LoadSettings();

	if (USaoMotionSlotComponent* Slots = MotionSlots.Get())
	{
		Slots->AnchorMode = SlotAnchorMode;
		Slots->SpeedSmoothingWindow = SlotSpeedSmoothing;
		Slots->SetTriggerThresholds(Settings.TriggerActivationThreshold, Settings.TriggerReleaseThreshold);
		if (ParsedSlots.Num() > 0)
		{
			Slots->Slots = ParsedSlots;
		}
	}

	ApplySettingsToWeapon();

	if (Scabbard)
	{
		Scabbard->LoadSettings();
	}

	UE_LOG(LogSaoSkills, Log, TEXT("Motion-слоты после перечитывания настроек:\n%s"),
		*DescribeSlots(MotionSlots.Get(), Settings));

	UE_LOG(LogSaoSkills, Log, TEXT("Настройки перечитаны: заряд %.2f -> %.2f с, порог %.0f -> %.0f см/с"),
		Before.ChargeDuration, Settings.ChargeDuration, Before.FastExitSpeed, Settings.FastExitSpeed);
}

void USaoSkillComponent::LoadSettings()
{
	GConfig->GetFloat(GSkillsSection, TEXT("TriggerActivationThreshold"), Settings.TriggerActivationThreshold, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("TriggerReleaseThreshold"), Settings.TriggerReleaseThreshold, GGameIni);
	Settings.TriggerActivationThreshold = FMath::Clamp(Settings.TriggerActivationThreshold, 0.05f, 1.0f);
	Settings.TriggerReleaseThreshold = FMath::Clamp(Settings.TriggerReleaseThreshold, 0.01f, Settings.TriggerActivationThreshold);

	GConfig->GetFloat(GSkillsSection, TEXT("ChargeDuration"), Settings.ChargeDuration, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("FastExitSpeed"), Settings.FastExitSpeed, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("SwingTipSpeed"), Settings.SwingTipSpeed, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("ChargeHapticPeriod"), Settings.ChargeHapticPeriod, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("ChargeHapticStartScale"), Settings.ChargeHapticStartScale, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("ChargeHapticEndScale"), Settings.ChargeHapticEndScale, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("ReadyPulseDuration"), Settings.ReadyPulseDuration, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("ReadyPulseScale"), Settings.ReadyPulseScale, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("ChargeShakeAmplitude"), Settings.ChargeShakeAmplitude, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("ChargeShakeFrequency"), Settings.ChargeShakeFrequency, GGameIni);

	GConfig->GetFloat(GSkillsSection, TEXT("LungeDistance"), Settings.LungeDistance, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("LungeSpeed"), Settings.LungeSpeed, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("LungeHitboxWidthScale"), Settings.LungeHitboxWidthScale, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("BladeDamage"), Settings.BladeDamage, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("IgnitionFadeOutTime"), Settings.IgnitionFadeOutTime, GGameIni);

	GConfig->GetFloat(GSkillsSection, TEXT("TrailMinTipSpeed"), Settings.TrailMinTipSpeed, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("TrailLifeTime"), Settings.TrailLifeTime, GGameIni);
	GConfig->GetInt(GSkillsSection, TEXT("TrailMaxSamples"), Settings.TrailMaxSamples, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("TrailFadePower"), Settings.TrailFadePower, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("TrailLengthFraction"), Settings.TrailLengthFraction, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("TrailEdgeSoftness"), Settings.TrailEdgeSoftness, GGameIni);

	GConfig->GetFloat(GSkillsSection, TEXT("CrossStrikeDamageMultiplier"), Settings.CrossStrikeDamageMultiplier, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossStrikeWindowSeconds"), Settings.CrossStrikeWindowSeconds, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossSwingMinPathCm"), Settings.CrossSwingMinPathCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossSwingMinDropCm"), Settings.CrossSwingMinDropCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossSwingMinHorizCm"), Settings.CrossSwingMinHorizCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossSwingMinSpeedMps"), Settings.CrossSwingMinSpeedMps, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossSwingMaxGapSec"), Settings.CrossSwingMaxGapSec, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossSwingRechamberSpeedMps"), Settings.CrossSwingRechamberSpeedMps, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossWaveSecondDelaySec"), Settings.CrossWaveSecondDelaySec, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossWaveDistanceCm"), Settings.CrossWaveDistanceCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossWaveDurationSeconds"), Settings.CrossWaveDurationSeconds, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossWaveRadiusCm"), Settings.CrossWaveRadiusCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossWaveHalfHeightCm"), Settings.CrossWaveHalfHeightCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossWaveHeightCm"), Settings.CrossWaveHeightCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossWaveStartForwardCm"), Settings.CrossWaveStartForwardCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("CrossWaveSpeedMps"), Settings.CrossWaveSpeedMps, GGameIni);

	Settings.CrossStrikeDamageMultiplier = FMath::Max(Settings.CrossStrikeDamageMultiplier, 0.1f);
	Settings.CrossSwingMinPathCm = FMath::Max(Settings.CrossSwingMinPathCm, 10.0f);
	Settings.CrossWaveSecondDelaySec = FMath::Max(Settings.CrossWaveSecondDelaySec, 0.01f);

	FString AnchorText;
	GConfig->GetString(GSkillsSection, TEXT("SlotAnchor"), AnchorText, GGameIni);
	if (!AnchorText.IsEmpty())
	{
		SlotAnchorMode = ParseAnchor(AnchorText);
	}
	GConfig->GetFloat(GSkillsSection, TEXT("SlotSpeedSmoothing"), SlotSpeedSmoothing, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("MeshScale"), MeshScale, GGameIni);
	float GripX = static_cast<float>(GripOffset.X);
	float GripY = static_cast<float>(GripOffset.Y);
	float GripZ = static_cast<float>(GripOffset.Z);
	GConfig->GetFloat(GSkillsSection, TEXT("GripOffsetX"), GripX, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("GripOffsetY"), GripY, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("GripOffsetZ"), GripZ, GGameIni);
	GripOffset = FVector(GripX, GripY, GripZ);

	float GripPitch = static_cast<float>(GripRotation.Pitch);
	float GripYaw = static_cast<float>(GripRotation.Yaw);
	float GripRoll = static_cast<float>(GripRotation.Roll);
	GConfig->GetFloat(GSkillsSection, TEXT("GripPitch"), GripPitch, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("GripYaw"), GripYaw, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("GripRoll"), GripRoll, GGameIni);
	GripRotation = FRotator(GripPitch, GripYaw, GripRoll);

	GConfig->GetFloat(GSkillsSection, TEXT("GrabDistance"), GrabDistanceCm, GGameIni);
	float RestX = static_cast<float>(WeaponRestOffset.X);
	float RestY = static_cast<float>(WeaponRestOffset.Y);
	float RestZ = static_cast<float>(WeaponRestOffset.Z);
	GConfig->GetFloat(GSkillsSection, TEXT("WeaponRestX"), RestX, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("WeaponRestY"), RestY, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("WeaponRestZ"), RestZ, GGameIni);
	WeaponRestOffset = FVector(RestX, RestY, RestZ);

	WeaponMeshPath = GDefaultWeaponMesh;
	GConfig->GetString(GSkillsSection, TEXT("WeaponMesh"), WeaponMeshPath, GGameIni);

	int32 IgnitionSlot = 1;
	GConfig->GetInt(GSkillsSection, TEXT("IgnitionSlot"), IgnitionSlot, GGameIni);
	IgnitionMaterialSlot = IgnitionSlot;

	// Слоты: Имя|центр X,Y,Z|полуразмеры X,Y,Z[|Lunge|RequireTrigger]
	TArray<FSaoMotionSlot> IniSlots;
	TArray<FString> SlotLines;
	GConfig->GetArray(GSkillsSection, TEXT("Slots"), SlotLines, GGameIni);
	for (const FString& Line : SlotLines)
	{
		TArray<FString> Parts;
		Line.ParseIntoArray(Parts, TEXT("|"), /*InCullEmpty=*/true);
		if (Parts.Num() < 3)
		{
			UE_LOG(LogSaoSkills, Warning, TEXT("Слот скилла: строка %s не разобрана (нужно Имя|центр X,Y,Z|полуразмеры X,Y,Z[|Skill|Trigger])"),
				*Line);
			continue;
		}

		FSaoMotionSlot Slot;
		Slot.SlotName = FName(*Parts[0].TrimStartAndEnd());

		TArray<FString> CenterParts;
		Parts[1].ParseIntoArray(CenterParts, TEXT(","), true);
		if (CenterParts.Num() == 3)
		{
			Slot.Center = FVector(FCString::Atof(*CenterParts[0]), FCString::Atof(*CenterParts[1]), FCString::Atof(*CenterParts[2]));
		}

		TArray<FString> ExtentParts;
		Parts[2].ParseIntoArray(ExtentParts, TEXT(","), true);
		if (ExtentParts.Num() == 3)
		{
			Slot.Extent = FVector(FCString::Atof(*ExtentParts[0]), FCString::Atof(*ExtentParts[1]), FCString::Atof(*ExtentParts[2]));
		}

		Slot.Skill = (Parts.Num() >= 4)
			? ParseSlotSkill(Parts[3], Slot.SlotName)
			: ParseSlotSkill(TEXT(""), Slot.SlotName);
		Slot.TriggerMode = (Parts.Num() >= 5)
			? ParseTriggerMode(Parts[4])
			: ESaoSlotTriggerMode::RequireTrigger;

		IniSlots.Add(Slot);
	}

	ParsedSlots = (IniSlots.Num() > 0) ? MoveTemp(IniSlots) : FSaoMotionSlot::MakeDefaultSet();

	GConfig->GetInt(GSkillsSection, TEXT("RequiredSlotCount"), Settings.RequiredSlotCount, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("SlotCubeHalfSizeMinCm"), Settings.SlotCubeHalfSizeMinCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("SlotCubeHalfSizeMaxCm"), Settings.SlotCubeHalfSizeMaxCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("SlotDiagonalDistCm"), Settings.SlotDiagonalDistCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("SlotDiagonalToleranceCm"), Settings.SlotDiagonalToleranceCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("SlotSymmetryToleranceCm"), Settings.SlotSymmetryToleranceCm, GGameIni);

	FString HapticPath = GDefaultHaptic;
	FString ReadyPath = GDefaultReadySound;
	FString DashPath = GDefaultDashSound;
	FString ChargePath = GDefaultChargeSound;
	GConfig->GetString(GSkillsSection, TEXT("HapticEffect"), HapticPath, GGameIni);
	GConfig->GetString(GSkillsSection, TEXT("SoundReady"), ReadyPath, GGameIni);
	GConfig->GetString(GSkillsSection, TEXT("SoundDash"), DashPath, GGameIni);
	GConfig->GetString(GSkillsSection, TEXT("SoundCharge"), ChargePath, GGameIni);

	auto LoadSoft = [](const FString& Path) -> UObject*
	{
		return Path.IsEmpty() ? nullptr : LoadObject<UObject>(nullptr, *Path);
	};

	HapticEffect = Cast<UHapticFeedbackEffect_Base>(LoadSoft(HapticPath));
	ReadySound = Cast<USoundBase>(LoadSoft(ReadyPath));
	DashSound = Cast<USoundBase>(LoadSoft(DashPath));
	ChargeSound = Cast<USoundBase>(LoadSoft(ChargePath));

	if (!HapticEffect)
	{
		UE_LOG(LogSaoSkills, Warning, TEXT("Haptic-эффект не найден: %s — вибрации не будет"), *HapticPath);
	}

	BaseSettings = Settings;
	RebuildEffectiveSettings();
	BuildChargeHapticEffects();
}

void USaoSkillComponent::RebuildEffectiveSettings()
{
	Settings = BaseSettings;
	Settings.BladeDamage = BaseSettings.BladeDamage * FMath::Max(ActiveProgressionBonuses.SwordDamageScale, 0.1f);
	Settings.CrossStrikeDamageMultiplier = BaseSettings.CrossStrikeDamageMultiplier * FMath::Max(ActiveProgressionBonuses.SkillDamageScale, 0.1f);
	Settings.CrossWaveDistanceCm = BaseSettings.CrossWaveDistanceCm + FMath::Max(ActiveProgressionBonuses.CrossWaveRangeBonusCm, 0.0f);
	Settings.LungeHitboxWidthScale = BaseSettings.LungeHitboxWidthScale + FMath::Max(ActiveProgressionBonuses.HitboxWidthScaleBonus, 0.0f);
	Settings.LungeSpeed = BaseSettings.LungeSpeed * FMath::Max(ActiveProgressionBonuses.LungeSpeedScale, 0.1f);
	Settings.ChargeDuration = FMath::Max(0.15f, BaseSettings.ChargeDuration / FMath::Max(ActiveProgressionBonuses.ChargeSpeedScale, 0.1f));
}

void USaoSkillComponent::ApplyProgressionBonuses(const FSaoProgressionBonuses& InBonuses)
{
	ActiveProgressionBonuses = InBonuses;
	RebuildEffectiveSettings();
	ApplySettingsToWeapon();
}

void USaoSkillComponent::SpawnWeapon()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = GetOwner();
	SpawnParams.Instigator = Cast<APawn>(GetOwner());
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	UClass* ClassToSpawn = WeaponClass ? WeaponClass.Get() : ASaoWeaponActor::StaticClass();
	Weapon = World->SpawnActor<ASaoWeaponActor>(ClassToSpawn, FTransform::Identity, SpawnParams);
	if (!Weapon)
	{
		UE_LOG(LogSaoSkills, Error, TEXT("Не удалось заспавнить оружие %s"), *GetNameSafe(ClassToSpawn));
		return;
	}

	if (!WeaponMeshPath.IsEmpty())
	{
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *WeaponMeshPath))
		{
			Weapon->GetWeaponMesh()->SetStaticMesh(Mesh);
		}
		else
		{
			UE_LOG(LogSaoSkills, Warning, TEXT("Меш оружия не найден: %s"), *WeaponMeshPath);
		}
	}

	Weapon->GetWeaponMesh()->SetRelativeScale3D(FVector(MeshScale));

	FVector BladeBase(0.0f, 0.0f, 15.0f);
	FVector BladeTip(0.0f, 0.0f, 115.0f);
	FVector GripPoint(0.0f, 0.0f, 5.0f);
	float Coord = 0.0f;
	Coord = static_cast<float>(BladeBase.X); GConfig->GetFloat(GSkillsSection, TEXT("BladeBaseX"), Coord, GGameIni); BladeBase.X = Coord;
	Coord = static_cast<float>(BladeBase.Y); GConfig->GetFloat(GSkillsSection, TEXT("BladeBaseY"), Coord, GGameIni); BladeBase.Y = Coord;
	Coord = static_cast<float>(BladeBase.Z); GConfig->GetFloat(GSkillsSection, TEXT("BladeBaseZ"), Coord, GGameIni); BladeBase.Z = Coord;
	Coord = static_cast<float>(BladeTip.X); GConfig->GetFloat(GSkillsSection, TEXT("BladeTipX"), Coord, GGameIni); BladeTip.X = Coord;
	Coord = static_cast<float>(BladeTip.Y); GConfig->GetFloat(GSkillsSection, TEXT("BladeTipY"), Coord, GGameIni); BladeTip.Y = Coord;
	Coord = static_cast<float>(BladeTip.Z); GConfig->GetFloat(GSkillsSection, TEXT("BladeTipZ"), Coord, GGameIni); BladeTip.Z = Coord;
	Coord = static_cast<float>(GripPoint.X); GConfig->GetFloat(GSkillsSection, TEXT("GripPointX"), Coord, GGameIni); GripPoint.X = Coord;
	Coord = static_cast<float>(GripPoint.Y); GConfig->GetFloat(GSkillsSection, TEXT("GripPointY"), Coord, GGameIni); GripPoint.Y = Coord;
	Coord = static_cast<float>(GripPoint.Z); GConfig->GetFloat(GSkillsSection, TEXT("GripPointZ"), Coord, GGameIni); GripPoint.Z = Coord;

	Weapon->bUseExplicitBladePoints = true;
	Weapon->BladeBaseLocal = BladeBase;
	Weapon->BladeTipLocal = BladeTip;
	Weapon->SetGripPointLocal(GripPoint);

	float HitboxWidthCm = 4.0f;
	float HitboxThicknessCm = 3.0f;
	GConfig->GetFloat(GSkillsSection, TEXT("HitboxHalfWidthCm"), HitboxWidthCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("HitboxHalfThicknessCm"), HitboxThicknessCm, GGameIni);
	const float InverseMeshScale = 1.0f / FMath::Max(MeshScale, KINDA_SMALL_NUMBER);
	Weapon->HitboxHalfWidth = HitboxWidthCm * InverseMeshScale;
	Weapon->HitboxHalfThickness = HitboxThicknessCm * InverseMeshScale;

	bool bAlignBlade = true;
	GConfig->GetBool(GSkillsSection, TEXT("AlignBladeToForward"), bAlignBlade, GGameIni);
	if (bAlignBlade)
	{
		const FRotator AlignRot = Weapon->GetGripAlignmentQuat().Rotator();
		UE_LOG(LogSaoSkills, Log, TEXT("Хват: клинок %s -> +X, плоскость -> +Z (поворот меша %s)"),
			*(BladeTip - BladeBase).GetSafeNormal().ToCompactString(), *AlignRot.ToCompactString());
	}
	else
	{
		Weapon->ApplyGripTransform(GripOffset, GripRotation);
	}

	Weapon->IgnitionMaterialSlot = IgnitionMaterialSlot;
	Weapon->RefreshIgnitionMaterial();
	Weapon->RebuildBladeGeometry();

	ApplySettingsToWeapon();

	bool bPhysicsWhenFree = true;
	GConfig->GetBool(GSkillsSection, TEXT("PhysicsWhenFree"), bPhysicsWhenFree, GGameIni);
	if (bPhysicsWhenFree)
	{
		Weapon->SetFreePhysics(true);
	}

	UE_LOG(LogSaoSkills, Log, TEXT("Оружие %s: меш %s, scale %.2f, свечение в слоте %d, лезвие %.1f см, физика %s"),
		*GetNameSafe(Weapon), WeaponMeshPath.IsEmpty() ? TEXT("(нет)") : *WeaponMeshPath, MeshScale,
		IgnitionMaterialSlot, Weapon->GetBladeLength() * MeshScale, bPhysicsWhenFree ? TEXT("вкл") : TEXT("выкл"));

	PlaceWeaponAtRest();

	if (UWorld* TimerWorld = GetWorld())
	{
		const TWeakObjectPtr<ASaoWeaponActor> WeaponWeak(Weapon);
		auto LogWeaponState = [WeaponWeak](const TCHAR* When)
		{
			const ASaoWeaponActor* Resting = WeaponWeak.Get();
			if (!Resting)
			{
				return;
			}
			const UStaticMeshComponent* MeshComp = Resting->GetWeaponMesh();
			UE_LOG(LogSaoSkills, Log,
				TEXT("Меч %s: меш в %s, поворот %s, физика %s, скорость %s"),
				When,
				MeshComp ? *MeshComp->GetComponentLocation().ToCompactString() : TEXT("-"),
				MeshComp ? *MeshComp->GetComponentRotation().ToCompactString() : TEXT("-"),
				Resting->IsFreePhysics() ? TEXT("вкл") : TEXT("выкл"),
				MeshComp ? *MeshComp->GetPhysicsLinearVelocity().ToCompactString() : TEXT("-"));
		};

		FTimerHandle DropCheckHandle3;
		FTimerHandle DropCheckHandle8;
		TimerWorld->GetTimerManager().SetTimer(DropCheckHandle3,
			FTimerDelegate::CreateWeakLambda(this, [LogWeaponState]() { LogWeaponState(TEXT("через 3 с")); }),
			3.0f, false);
		TimerWorld->GetTimerManager().SetTimer(DropCheckHandle8,
			FTimerDelegate::CreateWeakLambda(this, [LogWeaponState]() { LogWeaponState(TEXT("через 8 с")); }),
			8.0f, false);
	}
}

bool USaoSkillComponent::PlaceWeaponOnRestTable()
{
	UWorld* World = GetWorld();
	if (!World || !Weapon)
	{
		return false;
	}

	FString TableMeshPath = TEXT("/Game/SaoAssets/Props/SM_Table_Tavern.SM_Table_Tavern");
	GConfig->GetString(GSkillsSection, TEXT("RestTableMesh"), TableMeshPath, GGameIni);

	UStaticMesh* TableMesh = LoadObject<UStaticMesh>(nullptr, *TableMeshPath);
	if (!TableMesh)
	{
		UE_LOG(LogSaoSkills, Warning, TEXT("Стол для меча не найден: %s — меч останется у руки"), *TableMeshPath);
		return false;
	}

	float TableX = 7500.0f;
	float TableY = 7850.0f;
	float TableZ = 9.0f;
	float TableYaw = 0.0f;
	float TableScale = 1.0f;
	float TableTopCm = 78.0f;
	float DropCm = 6.0f;
	float SwordYaw = 0.0f;
	GConfig->GetFloat(GSkillsSection, TEXT("RestTableX"), TableX, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("RestTableY"), TableY, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("RestTableZ"), TableZ, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("RestTableYaw"), TableYaw, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("RestTableScale"), TableScale, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("RestTableTopCm"), TableTopCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("RestSwordDropCm"), DropCm, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("RestSwordYaw"), SwordYaw, GGameIni);

	const FTransform TableXform(FRotator(0.0f, TableYaw, 0.0f), FVector(TableX, TableY, TableZ), FVector(TableScale));

	FActorSpawnParameters TableParams;
	TableParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AStaticMeshActor* Table = World->SpawnActor<AStaticMeshActor>(
		AStaticMeshActor::StaticClass(), TableXform, TableParams);

	if (!Table)
	{
		UE_LOG(LogSaoSkills, Warning, TEXT("Не удалось заспавнить стол для меча"));
		return false;
	}

	if (UStaticMeshComponent* TableComp = Table->GetStaticMeshComponent())
	{
		TableComp->SetMobility(EComponentMobility::Movable);
		TableComp->SetStaticMesh(TableMesh);
		TableComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		TableComp->SetCollisionProfileName(TEXT("BlockAll"));
	}

	float SwordX = TableX;
	float SwordY = TableY;
	GConfig->GetFloat(GSkillsSection, TEXT("RestSwordX"), SwordX, GGameIni);
	GConfig->GetFloat(GSkillsSection, TEXT("RestSwordY"), SwordY, GGameIni);

	const float TopZ = TableZ + TableTopCm * TableScale;
	const FVector SwordLoc(SwordX, SwordY, TopZ + DropCm);
	const FTransform SwordXform(FRotator(0.0f, TableYaw + SwordYaw, 0.0f), SwordLoc);

	Weapon->PlaceAtRest(SwordXform);

	if (const UStaticMeshComponent* SwordMesh = Weapon->GetWeaponMesh())
	{
		const FBoxSphereBounds Bounds = SwordMesh->Bounds;
		UE_LOG(LogSaoSkills, Log, TEXT("Меч до падения: центр %s, полугабарит %s"),
			*Bounds.Origin.ToCompactString(), *Bounds.BoxExtent.ToCompactString());
	}

	UE_LOG(LogSaoSkills, Log,
		TEXT("Стол для меча: %s в (%.0f, %.0f, %.0f) yaw %.0f x%.2f, столешница %.1f см; меч положен в (%.0f, %.0f, %.1f) и падает на стол"),
		*TableMeshPath, TableX, TableY, TableZ, TableYaw, TableScale, TopZ, SwordLoc.X, SwordLoc.Y, SwordLoc.Z);

	if (USaoMotionSlotComponent* Slots = MotionSlots.Get())
	{
		Slots->SetWeapon(Weapon);
	}
	return true;
}

void USaoSkillComponent::SpawnScabbard()
{
	UWorld* World = GetWorld();
	if (!World || Scabbard)
	{
		return;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = GetOwner();
	SpawnParams.Instigator = Cast<APawn>(GetOwner());
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	UClass* ClassToSpawn = ScabbardClass ? ScabbardClass.Get() : ASaoScabbardActor::StaticClass();
	Scabbard = World->SpawnActor<ASaoScabbardActor>(ClassToSpawn, FTransform::Identity, SpawnParams);
	if (!Scabbard)
	{
		UE_LOG(LogSaoSkills, Error, TEXT("Не удалось заспавнить ножны %s"), *GetNameSafe(ClassToSpawn));
		return;
	}

	USceneComponent* FollowOriginComp = PlayerFacing.IsValid() ? PlayerFacing.Get() : PlayerOrigin.Get();
	Scabbard->SetFollowTarget(FollowOriginComp, PlayerFacing.Get(), this);

	bool bStartInScabbard = false;
	GConfig->GetBool(GSkillsSection, TEXT("StartWeaponInScabbard"), bStartInScabbard, GGameIni);
	if (bStartInScabbard && Weapon)
	{
		Scabbard->TrySheathWeapon(Weapon, /*bIgnoreFunnelCheck=*/true);
	}
}

void USaoSkillComponent::PlaceWeaponAtRest()
{
	if (!Weapon || Weapon->IsHeld())
	{
		return;
	}

	if (Scabbard && (Scabbard->IsOccupied() || Scabbard->IsSheathing()))
	{
		Scabbard->UnsheathWeapon(/*bPlaySound=*/false);
	}

	bool bRestOnTable = false;
	GConfig->GetBool(GSkillsSection, TEXT("SpawnRestTable"), bRestOnTable, GGameIni);
	if (bRestOnTable && PlaceWeaponOnRestTable())
	{
		UE_LOG(LogSaoSkills, Log, TEXT("Меч лежит на столе (взять — грип рядом с рукоятью, до %.0f см)"), GrabDistanceCm);
		return;
	}

	FTransform Rest;
	if (USceneComponent* Hand = RightHand.Get())
	{
		Rest = Hand->GetComponentTransform();
		Rest.SetLocation(Rest.GetLocation() + Rest.GetRotation().RotateVector(WeaponRestOffset));
	}
	else if (const AActor* Owner = GetOwner())
	{
		Rest = Owner->GetActorTransform();
	}

	Weapon->PlaceAtRest(Rest);

	UE_LOG(LogSaoSkills, Log, TEXT("Меч лежит свободным объектом в %s (взять — грип рядом с рукоятью, до %.0f см)"),
		*Rest.GetLocation().ToCompactString(), GrabDistanceCm);
}

USceneComponent* USaoSkillComponent::GetHandController(EControllerHand Hand) const
{
	return (Hand == EControllerHand::Left) ? LeftHand.Get() : RightHand.Get();
}

bool USaoSkillComponent::TryGrab(EControllerHand Hand)
{
	if (!Weapon || Weapon->IsHeld())
	{
		return false;
	}

	USceneComponent* HandComponent = GetHandController(Hand);
	if (!HandComponent)
	{
		return false;
	}

	const FVector HandLoc = HandComponent->GetComponentLocation();
	const FVector ReachPoint = Weapon->IsTwoHanded()
		? Weapon->GetClosestPointOnHandleWorld(HandLoc, 2.5f)
		: Weapon->GetGripPointWorld();
	const float Distance = static_cast<float>(FVector::Dist(HandLoc, ReachPoint));
	const bool bInScabbard = Scabbard && (Scabbard->IsOccupied() || Scabbard->IsSheathing());
	const bool bInScabbardGrabZone = bInScabbard && Scabbard->IsHandInGrabZone(HandLoc);

	if (Distance > GrabDistanceCm && !bInScabbardGrabZone)
	{
		UE_LOG(LogSaoSkills, Verbose, TEXT("Хват: рука слишком далеко от рукояти (%.0f см > %.0f)"),
			Distance, GrabDistanceCm);
		return false;
	}

	if (bInScabbard)
	{
		Scabbard->UnsheathWeapon(/*bPlaySound=*/true);
	}

	const bool bGrabbed = Weapon->TryGrabWith(HandComponent, Hand);
	if (bGrabbed)
	{
		UE_LOG(LogSaoSkills, Log, TEXT("%s (%s), расстояние до рукояти %.0f см"),
			bInScabbard ? TEXT("Меч вынут из ножен грипом") : TEXT("Меч взят грипом"),
			Hand == EControllerHand::Left ? TEXT("левая рука") : TEXT("правая рука"), Distance);
	}
	return bGrabbed;
}

void USaoSkillComponent::ReleaseGrab(EControllerHand Hand)
{
	if (!Weapon || !Weapon->IsHeld() || Weapon->GetHeldHand() != Hand)
	{
		return;
	}

	// Меню приоритетнее ножен: предмет, отпущенный у открытой панели, убирается в инвентарь.
	USaoInventoryComponent* Inventory = GetOwner() ? GetOwner()->FindComponentByClass<USaoInventoryComponent>() : nullptr;
	const FVector ReleasePoint = Weapon->GetGripPointWorld();
	if (Inventory && Inventory->CanStoreReleasedActor(Weapon, ReleasePoint))
	{
		Weapon->ReleaseGrab();
		if (Inventory->TryStoreReleasedActor(Weapon, ReleasePoint))
		{
			UE_LOG(LogSaoSkills, Log, TEXT("Грип отпущен у меню — предмет убран в инвентарь"));
			return;
		}
		UE_LOG(LogSaoSkills, Warning, TEXT("Предмет у меню не удалось сохранить (%d) — остался в мире"),
			static_cast<int32>(Inventory->GetLastStoreResult()));
		return;
	}

	if (TrySheathWeapon(/*bIgnoreFunnelCheck=*/false))
	{
		return;
	}

	Weapon->ReleaseGrab();
	UE_LOG(LogSaoSkills, Log, TEXT("Грип отпущен — меч остался в мире отдельным объектом"));
}

bool USaoSkillComponent::TrySheathWeapon(bool bIgnoreFunnelCheck)
{
	if (!Scabbard || !Weapon)
	{
		return false;
	}

	return Scabbard->TrySheathWeapon(Weapon, bIgnoreFunnelCheck);
}

void USaoSkillComponent::UnsheathWeapon(bool bPlaySound)
{
	if (Scabbard)
	{
		Scabbard->UnsheathWeapon(bPlaySound);
	}
}

void USaoSkillComponent::ApplySettingsToWeapon()
{
	if (!Weapon)
	{
		return;
	}

	Weapon->DamagePerHit = Settings.BladeDamage;
	Weapon->SetDamageThresholds(Settings.SwingTipSpeed);

	if (USaoBladeTrailComponent* Trail = Weapon->GetTrail())
	{
		Trail->MinTipSpeed = Settings.TrailMinTipSpeed;
		Trail->SampleLifeTime = Settings.TrailLifeTime;
		Trail->MaxSamples = FMath::Max(Settings.TrailMaxSamples, 4);
		Trail->FadePower = Settings.TrailFadePower;
		Trail->LengthFraction = FMath::Clamp(Settings.TrailLengthFraction, 0.05f, 1.0f);
		Trail->InnerEdgeAlpha = FMath::Clamp(1.0f - Settings.TrailEdgeSoftness, 0.0f, 0.5f);
	}
}

void USaoSkillComponent::GrantAbilities()
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!ASC)
	{
		UE_LOG(LogSaoSkills, Warning, TEXT("ASC не задан — способности не выданы"));
		return;
	}

	if (ChargeAbilityClass)
	{
		FGameplayAbilitySpec Spec(ChargeAbilityClass, 1, INDEX_NONE, GetOwner());
		ChargeAbilityHandle = ASC->GiveAbility(Spec);
	}

	if (LungeAbilityClass)
	{
		FGameplayAbilitySpec Spec(LungeAbilityClass, 1, INDEX_NONE, GetOwner());
		LungeAbilityHandle = ASC->GiveAbility(Spec);
	}

	if (CrossStrikeAbilityClass)
	{
		FGameplayAbilitySpec Spec(CrossStrikeAbilityClass, 1, INDEX_NONE, GetOwner());
		CrossStrikeAbilityHandle = ASC->GiveAbility(Spec);
	}

	UE_LOG(LogSaoSkills, Log, TEXT("Способности выданы: заряд %s, выпад %s, двойной удар %s"),
		*GetNameSafe(ChargeAbilityClass), *GetNameSafe(LungeAbilityClass), *GetNameSafe(CrossStrikeAbilityClass));
}

const FSaoMotionSlot* USaoSkillComponent::FindSlotByName(FName SlotName) const
{
	if (const USaoMotionSlotComponent* Slots = MotionSlots.Get())
	{
		return Slots->FindSlotByName(SlotName);
	}

	return ParsedSlots.FindByPredicate([SlotName](const FSaoMotionSlot& Candidate)
	{
		return Candidate.SlotName == SlotName;
	});
}

bool USaoSkillComponent::IsWeaponTriggerHeld() const
{
	const USaoMotionSlotComponent* Slots = MotionSlots.Get();
	return Slots && Slots->IsWeaponTriggerHeld();
}

float USaoSkillComponent::GetWeaponTriggerAlpha() const
{
	const USaoMotionSlotComponent* Slots = MotionSlots.Get();
	return Slots ? Slots->GetWeaponTriggerAlpha() : 0.0f;
}

FVector USaoSkillComponent::GetPlayerForward() const
{
	if (const USceneComponent* Facing = PlayerFacing.Get())
	{
		FVector Forward = Facing->GetForwardVector();
		Forward.Z = 0.0;
		if (!Forward.IsNearlyZero())
		{
			return Forward.GetSafeNormal();
		}
	}

	if (const AActor* Owner = GetOwner())
	{
		FVector Forward = Owner->GetActorForwardVector();
		Forward.Z = 0.0;
		return Forward.GetSafeNormal();
	}

	return FVector::ForwardVector;
}

void USaoSkillComponent::BuildChargeHapticEffects()
{
	if (!ChargeHapticEffect)
	{
		ChargeHapticEffect = NewObject<UHapticFeedbackEffect_Curve>(this, TEXT("SkillChargeHapticEffect"));
	}
	if (ChargeHapticEffect)
	{
		if (FRichCurve* AmpCurve = ChargeHapticEffect->HapticDetails.Amplitude.GetRichCurve())
		{
			AmpCurve->Reset();
			AmpCurve->AddKey(0.0f, 1.0f);
			AmpCurve->AddKey(1.0f, 1.0f);
		}
		if (FRichCurve* FreqCurve = ChargeHapticEffect->HapticDetails.Frequency.GetRichCurve())
		{
			FreqCurve->Reset();
		}
	}

	if (!ReadyHapticEffect)
	{
		ReadyHapticEffect = NewObject<UHapticFeedbackEffect_Curve>(this, TEXT("SkillReadyHapticEffect"));
	}
	if (ReadyHapticEffect)
	{
		const float Duration = FMath::Max(Settings.ReadyPulseDuration, 0.02f);
		if (FRichCurve* AmpCurve = ReadyHapticEffect->HapticDetails.Amplitude.GetRichCurve())
		{
			AmpCurve->Reset();
			AmpCurve->AddKey(0.0f, 1.0f);
			AmpCurve->AddKey(Duration, 1.0f);
		}
		if (FRichCurve* FreqCurve = ReadyHapticEffect->HapticDetails.Frequency.GetRichCurve())
		{
			FreqCurve->Reset();
		}
	}
}

APlayerController* USaoSkillComponent::GetOwnerPlayerController() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
}

void USaoSkillComponent::PlayHapticEffectInternal(UHapticFeedbackEffect_Base* Effect, EControllerHand Hand,
	float Scale, bool bLoop, const TCHAR* LogLabel)
{
	if (!Effect)
	{
		return;
	}

	APlayerController* PC = GetOwnerPlayerController();
	if (!PC)
	{
		return;
	}

	const float ClampedScale = FMath::Clamp(Scale, 0.0f, 1.0f);
	PC->PlayHapticEffect(Effect, Hand, ClampedScale, bLoop);
	UE_LOG(LogSaoSkills, Verbose, TEXT("%s: рука %d, сила %.2f"), LogLabel, static_cast<int32>(Hand), ClampedScale);
}

void USaoSkillComponent::PlayHaptic(EControllerHand Hand, float Scale)
{
	PlayHapticEffectInternal(HapticEffect, Hand, Scale, /*bLoop=*/false, TEXT("Вибрация"));
}

void USaoSkillComponent::PlayChargeHaptic(EControllerHand Hand, float Scale)
{
	PlayHapticEffectInternal(ChargeHapticEffect, Hand, Scale, /*bLoop=*/true, TEXT("Вибрация заряда"));
}

void USaoSkillComponent::PlayReadyHaptic(EControllerHand Hand, float Scale)
{
	PlayHapticEffectInternal(ReadyHapticEffect, Hand, Scale, /*bLoop=*/false, TEXT("Вибрация готовности"));
}

void USaoSkillComponent::StopHaptic(EControllerHand Hand)
{
	APlayerController* PC = GetOwnerPlayerController();
	if (!PC)
	{
		return;
	}

	PC->StopHapticEffect(Hand);
	UE_LOG(LogSaoSkills, Verbose, TEXT("Вибрация остановлена: рука %d"), static_cast<int32>(Hand));
}

void USaoSkillComponent::PlaySound(USoundBase* Sound, float Volume)
{
	if (!Sound)
	{
		return;
	}

	UGameplayStatics::PlaySound2D(GetOwner(), Sound, Volume);
}

void USaoSkillComponent::RunSelfTest()
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	USaoSkillSelfTestComponent* Tester = NewObject<USaoSkillSelfTestComponent>(Owner, TEXT("SaoSkillSelfTest"));
	if (!Tester)
	{
		return;
	}

	Tester->RegisterComponent();
	Tester->Start();
}

FString USaoSkillComponent::GetStatusString() const
{
	FString Result;
	Result += FString::Printf(TEXT("скиллы: заряд %.2f с, порог взмаха %.0f см/с, курок %.2f (порог %.2f), выпад %.0f см @ %.0f см/с\n"),
		Settings.ChargeDuration, Settings.FastExitSpeed,
		GetWeaponTriggerAlpha(), Settings.TriggerActivationThreshold,
		Settings.LungeDistance, Settings.LungeSpeed);

	Result += FString::Printf(TEXT("оружие: %s, лезвие %.1f см, свечение %.2f, хитбокс x%.2f\n"),
		Weapon ? *Weapon->GetName() : TEXT("(нет)"),
		Weapon ? Weapon->GetBladeLength() : 0.0f,
		Weapon ? Weapon->GetIgnition() : 0.0f,
		Weapon ? Weapon->GetHitboxWidthScale() : 0.0f);

	if (const USaoMotionSlotComponent* Slots = MotionSlots.Get())
	{
		const FSaoMotionSlotState& State = Slots->GetState();
		Result += FString::Printf(TEXT("слоты: %d, сейчас %s (pendingTrigger=%d), скорость %.0f см/с, кончик %.0f см/с\n"),
			Slots->Slots.Num(),
			State.bInside ? *State.SlotName.ToString() : TEXT("(вне слота)"),
			State.bPendingTriggerGate ? 1 : 0,
			State.WeaponSpeed, State.TipSpeed);

		Result += DescribeSlots(Slots, Settings);
	}

	Result += FString::Printf(
		TEXT("двойной удар: %s, урон %.0f%%/волна, путь>=%.0f см, +%.0f мс; запущено волн %d, целей %d, урона %.1f, отказов %d (%s)\n"),
		IsCrossStrikeArmed() ? TEXT("взведён") : TEXT("не взведён"),
		Settings.CrossStrikeDamageMultiplier * 100.0f, Settings.CrossSwingMinPathCm,
		Settings.CrossWaveSecondDelaySec * 1000.0f,
		LastCrossStrikeWavesLaunched, LastCrossStrikeTargets.Num(), LastCrossStrikeDamage,
		CrossStrikeRefusalCount, LastCrossStrikeRefusal.IsEmpty() ? TEXT("-") : *LastCrossStrikeRefusal);

	if (Scabbard)
	{
		Result += FString::Printf(TEXT("ножны: %s\n"), *Scabbard->GetStatusString());
	}

	return Result;
}

bool USaoSkillComponent::IsCrossStrikeArmed() const
{
	const UAbilitySystemComponent* ASC = AbilitySystem.Get();
	return ASC && ASC->HasMatchingGameplayTag(SaoSkillTags::State_CrossArmed);
}

void USaoSkillComponent::ResetCrossStrikeTelemetryForNewAttempt()
{
	LastCrossStrikeWavesLaunched = 0;
	LastCrossStrikeTargets.Reset();
	LastCrossStrikeDamage = 0.0f;
}

void USaoSkillComponent::LaunchCrossStrikeWaves(const FVector2D& Swing1DirYZ, const FVector2D& Swing2DirYZ)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	World->GetTimerManager().ClearTimer(CrossWaveSecondTimerHandle);
	ResetCrossStrikeTelemetryForNewAttempt();

	FVector InitialOrigin = GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
	if (const USaoMotionSlotComponent* Slots = MotionSlots.Get())
	{
		InitialOrigin = Slots->GetPlayerFrameTransform().GetLocation();
	}
	const FVector InitialForward = GetPlayerForward();

	// Полоска 1 вылетает сразу (t = 0 мс).
	SpawnSingleCrossWave(/*WaveIndex=*/1, Swing1DirYZ, InitialOrigin, InitialForward);

	// Полоска 2 вылетает строго через CrossWaveSecondDelaySec (по умолчанию 300 мс).
	const float DelaySec = FMath::Max(Settings.CrossWaveSecondDelaySec, 0.01f);
	World->GetTimerManager().SetTimer(
		CrossWaveSecondTimerHandle,
		FTimerDelegate::CreateWeakLambda(this, [this, Swing2DirYZ, InitialOrigin, InitialForward]()
		{
			SpawnSingleCrossWave(/*WaveIndex=*/2, Swing2DirYZ, InitialOrigin, InitialForward);
		}),
		DelaySec,
		false);
}

void USaoSkillComponent::SpawnSingleCrossWave(int32 WaveIndex, const FVector2D& SlashDirYZ,
	const FVector& FallbackOrigin, const FVector& FallbackForward)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	FVector Origin = FallbackOrigin;
	if (const USaoMotionSlotComponent* Slots = MotionSlots.Get())
	{
		Origin = Slots->GetPlayerFrameTransform().GetLocation();
	}

	FVector Forward = GetPlayerForward();
	if (Forward.IsNearlyZero())
	{
		Forward = FallbackForward.IsNearlyZero() ? FVector::ForwardVector : FallbackForward.GetSafeNormal();
	}

	FSaoCrossWaveParams Params;
	Params.WaveIndex = WaveIndex;
	Params.StartLocation = Origin + Forward * Settings.CrossWaveStartForwardCm
		+ FVector(0.0, 0.0, Settings.CrossWaveHeightCm);
	Params.Forward = Forward;
	Params.SlashDirectionYZ = SlashDirYZ.IsNearlyZero()
		? (WaveIndex == 1 ? FVector2D(-0.7071f, -0.7071f) : FVector2D(0.7071f, -0.7071f))
		: SlashDirYZ.GetSafeNormal();
	Params.DistanceCm = Settings.CrossWaveDistanceCm;
	Params.DurationSeconds = Settings.CrossWaveDurationSeconds;
	Params.RadiusCm = Settings.CrossWaveRadiusCm;
	Params.HalfHeightCm = Settings.CrossWaveHalfHeightCm;
	Params.BaseWeaponDamage = (Weapon && Weapon->GetDamagePerHit() > 0.0f)
		? Weapon->GetDamagePerHit()
		: Settings.BladeDamage;
	Params.DamageMultiplier = Settings.CrossStrikeDamageMultiplier;
	Params.DamageSpeedMps = Settings.CrossWaveSpeedMps;
	Params.Color = Settings.CrossGlowColor;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParams.Owner = GetOwner();
	SpawnParams.Instigator = Cast<APawn>(GetOwner());

	const FTransform SpawnTransform = ASaoCrossWaveActor::ComputeWaveTransform(
		Params.StartLocation, Params.Forward, Params.SlashDirectionYZ);
	ASaoCrossWaveActor* Wave = World->SpawnActorDeferred<ASaoCrossWaveActor>(
		ASaoCrossWaveActor::StaticClass(), SpawnTransform, SpawnParams.Owner, SpawnParams.Instigator,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Wave)
	{
		Wave->InitWave(Params, Weapon.Get(), this);
		UGameplayStatics::FinishSpawningActor(Wave, SpawnTransform);
		RecordCrossStrikeWaveLaunched(WaveIndex, Wave);
	}

	const EControllerHand Hand = (Weapon && Weapon->IsHeld()) ? Weapon->GetHeldHand() : EControllerHand::Right;
	PlayHaptic(Hand, WaveIndex == 1 ? 0.90f : 1.0f);
	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfxAt(ESaoSound::CrossWaveLaunch, Params.StartLocation,
			WaveIndex == 1 ? 0.90f : 1.0f, 0.06f);
	}
	else
	{
		PlaySound(DashSound, WaveIndex == 1 ? 0.85f : 0.95f);
	}

	const int32 DelayMs = (WaveIndex == 1) ? 0 : FMath::RoundToInt(Settings.CrossWaveSecondDelaySec * 1000.0f);
	UE_LOG(LogSaoSkills, Log,
		TEXT("ВОЛНА %d/2 (t=+%d мс): старт %s, диагональ=(%.2f, %.2f), множитель %.0f%%, дистанция %.0f см за %.2f с"),
		WaveIndex, DelayMs, *Params.StartLocation.ToCompactString(),
		Params.SlashDirectionYZ.X, Params.SlashDirectionYZ.Y,
		Params.DamageMultiplier * 100.0f, Params.DistanceCm, Params.DurationSeconds);
}

void USaoSkillComponent::RecordCrossStrikeWaveLaunched(int32 WaveIndex, ASaoCrossWaveActor* WaveActor)
{
	LastCrossStrikeWavesLaunched = FMath::Max(LastCrossStrikeWavesLaunched, WaveIndex);
	if (WaveActor)
	{
		LastCrossWave = WaveActor;
	}
}

void USaoSkillComponent::RecordCrossStrikeHit(int32 WaveIndex, AActor* Target, float AppliedDamage)
{
	if (Target)
	{
		LastCrossStrikeTargets.Add(Target);
	}
	LastCrossStrikeDamage += AppliedDamage;
}

void USaoSkillComponent::RecordCrossStrikeRefusal(const FString& Reason)
{
	++CrossStrikeRefusalCount;
	LastCrossStrikeRefusal = Reason;
}
