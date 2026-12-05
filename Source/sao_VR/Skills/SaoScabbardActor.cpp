// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoScabbardActor.h"

#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/ConfigCacheIni.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoWeaponActor.h"
#include "Sound/SoundBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoScabbard, Log, All);

namespace
{
	const TCHAR* const GScabbardSection = TEXT("SaoVR.Skills");
	const TCHAR* const GDefaultScabbardMesh = TEXT("/Game/SaoAssets/Scabbard/SM_SwordScabbard.SM_SwordScabbard");
	const TCHAR* const GDefaultSheathSound = TEXT("/Game/SaoAssets/Scabbard/Sounds/SwordSheath.SwordSheath");
	const TCHAR* const GDefaultUnsheathSound = TEXT("/Game/SaoAssets/Scabbard/Sounds/SwordUnsheath.SwordUnsheath");
}

ASaoScabbardActor::ASaoScabbardActor()
{
	PrimaryActorTick.bCanEverTick = true;
	// Обновляемся после физики/HMD, синхронно с USaoMotionSlotComponent.
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	ScabbardMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ScabbardMesh"));
	ScabbardMesh->SetupAttachment(Root);
	ScabbardMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ScabbardMesh->SetMobility(EComponentMobility::Movable);

	FunnelComponent = CreateDefaultSubobject<UBoxComponent>(TEXT("Funnel"));
	FunnelComponent->SetupAttachment(ScabbardMesh);
	FunnelComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	FunnelComponent->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	FunnelComponent->SetGenerateOverlapEvents(true);
	FunnelComponent->SetMobility(EComponentMobility::Movable);

	AudioComponent = CreateDefaultSubobject<UAudioComponent>(TEXT("SheathAudio"));
	AudioComponent->SetupAttachment(ScabbardMesh);
	AudioComponent->bAutoActivate = false;

	ScabbardMeshPath = GDefaultScabbardMesh;
	SheathSoundPath = GDefaultSheathSound;
	UnsheathSoundPath = GDefaultUnsheathSound;
}

void ASaoScabbardActor::BeginPlay()
{
	Super::BeginPlay();
	LoadSettings();
}

void ASaoScabbardActor::LoadSettings()
{
	ScabbardMeshPath = GDefaultScabbardMesh;
	GConfig->GetString(GScabbardSection, TEXT("ScabbardMesh"), ScabbardMeshPath, GGameIni);

	SheathSoundPath = GDefaultSheathSound;
	GConfig->GetString(GScabbardSection, TEXT("SheathSound"), SheathSoundPath, GGameIni);

	UnsheathSoundPath = GDefaultUnsheathSound;
	GConfig->GetString(GScabbardSection, TEXT("UnsheathSound"), UnsheathSoundPath, GGameIni);

	float X = static_cast<float>(BackOffsetCm.X);
	float Y = static_cast<float>(BackOffsetCm.Y);
	float Z = static_cast<float>(BackOffsetCm.Z);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardBackOffsetX"), X, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardBackOffsetY"), Y, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardBackOffsetZ"), Z, GGameIni);
	BackOffsetCm = FVector(X, Y, Z);

	float DX = static_cast<float>(BackDirection.X);
	float DY = static_cast<float>(BackDirection.Y);
	float DZ = static_cast<float>(BackDirection.Z);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardBackDirX"), DX, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardBackDirY"), DY, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardBackDirZ"), DZ, GGameIni);
	BackDirection = FVector(DX, DY, DZ);

	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardFunnelFrontCm"), FunnelFrontCm, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardFunnelDepthCm"), FunnelDepthCm, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardFunnelEntryRadiusCm"), FunnelEntryRadiusCm, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardFunnelMouthRadiusCm"), FunnelMouthRadiusCm, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardGrabRadiusCm"), ScabbardGrabRadiusCm, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardSheathDuration"), SheathDurationSec, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardFunnelSlideCm"), FunnelSlideDistanceCm, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardSeatedMouthOffsetCm"), SeatedMouthOffsetCm, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardSheathRollDeg"), SheathRollOffsetDeg, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardSoundVolume"), SheathSoundVolume, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardSoundPitch"), SheathSoundPitch, GGameIni);
	GConfig->GetFloat(GScabbardSection, TEXT("ScabbardFunnelHaptic"), FunnelHapticScale, GGameIni);

	if (ScabbardMesh && !ScabbardMeshPath.IsEmpty())
	{
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *ScabbardMeshPath))
		{
			ScabbardMesh->SetStaticMesh(Mesh);
		}
		else
		{
			UE_LOG(LogSaoScabbard, Warning, TEXT("Меш ножен не найден: %s"), *ScabbardMeshPath);
		}
	}

	if (!SheathSoundPath.IsEmpty())
	{
		SheathSound = LoadObject<USoundBase>(nullptr, *SheathSoundPath);
		if (!SheathSound)
		{
			UE_LOG(LogSaoScabbard, Warning, TEXT("Звук убирания в ножны не найден: %s"), *SheathSoundPath);
		}
	}

	if (!UnsheathSoundPath.IsEmpty())
	{
		UnsheathSound = LoadObject<USoundBase>(nullptr, *UnsheathSoundPath);
	}

	UpdateFunnelShape();
	UpdateBackAttachment();

	UE_LOG(LogSaoScabbard, Log,
		TEXT("Ножны готовы: меш=%s, звук=%s, воронка [-%.0f..+%.0f] см (R %.0f->%.0f см), хват R=%.0f см"),
		ScabbardMesh && ScabbardMesh->GetStaticMesh() ? *ScabbardMesh->GetStaticMesh()->GetName() : TEXT("none"),
		SheathSound ? *SheathSound->GetName() : TEXT("none"),
		FunnelFrontCm, FunnelDepthCm, FunnelEntryRadiusCm, FunnelMouthRadiusCm, ScabbardGrabRadiusCm);
}

