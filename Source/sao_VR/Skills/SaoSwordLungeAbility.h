// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Skills/SaoSkillAbilityBase.h"

#include "SaoSwordLungeAbility.generated.h"

class USaoAbilityTask_RootMotionDash;

/**
 * Первый скилл: выпад с мечом.
 *
 * Запускается событием Sao.Skill.Swing (его шлёт USaoSkillChargeAbility, когда
 * заряженный меч быстро уходит из слота) и требует тег Sao.Skill.State.Armed —
 * то есть без заряда в слоте выпад не сработает.
 *
 * Что делает: рывок на LungeDistance (5 м) со скоростью LungeSpeed (60 м/с =
 * 6000 см/с) по горизонтали в сторону взгляда, с мгновенным стопом в конце
 * (root motion source с SetVelocity=0, см. USaoAbilityTask_RootMotionDash).
 * На время рывка ширина хитбокса меча умножается на LungeHitboxWidthScale.
 */
UCLASS()
class SAO_VR_API USaoSwordLungeAbility : public USaoSkillAbilityBase
{
	GENERATED_BODY()

public:
	USaoSwordLungeAbility();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** Сколько сантиметров проехали в последнем выпаде (для отладки/самотеста). */
	float GetLastDashDistance() const { return LastDashDistance; }

	bool IsDashActive() const { return bDashActive; }

	/** Пускать ли сквозь пешек: на выпаде капсула игрока перестаёт сталкиваться с ними. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Skill")
	bool bDashPassesThroughPawns = true;

private:
	void HandleDashFinished();
	void RestoreAfterDash();

	UPROPERTY(Transient)
	TObjectPtr<USaoAbilityTask_RootMotionDash> DashTask;

	float LastDashDistance = 0.0f;
	bool bDashActive = false;
	bool bRestored = false;
	bool bSavedPawnResponse = false;
	ECollisionResponse SavedPawnResponse = ECR_Block;
};