// Copyright Epic Games, Inc. All Rights Reserved.
//
// Спарринг-груша с руками и головой (требование quizy 2026-12-01).
//
// Два режима одной сущности:
//   Shield — стоит в стойке со щитом (анимация Idle_Guard): щит держит удары
//            полностью, как стена (USaoShieldGuardComponent), искры от щита;
//   Sword  — зацикленно машет мечом (анимация Swing_Loop): меч — штатный
//            ASaoWeaponActor, поэтому парирование меч-меч работает тем же
//            арбитром USaoParrySubsystem, что и у игрока.
//
// Модель — скелетный меш SK_PearFighter (Tools/sparring_pear, Blender 5.2):
// деревянная груша на ножке, две руки на железных петлях, деревянная голова
// с нарисованным лицом. Меч и щит крепятся к костям socket_sword/socket_shield.

#pragma once

#include "CoreMinimal.h"
#include "Hostility/SaoHostilityCharacter.h"

#include "SaoSparringPear.generated.h"

class ASaoWeaponActor;
class UAnimSequenceBase;
class USaoHealthBeltComponent;
class USaoShieldGuardComponent;
class USceneComponent;
class USkeletalMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** Что делает груша: держит щит или машет мечом. */
UENUM(BlueprintType)
enum class ESaoSparringPearMode : uint8
{
	Shield	UMETA(DisplayName = "Shield (держит щит)"),
	Sword	UMETA(DisplayName = "Sword (машет мечом)"),
	MAX		UMETA(Hidden)
};

UCLASS()
class SAO_VR_API ASaoSparringPear : public ASaoHostilityCharacter
{
	GENERATED_BODY()

public:
	ASaoSparringPear();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ------------------------------------------------------------------ части

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Sparring")
	TObjectPtr<USkeletalMeshComponent> FighterMesh = nullptr;

	/** Промежуточный пивот 1:1 под щит: гасит масштаб кости (100) до крепления меша/коллайдера. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Sparring")
	TObjectPtr<USceneComponent> ShieldMount = nullptr;

	/** Промежуточный пивот 1:1 под меч: гасит масштаб кости (100), иначе вибрация/отскок умножаются на 100. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Sparring")
	TObjectPtr<USceneComponent> SwordMount = nullptr;

	/** Видимый щит (меш агента); коллизию держит ShieldGuard. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Sparring")
	TObjectPtr<UStaticMeshComponent> ShieldMesh = nullptr;

	/** Твёрдый диск щита: 100% блок клинка + искры/звук. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Sparring")
	TObjectPtr<USaoShieldGuardComponent> ShieldGuard = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Sparring")
	TObjectPtr<USaoHealthBeltComponent> HealthBelt = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Sparring")
	ESaoSparringPearMode Mode = ESaoSparringPearMode::Sword;

	// ------------------------------------------------------------------ API

	UFUNCTION(BlueprintCallable, Category = "Sao|Sparring")
	void SetMode(ESaoSparringPearMode NewMode);

	UFUNCTION(BlueprintPure, Category = "Sao|Sparring")
	ESaoSparringPearMode GetMode() const { return Mode; }

	UFUNCTION(BlueprintPure, Category = "Sao|Sparring")
	bool IsGuardUp() const;

	UFUNCTION(BlueprintPure, Category = "Sao|Sparring")
	ASaoWeaponActor* GetWeapon() const { return Weapon; }

	UFUNCTION(BlueprintPure, Category = "Sao|Sparring")
	float GetHealthFraction() const;

	/** Точка в мире закрыта щитом этой груши? (гашение урона в USaoBladeHitComponent) */
	UFUNCTION(BlueprintPure, Category = "Sao|Sparring")
	bool IsShieldBlockingPoint(const FVector& WorldPoint) const;

	/** Перечитать [SaoVR.Sparring] и пересобрать ассеты (для отладки). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Sparring")
	void ApplySettings();

	/** Заново запустить анимацию режима. */
	void RestartAnimation();

	/** Принудительно запустить конкретный удар по индексу (0..N-1). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Sparring")
	bool PlaySwingIndex(int32 Index);

	/** Перейти к следующему удару (с другой стороны). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Sparring")
	void AdvanceSwingSequence();

	UFUNCTION(BlueprintPure, Category = "Sao|Sparring")
	int32 GetSwingCount() const { return SwingAnimations.Num(); }

	UFUNCTION(BlueprintPure, Category = "Sao|Sparring")
	int32 GetCurrentSwingIndex() const { return CurrentSwingIndex; }

	UFUNCTION(BlueprintPure, Category = "Sao|Sparring")
	FString GetCurrentSwingName() const;

	/** Отладочный доворот меша под импорт FBX (SaoSpar.Yaw). */
	void SetMeshYawForDebug(float NewYawDeg);

	/** Отладочный доворот щита в мире (0/90/180/270) — подбор под оси меша. */
	void SetShieldYawForDebug(float NewYawDeg);

	/** Нанести урон в обход меча — для консольных тестов. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Sparring")
	float ApplyTestDamage(float Amount);

protected:
	virtual void Respawn() override;

private:
	void LoadAndAttachAssets();
	void AttachShield();
	void SpawnWeapon();
	void DestroyWeapon();
	void PlayModeAnimation();
	bool StartSwingClip(int32 Index);
	int32 ChooseNextSwingIndex() const;

	/** Запланировать звук взмаха к середине клипа (вычищается в EndPlay). */
	void ScheduleSwingAudio(int32 SwingIndex);

	FTimerHandle SwingSoundTimer;

	UPROPERTY()
	TObjectPtr<ASaoWeaponActor> Weapon = nullptr;

	UPROPERTY()
	TObjectPtr<UAnimSequenceBase> IdleAnimation = nullptr;

	UPROPERTY()
	TObjectPtr<UAnimSequenceBase> IdleCombatAnimation = nullptr;

	UPROPERTY()
	TArray<TObjectPtr<UAnimSequenceBase>> SwingAnimations;

	UPROPERTY()
	TObjectPtr<UStaticMesh> ShieldAsset = nullptr;

	UPROPERTY()
	TObjectPtr<UStaticMesh> SwordAsset = nullptr;

	int32 CurrentSwingIndex = 0;
	int32 CompletedSwingsCount = 0;
	bool bInSwingPause = false;
	float SwingPauseRemaining = 0.0f;

	// ---------------------------------------------------------------- ini
	FString MeshPath;
	FString IdleAnimPath;
	FString IdleCombatAnimPath;
	FString SwingAnimPath;
	TArray<FString> SwingAnimPaths;
	bool bRandomizeSwings = true;
	float SwingPauseSeconds = 0.0f;
	FString ShieldMeshPath;
	FString SwordMeshPath;
	FString ShieldSocketName;
	FString SwordSocketName;
	float MeshYawDeg = 90.0f;
	FVector ShieldRelLocation = FVector(0.0f, 10.0f, 0.0f);
	FRotator ShieldRelRotation = FRotator(0.0f, 180.0f, 0.0f);
	FVector SwordRelLocation = FVector::ZeroVector;
	FRotator SwordRelRotation = FRotator(-90.0f, 0.0f, 0.0f);
	float SwordDamage = 18.0f;
	float SwingPlayRate = 1.0f;
	float ShieldDiameterCm = 70.0f;
};
