// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"

#include "SaoSkillSelfTestComponent.generated.h"

class ASaoWeaponActor;
class USaoSkillComponent;
class USaoMotionSlotComponent;
class ACharacter;

/** Шаги сценария самотеста новой 4-слотовой архитектуры. */
enum class ESaoSelfTestStep : uint8
{
	WaitSetup,
	TriggerGateBlockedCheck,
	TriggerGateUnblockCheck,
	SlotsTourMoveIn,
	SlotsTourCheckIn,
	SlotsTourCheckOut,
	MoveIntoSlot,
	WaitArmedFirst,
	SlowExit,
	TriggerReleaseArmMoveIn,
	TriggerReleaseArmWait,
	TriggerReleaseCheckCancel,
	ReenterSlot,
	WaitArmedSecond,
	CheckDashRunning,
	WaitDashEnd,
	CrossChargeMoveIn,
	CrossChargeWaitArmed,
	CrossWindup1,
	CrossSwing1,
	CrossRechamber,
	CrossSwing2,
	CrossWaitWaves,
	Showcase,
	Done
};

/**
 * Приёмочный самотест 4-слотовой системы скиллов (SaoSkillsSelfTest / SelfTestOnBeginPlay):
 *   - геометрия ровно 4 симметричных кубов 0.5×0.5×0.5 м на диагонали 0.7 м назад;
 *   - предохранитель курком (без курка заряд не стартует, отпускание отменяет);
 *   - Выпад 10 м + хитбокс x2 + шлейф;
 *   - Двойной удар: 2 зеркальных диагональных взмаха >= 0.7 м -> 2 волны Niagara (0 мс и +300 мс).
 */
UCLASS()
class SAO_VR_API USaoSkillSelfTestComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoSkillSelfTestComponent();

	void Start();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void SetStep(ESaoSelfTestStep NewStep);
	void MoveWeaponAnchorTo(const FVector& WorldPoint);
	void MoveWeaponAnchorInPlayerFrame(const FVector& PlayerPoint);
	void SetSyntheticTrigger(bool bPressed);
	bool IsArmed() const;
	bool IsCharging() const;

	FVector GetSlotCenterWorld(int32 SlotIndex) const;
	void RecomputeSlotCenter(int32 SlotIndex = 0);
	FVector GetSlotParkPointWorld() const;
	void CheckSlotsGeometry();
	void FaceMostOpenDirection();
	int32 FindSlotIndexBySkill(uint8 SkillEnumValue) const;

	void Check(bool bCondition, const FString& What, const FString& Detail = FString());
	void Finish();

	UPROPERTY(Transient)
	TWeakObjectPtr<USaoSkillComponent> Skills;

	UPROPERTY(Transient)
	TWeakObjectPtr<USaoMotionSlotComponent> Slots;

	UPROPERTY(Transient)
	TWeakObjectPtr<ASaoWeaponActor> Weapon;

	UPROPERTY(Transient)
	TWeakObjectPtr<ACharacter> Character;

	ESaoSelfTestStep Step = ESaoSelfTestStep::WaitSetup;
	float StepTime = 0.0f;
	int32 Passed = 0;
	int32 Failed = 0;

	FVector SlotCenterWorld = FVector::ZeroVector;
	FVector WeaponRestLocation = FVector::ZeroVector;

	int32 TourSlotIndex = 0;
	int32 LungeTestSlotIndex = 0;
	int32 CrossTestSlotIndex = 2;

	FVector DashStartLocation = FVector::ZeroVector;
	float DashElapsed = 0.0f;
	float MaxDashSpeed = 0.0f;
	FVector SlowExitStartLocation = FVector::ZeroVector;

	float LastProbeClearance = 0.0f;
	int32 TrailSamplesAtSwing = 0;
	int32 TrailVertexCountAtSwing = 0;
	int32 TrailTriangleCountAtSwing = 0;
	float TrailAxisDeviationAtSwing = -1.0f;
	float HitboxScaleAtSwing = 0.0f;
	float IgnitionAtArmed = 0.0f;
	int32 CrossSwingStepIndex = 0;
};
