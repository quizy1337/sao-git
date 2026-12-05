// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "SaoScabbardActor.generated.h"

class ASaoWeaponActor;
class UAudioComponent;
class UBoxComponent;
class USaoSkillComponent;
class USceneComponent;
class USoundBase;
class UStaticMeshComponent;

/**
 * Ножны для меча на спине игрока (за правым плечом).
 *
 * Особенности:
 *  - Следуют за телом игрока (позиция камеры HMD + только Yaw взгляда, чтобы наклон
 *    головы не переворачивал ножны).
 *  - Воронка (Funnel) — усечённый конус перед устьем ножен + BoxComponent для отладки.
 *    Когда меч отпускают в воронке, он НЕ телепортируется: физика сразу гасится,
 *    а меч плавно заводится по кривой воронки в устье и скользит до упора гарды
 *    в локальной системе ножен (даже если игрок идёт или поворачивается).
 *  - При входе меча в воронку в руке даётся лёгкий haptic-отклик.
 *  - При убирании и доставании проигрываются CC0-звуки.
 */
UCLASS(Blueprintable)
class SAO_VR_API ASaoScabbardActor : public AActor
{
	GENERATED_BODY()

public:
	ASaoScabbardActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// ------------------------------------------------------------------ части
	UFUNCTION(BlueprintCallable, Category = "Sao|Scabbard")
	UStaticMeshComponent* GetScabbardMesh() const { return ScabbardMesh; }

	UFUNCTION(BlueprintCallable, Category = "Sao|Scabbard")
	UBoxComponent* GetFunnelComponent() const { return FunnelComponent; }

	// ------------------------------------------------------------------ привязка и настройки
	/** Задать компоненты игрока, за которыми следуют ножны (обычно VRCamera + VRCamera). */
	void SetFollowTarget(USceneComponent* InOrigin, USceneComponent* InFacing, USaoSkillComponent* InSkillComp = nullptr);

	/** Перечитать параметры ножен из [SaoVR.Skills] (Config/DefaultGame.ini). */
	void LoadSettings();

	/** Обновить мировую позу ножен на спине игрока прямо сейчас. */
	void UpdateBackAttachment();

	// ------------------------------------------------------------------ интерфейс
	/** Попадает ли мировая точка в усечённый конус воронки. */
	bool IsPointInFunnel(const FVector& WorldPoint) const;

	/** Попадает ли меч (кончик, лезвие или рукоять) в воронку ножен. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Scabbard")
	bool IsWeaponInFunnel(const ASaoWeaponActor* Weapon) const;

	/** Дотянулась ли рука до зоны хвата меча за правым плечом. */
	bool IsHandInGrabZone(const FVector& HandWorld) const;

	/** Мировая точка устья ножен (для отладки и тестов). */
	FVector GetMouthWorldLocation() const;

	/** Мировая точка центра входа воронки (перед устьем, для тестов). */
	FVector GetFunnelEntryWorldLocation() const;

	/** Мировая точка зоны хвата рукояти за плечом (для тестов). */
	FVector GetGrabAnchorWorldLocation() const;

	/**
	 * Попытаться убрать меч в ножны.
	 * Если bIgnoreFunnelCheck=false, проверяет попадание меча в воронку.
	 * Возвращает true, если меч принят и пошёл плавный заход в ножны.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sao|Scabbard")
	bool TrySheathWeapon(ASaoWeaponActor* Weapon, bool bIgnoreFunnelCheck = false);

	/** Достать меч из ножен (или прервать плавное убирание при перехвате). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Scabbard")
	void UnsheathWeapon(bool bPlaySound = true);

	/** Текущий меч в ножнах (или в процессе убирания). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Scabbard")
	ASaoWeaponActor* GetSheathedWeapon() const { return SheathedWeapon; }

	/** Заняты ли ножны (меч внутри или сейчас заходит). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Scabbard")
	bool IsOccupied() const { return SheathedWeapon != nullptr; }

	/** Идёт ли сейчас плавная анимация захода меча по воронке. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Scabbard")
	bool IsSheathing() const { return bIsSheathing; }

	/** Текущий прогресс захода [0..1] (для тестов). */
	float GetSheathProgress() const { return SheathDuration > 0.0f ? FMath::Clamp(SheathElapsed / SheathDuration, 0.0f, 1.0f) : 1.0f; }

