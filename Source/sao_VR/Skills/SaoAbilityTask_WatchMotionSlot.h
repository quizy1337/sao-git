// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/Tasks/AbilityTask.h"
#include "Skills/SaoSkillTypes.h"

#include "SaoAbilityTask_WatchMotionSlot.generated.h"

class USaoMotionSlotComponent;

DECLARE_DELEGATE_OneParam(FOnSaoChargeProgress, float /*Progress01*/);
DECLARE_DELEGATE(FOnSaoChargeDone);
DECLARE_DELEGATE_OneParam(FOnSaoSlotExited, float /*SpeedCmPerSec*/);

/**
 * Тикающая задача способности заряда:
 *   - проверяет удержание курка ведущей руки каждый тик (при отпускании -> OnTriggerReleased);
 *   - копит прогресс заряда в слоте 0..1;
 *   - допускает плавный переход между соседними слотами ОДНОГО скилла на стороне (Upper <-> Lower)
 *     во время набора заряда, не обнуляя прогресс на границе Z=110 см;
 *   - при выходе из зоны слотов сообщает скорость выхода в OnSlotExited.
 */
UCLASS()
class SAO_VR_API USaoAbilityTask_WatchMotionSlot : public UAbilityTask
{
	GENERATED_BODY()

public:
	USaoAbilityTask_WatchMotionSlot(const FObjectInitializer& ObjectInitializer);

	static USaoAbilityTask_WatchMotionSlot* WatchMotionSlot(UGameplayAbility* OwningAbility, float InChargeDuration);

	virtual void Activate() override;
	virtual void TickTask(float DeltaTime) override;

	FOnSaoChargeProgress OnChargeProgress;
	FOnSaoChargeDone OnCharged;
	FOnSaoSlotExited OnSlotExited;
	FOnSaoChargeDone OnTriggerReleased;
	FOnSaoChargeDone OnWatchFailed;

	USaoMotionSlotComponent* GetSlotComponent() const { return SlotComponent.Get(); }

private:
	UPROPERTY()
	TWeakObjectPtr<USaoMotionSlotComponent> SlotComponent;

	float ChargeDuration = 0.5f;
	float ChargeTime = 0.0f;
	bool bCharged = false;

	float FirstFrameGraceTime = 0.3f;
	float WaitTime = 0.0f;
	bool bSawInside = false;
	int32 LastSlotIndex = INDEX_NONE;
	ESaoSlotSkill ExpectedSkill = ESaoSlotSkill::None;
};
