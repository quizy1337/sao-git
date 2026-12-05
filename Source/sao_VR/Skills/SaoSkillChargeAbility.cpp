// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoSkillChargeAbility.h"

#include "Audio/SaoAudioSubsystem.h"

#include "Abilities/GameplayAbilityTypes.h"
#include "AbilitySystemComponent.h"
#include "Skills/SaoAbilityTask_WatchMotionSlot.h"
#include "Skills/SaoMotionSlotComponent.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoSkillTags.h"
#include "Skills/SaoSkillTypes.h"
#include "Skills/SaoWeaponActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoSkillCharge, Log, All);

namespace
{
	int32 ComputeMaxChargeHapticStep(const FSaoSkillSettings& SkillSettings)
	{
		const float Period = FMath::Max(SkillSettings.ChargeHapticPeriod, 0.01f);
		const float Duration = FMath::Max(SkillSettings.ChargeDuration, 0.01f);
		return FMath::Max(0, FMath::FloorToInt((Duration - KINDA_SMALL_NUMBER) / Period));
	}
}

USaoSkillChargeAbility::USaoSkillChargeAbility()
{
	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(SaoSkillTags::Ability_Charge);
	SetAssetTags(AssetTags);

	ActivationOwnedTags.AddTag(SaoSkillTags::State_Charging);

	FAbilityTriggerData Trigger;
	Trigger.TriggerTag = SaoSkillTags::Event_SlotEntered;
	Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
	AbilityTriggers.Add(Trigger);
}

void USaoSkillChargeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndSkillAbility(/*bWasCancelled=*/true);
		return;
	}

	USaoSkillComponent* SkillsComp = GetSkillComponent();
	ASaoWeaponActor* WeaponActor = GetWeapon();
	if (!SkillsComp || !WeaponActor || !WeaponActor->IsHeld())
	{
		UE_LOG(LogSaoSkillCharge, Warning, TEXT("Заряд: нет компонента скиллов или оружия в руке"));
		EndSkillAbility(/*bWasCancelled=*/true);
		return;
	}

	if (SkillsComp->IsCrossStrikeArmed())
	{
		UE_LOG(LogSaoSkillCharge, Log, TEXT("Заряд не начат: двойной удар уже взведён и ждёт взмахов"));
		EndSkillAbility(/*bWasCancelled=*/true);
		return;
	}

	if (!IsTriggerHeld())
	{
		UE_LOG(LogSaoSkillCharge, Log, TEXT("Заряд не начат: курок не зажат (предохранитель)"));
		EndSkillAbility(/*bWasCancelled=*/true);
		return;
	}

	TargetSlotName = NAME_None;
	TargetSkill = ESaoSlotSkill::Lunge;
	if (const USaoMotionSlotComponent* Slots = SkillsComp->GetMotionSlots())
	{
		TargetSlotName = Slots->GetState().SlotName;
		if (Slots->GetState().Skill != ESaoSlotSkill::None)
		{
			TargetSkill = Slots->GetState().Skill;
		}
	}

	if (TargetSkill == ESaoSlotSkill::None)
	{
		UE_LOG(LogSaoSkillCharge, Warning, TEXT("Заряд не начат: слот '%s' не привязан ни к одному скиллу"),
			*TargetSlotName.ToString());
		EndSkillAbility(/*bWasCancelled=*/true);
		return;
	}

	const FSaoSkillSettings& SkillSettings = GetSettings();
	const FLinearColor GlowColor = (TargetSkill == ESaoSlotSkill::CrossStrike)
		? SkillSettings.CrossGlowColor
		: SkillSettings.LungeGlowColor;

	WeaponActor->SetChargeShake(SkillSettings.ChargeShakeAmplitude, SkillSettings.ChargeShakeFrequency);
	WeaponActor->SetIgnitionColor(GlowColor);
	WeaponActor->SetIgnition(0.0f);

	ChargeProgress = 0.0f;
	CurrentChargeHapticStep = INDEX_NONE;
	ActiveHapticHand = ResolveHapticHand();
	bChargeHapticActive = false;
	bCharged = false;
	bSkillFired = false;
	bCrossHandoff = false;

	SkillsComp->PlaySound(SkillsComp->GetChargeSound(), 0.7f);

	WatchTask = USaoAbilityTask_WatchMotionSlot::WatchMotionSlot(this, SkillSettings.ChargeDuration);
	WatchTask->OnChargeProgress.BindUObject(this, &USaoSkillChargeAbility::HandleChargeProgress);
	WatchTask->OnCharged.BindUObject(this, &USaoSkillChargeAbility::HandleCharged);
	WatchTask->OnSlotExited.BindUObject(this, &USaoSkillChargeAbility::HandleSlotExited);
	WatchTask->OnTriggerReleased.BindUObject(this, &USaoSkillChargeAbility::HandleTriggerReleased);
	WatchTask->OnWatchFailed.BindUObject(this, &USaoSkillChargeAbility::HandleWatchFailed);
	WatchTask->ReadyForActivation();

	bChargeHapticActive = true;
	ApplyChargeHapticStep(0, ComputeMaxChargeHapticStep(SkillSettings));

	UE_LOG(LogSaoSkillCharge, Log, TEXT("Заряд начат в '%s' (%s): %.2f с до готовности (курок %.2f)"),
		*TargetSlotName.ToString(),
		TargetSkill == ESaoSlotSkill::CrossStrike ? TEXT("Двойной удар") : TEXT("Выпад"),
		SkillSettings.ChargeDuration,
		SkillsComp->GetWeaponTriggerAlpha());
}

