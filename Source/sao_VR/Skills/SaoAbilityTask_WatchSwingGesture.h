// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/Tasks/AbilityTask.h"
#include "Skills/SaoSkillTypes.h"

#include "SaoAbilityTask_WatchSwingGesture.generated.h"

class USaoMotionSlotComponent;

DECLARE_DELEGATE_FourParams(FOnSaoCrossSwingsCompleted,
	const FVector2D& /*Swing1DirYZ*/,
	const FVector2D& /*Swing2DirYZ*/,
	float /*Swing1PathCm*/,
	float /*Swing2PathCm*/);

DECLARE_DELEGATE_OneParam(FOnSaoCrossSwingsFailed, const FString& /*Reason*/);

/**
 * Тикающая задача 2-го скилла: отслеживает 2 отзеркаленных диагональных взмаха сверху вниз
 * по кончику клинка (GetBladeTip / GetCombatBladeSpanWorld в PlayerFrame):
 *   1. Курок ведущей руки обязан оставаться зажатым на всём цикле.
 *   2. Взмах 1: быстрая нисходящая диагональ (ΔZ <= -MinDrop, |ΔY| >= MinHoriz, путь >= 0.7 м = 70 см).
 *   3. Сброс (Rechamber): короткий возврат/торможение/смена стороны, чтобы 1 взмах не засчитался за 2.
 *   4. Взмах 2: быстрая нисходящая диагональ длиной >= 70 см в ЗЕРКАЛЬНОМ горизонтальном направлении
 *      (ΔY имеет противоположный знак относительно Взмаха 1).
 */
UCLASS()
class SAO_VR_API USaoAbilityTask_WatchSwingGesture : public UAbilityTask
{
	GENERATED_BODY()

public:
	USaoAbilityTask_WatchSwingGesture(const FObjectInitializer& ObjectInitializer);

	static USaoAbilityTask_WatchSwingGesture* WatchSwingGesture(UGameplayAbility* OwningAbility, const FSaoSkillSettings& InSettings);

	virtual void Activate() override;
	virtual void TickTask(float DeltaTime) override;

	FOnSaoCrossSwingsCompleted OnSwingsCompleted;
	FOnSaoCrossSwingsFailed OnSwingsFailed;

private:
	enum class EPhase : uint8
	{
		WaitSwing1 = 0,
		Rechamber = 1,
		WaitSwing2 = 2
	};

	struct FStrokeState
	{
		bool bActive = false;
		FVector StartPF = FVector::ZeroVector;
		float PathLengthCm = 0.0f;
		double MinZ = 0.0;
		float LowSpeedSec = 0.0f;

		void Reset()
		{
			bActive = false;
			StartPF = FVector::ZeroVector;
			PathLengthCm = 0.0f;
			MinZ = 0.0;
			LowSpeedSec = 0.0f;
		}
	};

	bool AdvanceStroke(const FVector& PrevTipPF, const FVector& TipPF, float DeltaTime, float TipSpeedCmS,
		const FVector& StepDelta, float StepDist, FVector& OutNetDelta, float& OutPathCm);
	void Fail(const FString& Reason);

	UPROPERTY()
	TWeakObjectPtr<USaoMotionSlotComponent> SlotComponent;

	FSaoSkillSettings Settings;
	EPhase Phase = EPhase::WaitSwing1;
	FStrokeState Stroke;

	FVector PrevTipPF = FVector::ZeroVector;
	bool bHasPrevTip = false;

	float FirstWindowElapsed = 0.0f;
	float SecondGapElapsed = 0.0f;

	float Swing1SignY = 0.0f;
	FVector2D Swing1DirYZ = FVector2D(-0.7071f, -0.7071f);
	float Swing1PathCm = 0.0f;
};