void ASaoScabbardActor::SetFollowTarget(USceneComponent* InOrigin, USceneComponent* InFacing, USaoSkillComponent* InSkillComp)
{
	FollowOrigin = InOrigin;
	FollowFacing = InFacing;
	SkillComponent = InSkillComp;

	if (InFacing)
	{
		AddTickPrerequisiteComponent(InFacing);
	}

	UpdateBackAttachment();
}

void ASaoScabbardActor::UpdateBackAttachment()
{
	const AActor* OwnerActor = GetOwner();
	FVector OriginLoc = OwnerActor ? OwnerActor->GetActorLocation() : GetActorLocation();
	float FacingYaw = OwnerActor ? OwnerActor->GetActorRotation().Yaw : GetActorRotation().Yaw;

	if (const USceneComponent* OriginComp = FollowOrigin.Get())
	{
		OriginLoc = OriginComp->GetComponentLocation();
	}
	if (const USceneComponent* FacingComp = FollowFacing.Get())
	{
		FacingYaw = FacingComp->GetComponentRotation().Yaw;
	}

	// Берём только Yaw взгляда: наклон головы вверх/вниз не должен задирать ножны со спины.
	const FTransform PlayerBodyFrame(FRotator(0.0f, FacingYaw, 0.0f), OriginLoc);
	const FVector WorldLoc = PlayerBodyFrame.TransformPosition(BackOffsetCm);

	const FVector DirLocal = BackDirection.IsNearlyZero() ? FVector(-0.08f, -0.52f, -0.85f) : BackDirection.GetSafeNormal();
	const FVector NormLocal = BackNormalHint.IsNearlyZero() ? FVector(-1.0f, 0.0f, 0.2f) : BackNormalHint.GetSafeNormal();
	const FQuat LocalRot = FRotationMatrix::MakeFromXZ(DirLocal, NormLocal).ToQuat();
	const FQuat WorldRot = PlayerBodyFrame.GetRotation() * LocalRot;

	SetActorLocationAndRotation(WorldLoc, WorldRot, false, nullptr, ETeleportType::TeleportPhysics);
}