void USaoSkillChargeAbility::ApplyChargeHapticStep(int32 StepIndex, int32 MaxStepIndex)
{
	if (StepIndex <= CurrentChargeHapticStep)
	{
		return;
	}
	CurrentChargeHapticStep = StepIndex;

	const FSaoSkillSettings& SkillSettings = GetSettings();
	const float Alpha = (MaxStepIndex > 0)
		? FMath::Clamp(static_cast<float>(StepIndex) / static_cast<float>(MaxStepIndex), 0.0f, 1.0f)
		: 0.0f;
	const float Scale = FMath::Lerp(SkillSettings.ChargeHapticStartScale, SkillSettings.ChargeHapticEndScale, Alpha);

	if (USaoSkillComponent* Skills = GetSkillComponent())
	{
		Skills->PlayChargeHaptic(ActiveHapticHand, Scale);
	}
}

void USaoSkillChargeAbility::HandleChargeProgress(float Progress)
{
	ChargeProgress = Progress;

	if (ASaoWeaponActor* WeaponActor = GetWeapon())
	{
		WeaponActor->SetIgnition(Progress);
	}

	if (bCharged || Progress >= 1.0f - KINDA_SMALL_NUMBER)
	{
		return;
	}

	const FSaoSkillSettings& SkillSettings = GetSettings();
	const int32 MaxStepIndex = ComputeMaxChargeHapticStep(SkillSettings);
	if (MaxStepIndex <= 0)
	{
		return;
	}

	const float Period = FMath::Max(SkillSettings.ChargeHapticPeriod, 0.01f);
	const float Duration = FMath::Max(SkillSettings.ChargeDuration, 0.01f);
	const float Elapsed = FMath::Clamp(Progress, 0.0f, 1.0f) * Duration;
	const int32 StepIndex = FMath::Clamp(
		FMath::FloorToInt((Elapsed + KINDA_SMALL_NUMBER) / Period), 0, MaxStepIndex);
	ApplyChargeHapticStep(StepIndex, MaxStepIndex);
}

void USaoSkillChargeAbility::HandleCharged()
{
	bCharged = true;

	SetArmedState(true);
	SetSkillIdentityTags(TargetSkill, true);

	if (ASaoWeaponActor* WeaponActor = GetWeapon())
	{
		WeaponActor->SetIgnition(1.0f);
	}

	const FSaoSkillSettings& SkillSettings = GetSettings();
	bChargeHapticActive = false;

	if (USaoSkillComponent* Skills = GetSkillComponent())
	{
		Skills->PlayReadyHaptic(ActiveHapticHand, SkillSettings.ReadyPulseScale);
		Skills->PlaySound(Skills->GetReadySound(), 1.0f);
	}

	if (TargetSkill == ESaoSlotSkill::CrossStrike)
	{
		UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
		AActor* Avatar = GetAvatarActorFromActorInfo();
		if (ASC && Avatar)
		{
			FGameplayEventData Payload;
			Payload.EventTag = SaoSkillTags::Event_CrossStrikeArmed;
			Payload.Instigator = Avatar;
			Payload.Target = Avatar;
			Payload.OptionalObject = GetWeapon();

			const int32 Reactions = ASC->HandleGameplayEvent(SaoSkillTags::Event_CrossStrikeArmed, &Payload);
			if (Reactions > 0)
			{
				bCrossHandoff = true;
				UE_LOG(LogSaoSkillCharge, Log, TEXT("Скилл заряжен: Двойной удар взведён (синий), ждём 2 взмаха с зажатым курком"));
				EndSkillAbility(/*bWasCancelled=*/false);
				return;
			}
		}

		UE_LOG(LogSaoSkillCharge, Warning, TEXT("Двойной удар не взведён: способность не ответила на %s"),
			*SaoSkillTags::Event_CrossStrikeArmed.GetTag().ToString());
		SetArmedState(false);
		EndSkillAbility(/*bWasCancelled=*/true);
		return;
	}

	UE_LOG(LogSaoSkillCharge, Log, TEXT("Скилл заряжен: готов к выпаду (порог выхода %.0f см/с, удерживайте курок)"),
		SkillSettings.FastExitSpeed);
}

