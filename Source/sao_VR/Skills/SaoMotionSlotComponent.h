// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"

#include "SaoSkillTypes.h"
#include "SaoMotionSlotComponent.generated.h"

class ASaoWeaponActor;
class UAbilitySystemComponent;
class USaoVRHandsComponent;
class USceneComponent;

/**
 * Сенсор 4 симметричных motion-слотов с проверкой зажатия курка.
 *
 * Отслеживает положение точки-якоря оружия в системе координат игрока (VROrigin + Yaw HMD),
 * проверяет курок ведущей руки с гистерезисом и рассылает GAS-события только при активном
 * предохранителе (RequireTrigger).
 */
UCLASS(ClassGroup = (SaoVR), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoMotionSlotComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoMotionSlotComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Определения слотов (обычно приходят из [SaoVR.Skills] через USaoSkillComponent). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sao|MotionSlot")
	TArray<FSaoMotionSlot> Slots;

	/** Оружие, за которым следим. */
	void SetWeapon(ASaoWeaponActor* InWeapon);

	ASaoWeaponActor* GetWeapon() const;

	/** Система координат игрока: начало (VROrigin) и объект, задающий Yaw (камера HMD). */
	void SetPlayerFrame(USceneComponent* InOrigin, USceneComponent* InFacing);

	/** Обновить пороги курка (из [SaoVR.Skills]). */
	void SetTriggerThresholds(float InActivationThreshold, float InReleaseThreshold);

	/** Программный оверрайд курка для изолированных тестов без ввода. */
	void SetTriggerOverride(bool bEnabled, float InAlpha = 0.0f);

	/** Какой точкой оружия проверяется попадание в слот. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sao|MotionSlot")
	ESaoWeaponSlotAnchor AnchorMode = ESaoWeaponSlotAnchor::Grip;

	/** Окно сглаживания скорости, сек: защита от одиночных выбросов трекинга. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sao|MotionSlot")
	float SpeedSmoothingWindow = 0.05f;

	/** Порог нажатия курка ведущей руки 0..1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sao|MotionSlot")
	float TriggerActivationThreshold = 0.70f;

	/** Порог отпускания курка 0..1 (гистерезис ниже ActivationThreshold). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sao|MotionSlot")
	float TriggerReleaseThreshold = 0.50f;

	/** Состояние в текущем кадре. */
	const FSaoMotionSlotState& GetState() const { return State; }

	bool IsWeaponInSlot() const { return State.bInside; }
	bool IsWeaponTriggerHeld() const { return State.bTriggerHeld; }
	float GetWeaponTriggerAlpha() const { return State.TriggerAlpha; }

	/** Найти слот по индексу/имени. */
	const FSaoMotionSlot* FindSlotByIndex(int32 Index) const;
	const FSaoMotionSlot* FindSlotByName(FName SlotName) const;

	/** Мировая точка оружия, которой проверяются слоты. */
	FVector GetSlotAnchorPointWorld() const;

	/** Позиция кончика лезвия (без дрожи) в системе координат игрока, см. */
	FVector GetWeaponBladeTipInPlayerFrame() const;

	/** Трансформ «системы координат игрока» (начало + yaw взгляда). */
	FTransform GetPlayerFrameTransform() const;

	/** Сколько слотов включено. */
	int32 GetNumEnabledSlots() const;

private:
	USaoVRHandsComponent* ResolveHands() const;
	float ReadWeaponTriggerAlpha() const;
	void BroadcastSlotEvent(const FGameplayTag& Tag, float Magnitude, FName SlotName) const;

	UPROPERTY(Transient)
	TWeakObjectPtr<ASaoWeaponActor> Weapon;

	UPROPERTY(Transient)
	TWeakObjectPtr<USceneComponent> FrameOrigin;

	UPROPERTY(Transient)
	TWeakObjectPtr<USceneComponent> FrameFacing;

	UPROPERTY(Transient)
	mutable TWeakObjectPtr<USaoVRHandsComponent> CachedHands;

	FSaoMotionSlotState State;

	FVector PrevAnchorPoint = FVector::ZeroVector;
	FVector PrevFrameLocation = FVector::ZeroVector;
	bool bHasPrevAnchor = false;
	float SmoothedSpeed = 0.0f;
	bool bBroadcastEnabled = false;

	bool bTriggerHeldLatched = false;
	int32 LastRawSlotIndex = INDEX_NONE;

	bool bUseTriggerOverride = false;
	float TriggerOverrideAlpha = 0.0f;
};
