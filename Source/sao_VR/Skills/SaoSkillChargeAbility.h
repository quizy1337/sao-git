// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Skills/SaoSkillAbilityBase.h"
#include "Skills/SaoSkillTypes.h"

#include "SaoSkillChargeAbility.generated.h"

class USaoAbilityTask_WatchMotionSlot;

/**
 * Заряд скилла в одном из 4 симметричных motion-слотов с обязательным удержанием курка.
 *
 * Логика работы:
 *   - запускается событием Sao.Skill.Slot.Entered (только если курок уже зажат);
 *   - определяет скилл из слота (Right* -> Lunge / жёлтый, Left* -> CrossStrike / синий);
 *   - 0.5 с держит заряд в слоте с ростом хаптика 10->50% и отменяет всё при отпускании курка;
 *   - на 100%: импульс 100%, звук, Armed + тег конкретного скилла;
 *     * Lunge: ждёт быстрого взмаха на выход с удержанным курком -> Sao.Skill.Swing;
 *     * CrossStrike: передаёт управление в USaoCrossStrikeAbility (Sao.Skill.CrossStrikeArmed).
 */
UCLASS()
class SAO_VR_API USaoSkillChargeAbility : public USaoSkillAbilityBase
{
	GENERATED_BODY()

public:
	USaoSkillChargeAbility();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	float GetChargeProgress() const { return ChargeProgress; }
	bool IsFullyCharged() const { return bCharged; }

private:
	void HandleChargeProgress(float Progress);
	void HandleCharged();
	void HandleSlotExited(float Speed);
	void HandleTriggerReleased();
	void HandleWatchFailed();
	void ApplyChargeHapticStep(int32 StepIndex, int32 MaxStepIndex);

	UPROPERTY(Transient)
	TObjectPtr<USaoAbilityTask_WatchMotionSlot> WatchTask;

	float ChargeProgress = 0.0f;
	int32 CurrentChargeHapticStep = INDEX_NONE;
	EControllerHand ActiveHapticHand = EControllerHand::Right;
	bool bChargeHapticActive = false;
	bool bCharged = false;
	bool bSkillFired = false;
	bool bCrossHandoff = false;

	FName TargetSlotName;
	ESaoSlotSkill TargetSkill = ESaoSlotSkill::Lunge;
};