void USaoSkillChargeAbility::HandleSlotExited(float Speed)
{
	const FSaoSkillSettings& SkillSettings = GetSettings();
	ASaoWeaponActor* WeaponActor = GetWeapon();

	// Для выпада требуется 100% заряд + скорость выхода + удержанный курок.
	const bool bTriggerStillHeld = IsTriggerHeld();
	const bool bFastSwing = bCharged && (TargetSkill == ESaoSlotSkill::Lunge)
		&& bTriggerStillHeld && (Speed >= SkillSettings.FastExitSpeed);

	if (bFastSwing)
	{
		bSkillFired = true;

		UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
		AActor* Avatar = GetAvatarActorFromActorInfo();
		if (ASC && Avatar)
		{
			FGameplayEventData Payload;
			Payload.EventTag = SaoSkillTags::Event_Swing;
			Payload.Instigator = Avatar;
			Payload.Target = Avatar;
			Payload.EventMagnitude = Speed;
			Payload.OptionalObject = WeaponActor;

			const int32 Reactions = ASC->HandleGameplayEvent(SaoSkillTags::Event_Swing, &Payload);
			if (Reactions <= 0)
			{
				bSkillFired = false;
				if (WeaponActor)
				{
					WeaponActor->FadeIgnitionOut(SkillSettings.IgnitionFadeOutTime);
				}
			}
		}

		UE_LOG(LogSaoSkillCharge, Log, TEXT("Быстрый взмах %.0f см/с (курок зажат) — активация выпада"), Speed);
	}
	else
	{
		const TCHAR* Reason = !bCharged
			? TEXT("недозаряжено")
			: (!bTriggerStillHeld ? TEXT("курок отпущен") : TEXT("медленно"));
		UE_LOG(LogSaoSkillCharge, Log, TEXT("Выход из слота %.0f см/с (%s) — отмена заряда"), Speed, Reason);

		if (WeaponActor)
		{
			WeaponActor->FadeIgnitionOut(SkillSettings.IgnitionFadeOutTime);
		}
	}

	SetArmedState(false);
	EndSkillAbility(/*bWasCancelled=*/!bFastSwing);
}

void USaoSkillChargeAbility::HandleTriggerReleased()
{
	UE_LOG(LogSaoSkillCharge, Log, TEXT("Отмена заряда: курок отпущен до активации"));

	if (ASaoWeaponActor* WeaponActor = GetWeapon())
	{
		WeaponActor->FadeIgnitionOut(GetSettings().IgnitionFadeOutTime);
	}

	SetArmedState(false);
	EndSkillAbility(/*bWasCancelled=*/true);
}

void USaoSkillChargeAbility::HandleWatchFailed()
{
	if (ASaoWeaponActor* WeaponActor = GetWeapon())
	{
		WeaponActor->FadeIgnitionOut(GetSettings().IgnitionFadeOutTime);
	}

	SetArmedState(false);
	EndSkillAbility(/*bWasCancelled=*/true);
}

void USaoSkillChargeAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (bChargeHapticActive)
	{
		bChargeHapticActive = false;
		if (USaoSkillComponent* Skills = GetSkillComponent())
		{
			Skills->StopHaptic(ActiveHapticHand);
		}
	}

	if (WatchTask)
	{
		WatchTask->EndTask();
		WatchTask = nullptr;
	}

	if (ASaoWeaponActor* WeaponActor = GetWeapon())
	{
		WeaponActor->SetChargeShake(0.0f, 1.0f);
		if (!bSkillFired && !bCrossHandoff)
		{
			WeaponActor->FadeIgnitionOut(GetSettings().IgnitionFadeOutTime);
			if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
			{
				Audio->PlaySfx(ESaoSound::UiBack, 0.55f, 0.04f);
			}
		}
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
