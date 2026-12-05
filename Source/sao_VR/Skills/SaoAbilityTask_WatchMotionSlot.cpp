// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoAbilityTask_WatchMotionSlot.h"

#include "Abilities/GameplayAbility.h"
#include "GameFramework/Actor.h"
#include "Skills/SaoMotionSlotComponent.h"
#include "Skills/SaoWeaponActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoSkillTask, Log, All);

USaoAbilityTask_WatchMotionSlot::USaoAbilityTask_WatchMotionSlot(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bTickingTask = true;
}

USaoAbilityTask_WatchMotionSlot* USaoAbilityTask_WatchMotionSlot::WatchMotionSlot(UGameplayAbility* OwningAbility, float InChargeDuration)
{
	USaoAbilityTask_WatchMotionSlot* Task = NewAbilityTask<USaoAbilityTask_WatchMotionSlot>(OwningAbility);
	Task->ChargeDuration = FMath::Max(InChargeDuration, 0.01f);
	return Task;
}

void USaoAbilityTask_WatchMotionSlot::Activate()
{
	Super::Activate();

	const AActor* Avatar = Ability ? Ability->GetAvatarActorFromActorInfo() : nullptr;
	AActor* AvatarMutable = const_cast<AActor*>(Avatar);
	if (!AvatarMutable)
	{
		UE_LOG(LogSaoSkillTask, Warning, TEXT("WatchMotionSlot: у способности нет аватара"));
		OnWatchFailed.ExecuteIfBound();
		EndTask();
		return;
	}

	SlotComponent = AvatarMutable->FindComponentByClass<USaoMotionSlotComponent>();
	if (!SlotComponent.IsValid())
	{
		UE_LOG(LogSaoSkillTask, Warning, TEXT("WatchMotionSlot: на %s нет USaoMotionSlotComponent"), *GetNameSafe(AvatarMutable));
		OnWatchFailed.ExecuteIfBound();
		EndTask();
	}
}

void USaoAbilityTask_WatchMotionSlot::TickTask(float DeltaTime)
{
	Super::TickTask(DeltaTime);

	if (IsFinished())
	{
		return;
	}

	USaoMotionSlotComponent* Slots = SlotComponent.Get();
	if (!Slots || !Slots->GetWeapon() || !Slots->GetWeapon()->IsHeld())
	{
		OnWatchFailed.ExecuteIfBound();
		EndTask();
		return;
	}

	// Курок должен оставаться зажатым на всём протяжении заряда и выхода на выпад.
	// Проверяем ДО выхода из слота, чтобы отпускание курка никогда не запускало выпад.
	if (!Slots->IsWeaponTriggerHeld())
	{
		OnTriggerReleased.ExecuteIfBound();
		EndTask();
		return;
	}

	const FSaoMotionSlotState& State = Slots->GetState();

	if (!bSawInside)
	{
		if (State.bInside)
		{
			bSawInside = true;
			LastSlotIndex = State.SlotIndex;
			ExpectedSkill = State.Skill;
		}
		else
		{
			WaitTime += DeltaTime;
			if (WaitTime > FirstFrameGraceTime)
			{
				UE_LOG(LogSaoSkillTask, Verbose, TEXT("WatchMotionSlot: оружие так и не попало в слот"));
				OnWatchFailed.ExecuteIfBound();
				EndTask();
			}
			return;
		}
	}

	if (!State.bInside)
	{
		OnSlotExited.ExecuteIfBound(State.WeaponSpeed);
		EndTask();
		return;
	}

	// Переход в слот ДРУГОГО скилла — это выход; переход Upper <-> Lower того же скилла не прерывает заряд.
	if (State.SlotIndex != LastSlotIndex)
	{
		if (State.Skill != ExpectedSkill)
		{
			OnSlotExited.ExecuteIfBound(State.WeaponSpeed);
			EndTask();
			return;
		}
		LastSlotIndex = State.SlotIndex;
	}

	ChargeTime += DeltaTime;
	const float Progress = FMath::Clamp(ChargeTime / ChargeDuration, 0.0f, 1.0f);
	OnChargeProgress.ExecuteIfBound(Progress);

	if (!bCharged && Progress >= 1.0f)
	{
		bCharged = true;
		OnCharged.ExecuteIfBound();
	}
}
