// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayAbilitySpecHandle.h"

#include "Progression/SaoProgressionTypes.h"
#include "SaoSkillTypes.h"
#include "SaoSkillComponent.generated.h"

class ASaoWeaponActor;
class ASaoScabbardActor;
class ASaoCrossWaveActor;
class USaoMotionSlotComponent;
class UAbilitySystemComponent;
class USoundBase;
class UHapticFeedbackEffect_Base;
class UHapticFeedbackEffect_Curve;
class USceneComponent;
class APlayerController;

/**
 * Сборка системы скиллов на пешке: единые настройки [SaoVR.Skills], оружие/ножны,
 * выдача GAS-способностей и запуск серии волн двойного удара (0 мс и +300 мс).
 */
UCLASS(ClassGroup = (SaoVR), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoSkillComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoSkillComponent();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	void Initialize(UAbilitySystemComponent* InASC, USceneComponent* InLeftHand, USceneComponent* InRightHand,
		USceneComponent* FrameOrigin, USceneComponent* FrameFacing, USaoMotionSlotComponent* InMotionSlots);

	// ------------------------------------------------------------- хват меча
	bool TryGrab(EControllerHand Hand);
	void ReleaseGrab(EControllerHand Hand);
	USceneComponent* GetHandController(EControllerHand Hand) const;
	void PlaceWeaponAtRest();

	/** Перечитать [SaoVR.Skills] (консольная команда SaoSkillsReload). */
	void ReloadSettings();

	/** Применить боевые бонусы из графа прокачки поверх настроек [SaoVR.Skills]. */
	void ApplyProgressionBonuses(const FSaoProgressionBonuses& InBonuses);

	const FSaoSkillSettings& GetSettings() const { return Settings; }

	ASaoWeaponActor* GetWeapon() const { return Weapon; }
	ASaoScabbardActor* GetScabbard() const { return Scabbard; }

	bool TrySheathWeapon(bool bIgnoreFunnelCheck = false);
	void UnsheathWeapon(bool bPlaySound = true);

	USaoMotionSlotComponent* GetMotionSlots() const { return MotionSlots.Get(); }
	UAbilitySystemComponent* GetAbilitySystem() const { return AbilitySystem.Get(); }

	// ------------------------------------------------------------ слоты и курок
	const FSaoMotionSlot* FindSlotByName(FName SlotName) const;
	bool IsWeaponTriggerHeld() const;
	float GetWeaponTriggerAlpha() const;

	// ------------------------------------------------------------ руки/уши
	FVector GetPlayerForward() const;
	void PlayHaptic(EControllerHand Hand, float Scale);
	void PlayChargeHaptic(EControllerHand Hand, float Scale);
	void PlayReadyHaptic(EControllerHand Hand, float Scale);
	void StopHaptic(EControllerHand Hand);
	void PlaySound(USoundBase* Sound, float Volume = 1.0f);

	USoundBase* GetReadySound() const { return ReadySound; }
	USoundBase* GetChargeSound() const { return ChargeSound; }
	USoundBase* GetDashSound() const { return DashSound; }

	void RunSelfTest();
	FString GetStatusString() const;

	// ------------------------------------------------- двойной удар (2-й скилл)
	/** Живой запрос тега State_CrossArmed в GAS (компонент не хранит дублирующего флага). */
	bool IsCrossStrikeArmed() const;

	/**
	 * Запустить пару закруглённых серповидных волн:
	 * полоска 1 (угол Swing1DirYZ) — сразу (0 мс), полоска 2 (угол Swing2DirYZ) — через CrossWaveSecondDelaySec (300 мс).
	 */
	void LaunchCrossStrikeWaves(const FVector2D& Swing1DirYZ, const FVector2D& Swing2DirYZ);

	/** Зарегистрировать попадание волны (телеметрия для самотеста/статуса). */
	void RecordCrossStrikeWaveLaunched(int32 WaveIndex, ASaoCrossWaveActor* WaveActor);
	void RecordCrossStrikeHit(int32 WaveIndex, AActor* Target, float AppliedDamage);
	void RecordCrossStrikeRefusal(const FString& Reason);
	void ResetCrossStrikeTelemetryForNewAttempt();

	int32 GetCrossStrikeWavesLaunched() const { return LastCrossStrikeWavesLaunched; }
	int32 GetCrossStrikeTargetsHit() const { return LastCrossStrikeTargets.Num(); }
	float GetCrossStrikeDamage() const { return LastCrossStrikeDamage; }
	int32 GetCrossStrikeRefusalCount() const { return CrossStrikeRefusalCount; }
	const FString& GetCrossStrikeRefusalReason() const { return LastCrossStrikeRefusal; }
	ASaoCrossWaveActor* GetLastCrossWave() const { return LastCrossWave.Get(); }

private:
	void LoadSettings();
	void RebuildEffectiveSettings();
	void SpawnWeapon();
	void SpawnScabbard();
	void GrantAbilities();
	bool PlaceWeaponOnRestTable();
	void ApplySettingsToWeapon();
	void BuildChargeHapticEffects();
	APlayerController* GetOwnerPlayerController() const;
	void PlayHapticEffectInternal(UHapticFeedbackEffect_Base* Effect, EControllerHand Hand, float Scale, bool bLoop, const TCHAR* LogLabel);
	void SpawnSingleCrossWave(int32 WaveIndex, const FVector2D& SlashDirYZ, const FVector& FallbackOrigin, const FVector& FallbackForward);

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Skill")
	TSubclassOf<class USaoSkillChargeAbility> ChargeAbilityClass;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Skill")
	TSubclassOf<class USaoSwordLungeAbility> LungeAbilityClass;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Skill")
	TSubclassOf<class USaoCrossStrikeAbility> CrossStrikeAbilityClass;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Skill")
	TSubclassOf<ASaoWeaponActor> WeaponClass;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Skill")
	TSubclassOf<ASaoScabbardActor> ScabbardClass;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Skill")
	ESaoWeaponSlotAnchor SlotAnchorMode = ESaoWeaponSlotAnchor::Grip;

	UPROPERTY(Transient)
	TObjectPtr<ASaoWeaponActor> Weapon;

	UPROPERTY(Transient)
	TObjectPtr<ASaoScabbardActor> Scabbard;

	UPROPERTY(Transient)
	TWeakObjectPtr<USaoMotionSlotComponent> MotionSlots;

	UPROPERTY(Transient)
	TWeakObjectPtr<UAbilitySystemComponent> AbilitySystem;

	UPROPERTY(Transient)
	TWeakObjectPtr<USceneComponent> PlayerOrigin;

	UPROPERTY(Transient)
	TWeakObjectPtr<USceneComponent> PlayerFacing;

	UPROPERTY(Transient)
	TWeakObjectPtr<USceneComponent> LeftHand;

	UPROPERTY(Transient)
	TWeakObjectPtr<USceneComponent> RightHand;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> ReadySound;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> ChargeSound;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> DashSound;

	UPROPERTY(Transient)
	TObjectPtr<UHapticFeedbackEffect_Base> HapticEffect;

	UPROPERTY(Transient)
	TObjectPtr<UHapticFeedbackEffect_Curve> ChargeHapticEffect;

	UPROPERTY(Transient)
	TObjectPtr<UHapticFeedbackEffect_Curve> ReadyHapticEffect;

	FSaoSkillSettings BaseSettings;
	FSaoSkillSettings Settings;
	FSaoProgressionBonuses ActiveProgressionBonuses;
	TArray<FSaoMotionSlot> ParsedSlots;

	FString WeaponMeshPath;
	FVector GripOffset = FVector::ZeroVector;
	FRotator GripRotation = FRotator(-75.0f, 0.0f, 0.0f);
	float MeshScale = 0.82f;
	int32 IgnitionMaterialSlot = 1;
	float SlotSpeedSmoothing = 0.05f;
	float GrabDistanceCm = 35.0f;
	FVector WeaponRestOffset = FVector(5.0f, 10.0f, -20.0f);

	FGameplayAbilitySpecHandle ChargeAbilityHandle;
	FGameplayAbilitySpecHandle LungeAbilityHandle;
	FGameplayAbilitySpecHandle CrossStrikeAbilityHandle;

	FTimerHandle CrossWaveSecondTimerHandle;

	UPROPERTY(Transient)
	TWeakObjectPtr<ASaoCrossWaveActor> LastCrossWave;

	// ------- телеметрия последнего двойного удара -------
	int32 LastCrossStrikeWavesLaunched = 0;
	TSet<TWeakObjectPtr<AActor>> LastCrossStrikeTargets;
	float LastCrossStrikeDamage = 0.0f;
	int32 CrossStrikeRefusalCount = 0;
	FString LastCrossStrikeRefusal;
};