	/** Строка состояния для SaoScabbard.Status. */
	FString GetStatusString() const;

	// ------------------------------------------------------------------ параметры
	/** Смещение устья ножен относительно глаз игрока (X вперёд, Y вправо, Z вверх), см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	FVector BackOffsetCm = FVector(-18.0f, 18.0f, -12.0f);

	/** Направление канала ножен в системе игрока (от устья к наконечнику). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	FVector BackDirection = FVector(-0.08f, -0.52f, -0.85f);

	/** Подсказка нормали плоской стороны ножен (прижата к спине). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	FVector BackNormalHint = FVector(-1.0f, 0.0f, 0.2f);

	/** Вылет воронки перед устьем (-X), см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	float FunnelFrontCm = 45.0f;

	/** Глубина воронки внутрь ножен (+X), см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	float FunnelDepthCm = 35.0f;

	/** Радиус широкого входа воронки, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	float FunnelEntryRadiusCm = 28.0f;

	/** Радиус воронки у устья ножен, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	float FunnelMouthRadiusCm = 14.0f;

	/** Радиус зоны хвата за правым плечом, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	float ScabbardGrabRadiusCm = 35.0f;

	/** Длительность плавного захода меча по воронке, сек. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	float SheathDurationSec = 0.42f;

	/** Дистанция направляющей точки воронки перед устьем, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	float FunnelSlideDistanceCm = 32.0f;

	/** Отступ гарды перед устьем в убранном состоянии, см (чтобы крылья гарды не врезались в ободок). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	float SeatedMouthOffsetCm = 3.5f;

	/** Поворот плоскости клинка вокруг оси ножен, град (для KiritoSword2 = +43° в UE). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	float SheathRollOffsetDeg = 43.0f;

	/** Громкость и тон звуков ножен. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	float SheathSoundVolume = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	float SheathSoundPitch = 1.0f;

	/** Сила лёгкого haptic-импульса при входе меча в воронку. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	float FunnelHapticScale = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	TObjectPtr<USoundBase> SheathSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Scabbard")
	TObjectPtr<USoundBase> UnsheathSound;

private:
	void UpdateFunnelShape();
	void FinishSheathing();
	FTransform ComputeSeatedFrameLocal(const ASaoWeaponActor* Weapon) const;
	void ApplyWeaponFrameLocal(ASaoWeaponActor* Weapon, const FTransform& FrameLocal) const;

	UPROPERTY(VisibleAnywhere, Category = "Sao|Scabbard")
	TObjectPtr<UStaticMeshComponent> ScabbardMesh;

	UPROPERTY(VisibleAnywhere, Category = "Sao|Scabbard")
	TObjectPtr<UBoxComponent> FunnelComponent;

	UPROPERTY(VisibleAnywhere, Category = "Sao|Scabbard")
	TObjectPtr<UAudioComponent> AudioComponent;

	UPROPERTY(Transient)
	TWeakObjectPtr<USceneComponent> FollowOrigin;

	UPROPERTY(Transient)
	TWeakObjectPtr<USceneComponent> FollowFacing;

	UPROPERTY(Transient)
	TWeakObjectPtr<USaoSkillComponent> SkillComponent;

	UPROPERTY(Transient)
	TObjectPtr<ASaoWeaponActor> SheathedWeapon;

	FString ScabbardMeshPath;
	FString SheathSoundPath;
	FString UnsheathSoundPath;

	bool bIsSheathing = false;
	bool bWasHeldWeaponInFunnel = false;
	float SheathElapsed = 0.0f;
	float SheathDuration = 0.42f;

	FTransform StartFrameLocal = FTransform::Identity;
	FTransform EntryFrameLocal = FTransform::Identity;
	FTransform SeatedFrameLocal = FTransform::Identity;
};
