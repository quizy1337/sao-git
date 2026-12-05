// Copyright Epic Games, Inc. All Rights Reserved.
//
// Смерть моба в стиле SAO:
//   1. Залагивание (LagSeconds = 1.0 с): моб замирает в текущей позе, не падает на землю.
//   2. Сине-бирюзовый глитч (GlitchSeconds = 0.60 с): OverlayMaterial M_SaoMobGlitch
//      на теле + объёмные глитч-полосы ASaoDeathGlitch + дискретный цифровой джиттер.
//   3. Распад (Shattered): сразу после глитча тело исчезает, и в тот же момент
//      появляются бирюзовые осколки ASaoDeathShards.
//
// Почему отдельный компонент, а не код внутри ASaoBoarCharacter:
//   * ту же последовательность используют и ASaoBoarCharacter, и ASaoMobCharacter;
//   * тик компонента выключен всегда, кроме короткой глитч-фазы (0.6 с), поэтому
//     в обычном бою и при culling компонент не стоит ни микросекунды в VR.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"

#include "SaoMobDeathComponent.generated.h"

class ASaoDeathGlitch;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMeshComponent;

UENUM(BlueprintType)
enum class ESaoMobDeathPhase : uint8
{
	None		UMETA(DisplayName = "Жив"),
	Lag			UMETA(DisplayName = "Залагивание"),
	Glitch		UMETA(DisplayName = "Глитч"),
	Shattered	UMETA(DisplayName = "Распался")
};

UCLASS(ClassGroup=(SaoVR), meta=(BlueprintSpawnableComponent))
class SAO_VR_API USaoMobDeathComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoMobDeathComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	/**
	 * Запустить 3-фазную смерть моба: залагивание -> сине-бирюзовый глитч ->
	 * исчезновение тела и бирюзовые осколки. Идемпотентно.
	 */
	void BeginDeath(UMeshComponent* InTargetMesh, FSimpleDelegate InOnShatter = FSimpleDelegate());

	/** Сбросить состояние смерти при респавне (снять паузу анимации, оверлей и таймеры). */
	void ResetDeath();

	UFUNCTION(BlueprintPure, Category = "Sao|MobDeath")
	ESaoMobDeathPhase GetDeathPhase() const { return Phase; }

	static const TCHAR* PhaseToString(ESaoMobDeathPhase InPhase);

	// -------------------------------------------------------------- настройки

	/** Сколько секунд моб залагивает в текущей позе до начала глитча. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|MobDeath", meta = (ClampMin = "0.0"))
	float LagSeconds = 1.0f;

	/** Длительность сине-бирюзового глитч-эффекта перед распадом, с. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|MobDeath", meta = (ClampMin = "0.05"))
	float GlitchSeconds = 0.60f;

	/** Частота дискретных цифровых рывков меша во время глитча, Гц. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|MobDeath", meta = (ClampMin = "4.0"))
	float GlitchJitterHz = 24.0f;

	/** Максимальная амплитуда цифрового джиттера меша, см. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|MobDeath", meta = (ClampMin = "0.0"))
	float GlitchJitterAmplitudeCm = 5.5f;

	/** Электрик-синий тон глитча. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|MobDeath")
	FLinearColor GlitchBlueColor = FLinearColor(0.01f, 0.12f, 1.0f, 0.95f);

	/** Яркий бирюзовый тон глитча. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|MobDeath")
	FLinearColor GlitchTealColor = FLinearColor(0.0f, 0.90f, 0.82f, 0.95f);

	/** Количество бирюзовых осколков при распаде. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|MobDeath", meta = (ClampMin = "1", ClampMax = "128"))
	int32 ShardCount = 36;

	/** Время жизни бирюзовых осколков, с. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|MobDeath", meta = (ClampMin = "0.1"))
	float ShardLifeSeconds = 1.2f;

	/** Основной бирюзовый цвет осколков моба. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|MobDeath")
	FLinearColor ShardColor = FLinearColor(0.02f, 0.88f, 0.86f, 0.95f);

	/** Светло-бирюзовая кромка осколков моба. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|MobDeath")
	FLinearColor ShardEdgeColor = FLinearColor(0.28f, 0.98f, 0.95f, 0.95f);

	/** Яркость бирюзовых осколков (чтобы уверенно читались на светлом камне). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|MobDeath", meta = (ClampMin = "0.1"))
	float ShardIntensity = 1.6f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|MobDeath")
	TObjectPtr<UMaterialInterface> GlitchOverlayMaterial = nullptr;

private:
	void StartGlitchPhase();
	void FinishGlitchAndShatter();
	void RestoreMeshTransformAndOverlay();
	FBox ComputeBodyBounds() const;

	UPROPERTY(Transient)
	TObjectPtr<UMeshComponent> TargetMesh = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> GlitchMID = nullptr;

	TWeakObjectPtr<ASaoDeathGlitch> ActiveGlitchActor;
	FSimpleDelegate OnShatterCallback;
	FTimerHandle LagTimer;

	ESaoMobDeathPhase Phase = ESaoMobDeathPhase::None;
	FVector BaseRelativeLocation = FVector::ZeroVector;
	FVector BaseRelativeScale = FVector::OneVector;
	bool bHasSavedTransform = false;

	float GlitchElapsed = 0.0f;
	float JitterAccum = 0.0f;
};