void ASaoScabbardActor::UpdateFunnelShape()
{
	if (!FunnelComponent)
	{
		return;
	}

	const float TotalLen = FMath::Max(FunnelFrontCm + FunnelDepthCm, 10.0f);
	const float CenterX = (FunnelDepthCm - FunnelFrontCm) * 0.5f;
	const float MaxR = FMath::Max(FunnelEntryRadiusCm, FunnelMouthRadiusCm);

	FunnelComponent->SetBoxExtent(FVector(TotalLen * 0.5f, MaxR, MaxR));
	FunnelComponent->SetRelativeLocation(FVector(CenterX, 0.0f, 0.0f));
	FunnelComponent->SetRelativeRotation(FRotator::ZeroRotator);
}

bool ASaoScabbardActor::IsPointInFunnel(const FVector& WorldPoint) const
{
	if (!ScabbardMesh)
	{
		return false;
	}

	const FVector Local = ScabbardMesh->GetComponentTransform().InverseTransformPosition(WorldPoint);
	if (Local.X < -FunnelFrontCm || Local.X > FunnelDepthCm)
	{
		return false;
	}

	const float Alpha = (Local.X <= 0.0f && FunnelFrontCm > KINDA_SMALL_NUMBER)
		? FMath::Clamp((Local.X + FunnelFrontCm) / FunnelFrontCm, 0.0f, 1.0f)
		: 1.0f;
	const float AllowedRadius = FMath::Lerp(FunnelEntryRadiusCm, FunnelMouthRadiusCm, Alpha);
	const float RadialSq = Local.Y * Local.Y + Local.Z * Local.Z;
	return RadialSq <= (AllowedRadius * AllowedRadius);
}

bool ASaoScabbardActor::IsWeaponInFunnel(const ASaoWeaponActor* Weapon) const
{
	if (!Weapon || !ScabbardMesh)
	{
		return false;
	}

	if (IsPointInFunnel(Weapon->GetGripPointWorld()))
	{
		return true;
	}

	const FVector Base = Weapon->GetBladeBaseWorld();
	const FVector Tip = Weapon->GetBladeTipWorld();
	constexpr int32 NumSamples = 5;
	for (int32 i = 0; i <= NumSamples; ++i)
	{
		const float T = static_cast<float>(i) / static_cast<float>(NumSamples);
		if (IsPointInFunnel(FMath::Lerp(Base, Tip, T)))
		{
			return true;
		}
	}

	return false;
}

bool ASaoScabbardActor::IsHandInGrabZone(const FVector& HandWorld) const
{
	const float Dist = static_cast<float>(FVector::Dist(HandWorld, GetGrabAnchorWorldLocation()));
	return Dist <= ScabbardGrabRadiusCm;
}

FVector ASaoScabbardActor::GetMouthWorldLocation() const
{
	return ScabbardMesh ? ScabbardMesh->GetComponentLocation() : GetActorLocation();
}

FVector ASaoScabbardActor::GetFunnelEntryWorldLocation() const
{
	return ScabbardMesh
		? ScabbardMesh->GetComponentTransform().TransformPosition(FVector(-FunnelFrontCm * 0.5f, 0.0f, 0.0f))
		: GetActorLocation();
}

FVector ASaoScabbardActor::GetGrabAnchorWorldLocation() const
{
	return ScabbardMesh
		? ScabbardMesh->GetComponentTransform().TransformPosition(FVector(-18.0f, 0.0f, 0.0f))
		: GetActorLocation();
}

FTransform ASaoScabbardActor::ComputeSeatedFrameLocal(const ASaoWeaponActor* Weapon) const
{
	const float GuardToGrip = Weapon ? Weapon->GetGripToBladeBaseDistanceCm() : 17.5f;
	const float SeatedGripX = -SeatedMouthOffsetCm - GuardToGrip;
	const FQuat SeatedRot = FRotator(0.0f, 0.0f, SheathRollOffsetDeg).Quaternion();
	return FTransform(SeatedRot, FVector(SeatedGripX, 0.0f, 0.0f));
}

