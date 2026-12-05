// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/Tasks/AbilityTask.h"

#include "SaoAbilityTask_RootMotionDash.generated.h"

class ACharacter;

DECLARE_DELEGATE(FOnSaoDashFinished);

/**
 * Тикающая задача: мгновенный рывок персонажа в точку через root motion source.
 *
 * Почему не UAbilityTask_ApplyRootMotionMoveToForce из плагина GAS: он помечен
 * UCLASS(MinimalAPI), то есть не экспортирован для других модулей, и держать его
 * в UPROPERTY из игрового модуля — лотерея с линковкой. Своя задача — те же
 * FRootMotionSource_MoveToForce, но под полным контролем.
 *
 * Ключевое для геймплея: по завершении velocity обнуляется (ERootMotionFinishVelocityMode::SetVelocity
 * + явный StopMovementImmediately), поэтому игрок останавливается ровно в точке назначения,
 * а не «проезжает ещё метр по инерции».
 */
UCLASS()
class SAO_VR_API USaoAbilityTask_RootMotionDash : public UAbilityTask
{
	GENERATED_BODY()

public:
	USaoAbilityTask_RootMotionDash(const FObjectInitializer& ObjectInitializer);

	static USaoAbilityTask_RootMotionDash* DashTo(UGameplayAbility* OwningAbility, const FVector& InTargetLocation, float InDuration);

	/** Рывок закончился (дошёл или упёрся). */
	FOnSaoDashFinished OnDashFinished;

	virtual void Activate() override;
	virtual void TickTask(float DeltaTime) override;
	virtual void OnDestroy(bool bAbilityIsEnding) override;

	/** Сколько сантиметров реально проехали от старта (по горизонтали). */
	float GetTravelledDistance() const;

	FVector GetDashStartLocation() const { return StartLocation; }
	FVector GetDashTargetLocation() const { return TargetLocation; }

private:
	void FinishDash(bool bRemoveSource);

	TWeakObjectPtr<ACharacter> Character;
	FVector StartLocation = FVector::ZeroVector;
	FVector TargetLocation = FVector::ZeroVector;
	float Duration = 0.083f;
	float Elapsed = 0.0f;
	uint16 RootMotionSourceID = 0;
	bool bApplied = false;
	bool bFinished = false;
};