void ASaoScabbardActor::ApplyWeaponFrameLocal(ASaoWeaponActor* Weapon, const FTransform& FrameLocal) const
{
	if (!Weapon || !ScabbardMesh)
	{
		return;
	}

	const FTransform WorldFrame = FrameLocal * ScabbardMesh->GetComponentTransform();
	const FTransform ActorXform = Weapon->MakeActorTransformForFrame(WorldFrame);
	Weapon->SetActorLocationAndRotation(
		ActorXform.GetLocation(),
		ActorXform.GetRotation(),
		false,
		nullptr,
		ETeleportType::TeleportPhysics);
	Weapon->SyncMeshBaseFromComponent();
}

bool ASaoScabbardActor::TrySheathWeapon(ASaoWeaponActor* Weapon, bool bIgnoreFunnelCheck)
{
	if (!Weapon || IsOccupied() || bIsSheathing || !ScabbardMesh)
	{
		return false;
	}

	UpdateBackAttachment();

	if (!bIgnoreFunnelCheck && !IsWeaponInFunnel(Weapon))
	{
		return false;
	}

	// Если меч ещё в руке — отпускаем хват и сразу гасим физику, чтобы гравитация не тянула вниз.
	if (Weapon->IsHeld())
	{
		Weapon->ReleaseGrab();
	}
	Weapon->SetFreePhysics(false);

	const FTransform ScabWorld = ScabbardMesh->GetComponentTransform();
	const FTransform WeaponFrameWorld = Weapon->GetWeaponFrameWorld();
	StartFrameLocal = WeaponFrameWorld.GetRelativeTransform(ScabWorld);
	SeatedFrameLocal = ComputeSeatedFrameLocal(Weapon);

	// Направляющая точка воронки: выравниваем клинок перед устьем, чтобы он зашёл остриём
	// в канал ножен, а не прорезал стенку сбоку. Если меч уже глубоко и соосен — не тянем назад.
	const float EntryX = FMath::Min(
		static_cast<float>(SeatedFrameLocal.GetLocation().X) - FunnelSlideDistanceCm,
		static_cast<float>(StartFrameLocal.GetLocation().X));
	EntryFrameLocal = FTransform(SeatedFrameLocal.GetRotation(), FVector(EntryX, 0.0f, 0.0f));

	SheathedWeapon = Weapon;
	bIsSheathing = true;
	bWasHeldWeaponInFunnel = false;
	SheathElapsed = 0.0f;
	SheathDuration = FMath::Max(SheathDurationSec, 0.15f);

	if (SheathSound && AudioComponent)
	{
		AudioComponent->SetSound(SheathSound);
		AudioComponent->SetVolumeMultiplier(SheathSoundVolume);
		AudioComponent->SetPitchMultiplier(SheathSoundPitch);
		AudioComponent->Play();
	}

	UE_LOG(LogSaoScabbard, Log,
		TEXT("Воронка приняла меч: старт=%s -> устье=%s -> посадка=%s (%.2f с)"),
		*StartFrameLocal.GetLocation().ToCompactString(),
		*EntryFrameLocal.GetLocation().ToCompactString(),
		*SeatedFrameLocal.GetLocation().ToCompactString(),
		SheathDuration);

	return true;
}

void ASaoScabbardActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateBackAttachment();

	// Если меч забрали напрямую (например, консольной командой SaoCombat.Equip) — чисто сбрасываем состояние.
	if (SheathedWeapon && SheathedWeapon->IsHeld())
	{
		UnsheathWeapon(/*bPlaySound=*/false);
		return;
	}

	// Лёгкий haptic-отклик в VR, когда игрок с мечом в руке нащупал воронку за спиной.
	if (!IsOccupied() && !bIsSheathing && SkillComponent.IsValid())
	{
		if (const ASaoWeaponActor* HeldWeapon = SkillComponent->GetWeapon())
		{
			if (HeldWeapon->IsHeld())
			{
				const bool bInFunnel = IsWeaponInFunnel(HeldWeapon);
				if (bInFunnel && !bWasHeldWeaponInFunnel && FunnelHapticScale > 0.0f)
				{
					SkillComponent->PlayHaptic(HeldWeapon->GetHeldHand(), FunnelHapticScale);
				}
				bWasHeldWeaponInFunnel = bInFunnel;
			}
			else
			{
				bWasHeldWeaponInFunnel = false;
			}
		}
	}

	if (!bIsSheathing || !SheathedWeapon)
	{
		return;
	}

	SheathElapsed += DeltaSeconds;
	const float Alpha = FMath::Clamp(SheathElapsed / SheathDuration, 0.0f, 1.0f);
	const float S = FMath::SmoothStep(0.0f, 1.0f, Alpha);

	// Квадратичная кривая Безье в локальной системе ножен:
	// сначала воронка затягивает меч на ось перед устьем, затем клинок ровно скользит внутрь.
	const FVector P0 = StartFrameLocal.GetLocation();
	const FVector P1 = EntryFrameLocal.GetLocation();
	const FVector P2 = SeatedFrameLocal.GetLocation();
	const float OneMinusS = 1.0f - S;
	const FVector LocalLoc = (OneMinusS * OneMinusS) * P0 + (2.0f * OneMinusS * S) * P1 + (S * S) * P2;

	// Поворот выравнивается чуть быстрее позиции, чтобы клинок вошёл в устье уже соосно.
	const float RotS = FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp(Alpha * 1.35f, 0.0f, 1.0f));
	const FQuat LocalRot = FQuat::Slerp(StartFrameLocal.GetRotation(), SeatedFrameLocal.GetRotation(), RotS);

	ApplyWeaponFrameLocal(SheathedWeapon, FTransform(LocalRot, LocalLoc));

	if (Alpha >= 1.0f)
	{
		FinishSheathing();
	}
}

void ASaoScabbardActor::FinishSheathing()
{
	bIsSheathing = false;
	if (!SheathedWeapon || !ScabbardMesh)
	{
		return;
	}

	ApplyWeaponFrameLocal(SheathedWeapon, SeatedFrameLocal);
	SheathedWeapon->AttachToComponent(ScabbardMesh, FAttachmentTransformRules::KeepWorldTransform);
	SheathedWeapon->SyncMeshBaseFromComponent();

	UE_LOG(LogSaoScabbard, Log, TEXT("Меч полностью убран в ножны"));
}

void ASaoScabbardActor::UnsheathWeapon(bool bPlaySound)
{
	if (!SheathedWeapon && !bIsSheathing)
	{
		return;
	}

	bIsSheathing = false;
	if (SheathedWeapon)
	{
		SheathedWeapon->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		SheathedWeapon->SyncMeshBaseFromComponent();
		SheathedWeapon = nullptr;
	}

	if (bPlaySound && UnsheathSound && AudioComponent)
	{
		AudioComponent->SetSound(UnsheathSound);
		AudioComponent->SetVolumeMultiplier(SheathSoundVolume);
		AudioComponent->SetPitchMultiplier(SheathSoundPitch);
		AudioComponent->Play();
	}

	UE_LOG(LogSaoScabbard, Log, TEXT("Меч вынут из ножен"));
}

FString ASaoScabbardActor::GetStatusString() const
{
	const FVector Mouth = GetMouthWorldLocation();
	const FVector Grab = GetGrabAnchorWorldLocation();
	const bool bHasMesh = ScabbardMesh && ScabbardMesh->GetStaticMesh() != nullptr;
	return FString::Printf(
		TEXT("occupied=%d sheathing=%d progress=%.2f mesh=%s sound=%s mouth=(%.1f %.1f %.1f) grab=(%.1f %.1f %.1f)"),
		IsOccupied() ? 1 : 0,
		bIsSheathing ? 1 : 0,
		GetSheathProgress(),
		bHasMesh ? *ScabbardMesh->GetStaticMesh()->GetName() : TEXT("none"),
		SheathSound ? *SheathSound->GetName() : TEXT("none"),
		Mouth.X, Mouth.Y, Mouth.Z,
		Grab.X, Grab.Y, Grab.Z);
}
