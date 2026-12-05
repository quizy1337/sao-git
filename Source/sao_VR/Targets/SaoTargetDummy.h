// Copyright Epic Games, Inc. All Rights Reserved.
//
// Тренировочная мишень-сущность для тестов меча и урона.
//
// Это полноценная сущность проекта, а не декорация:
//   * UHealthComponent  — общий пул HP (тот же, что у игрока и мобов);
//   * USaoHostilityComponent + USaoHostilityMarkerComponent — метка враждебности
//     (красный ромб над головой), роль Mob, без эскалации;
//   * USaoHealthBeltComponent — HP-пояс вокруг середины роста (требование quizy).
//
// Тело — тренировочный столб (pell): вертикальная стойка, перекладина, голова
// и круглый щит-мишень. Всё из примитивов движка, без ассетов. Попадание меча
// приходит штатным путём (ASaoWeaponActor -> UHealthComponent::ApplyDamage),
// поэтому мишень сразу годится для проверки урона, порогов цвета и смерти.
//
// Реакция на удар — затухающее качание вокруг основания (HitPivot). Это не
// анимация ассета, а чистая математика пружины, поэтому её видно и без AnimBP.

#pragma once

#include "CoreMinimal.h"
#include "Hostility/SaoHostilityCharacter.h"

#include "SaoTargetDummy.generated.h"

class UHealthComponent;
class USaoHealthBeltComponent;
class USceneComponent;
class UStaticMeshComponent;

UCLASS()
class SAO_VR_API ASaoTargetDummy : public ASaoHostilityCharacter
{
	GENERATED_BODY()

public:
	ASaoTargetDummy();

	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// ------------------------------------------------------------------ части

	/** HP-пояс: дуга 1/3 кольца на середине роста. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Target")
	TObjectPtr<USaoHealthBeltComponent> HealthBelt = nullptr;

	/** Основание качания при ударе (стойка стоит на нём). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Target")
	TObjectPtr<USceneComponent> HitPivot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Target")
	TObjectPtr<UStaticMeshComponent> CrossBar = nullptr;

	/** Низ стойки (ноги): мишень шире и читается как тренировочный болван. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Target")
	TObjectPtr<UStaticMeshComponent> LegsMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Target")
	TObjectPtr<UStaticMeshComponent> HeadMesh = nullptr;

	/** Круглый щит-мишень на груди стойки. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Target")
	TObjectPtr<UStaticMeshComponent> TargetBoard = nullptr;

	/**
	 * Модель мишени-«груши» на деревянной ножке (Tools/target_pear, game-ready ассет
	 * /Game/SaoAssets/Targets/SM_PearDummy). Если ассет не найден, остаются примитивы.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Target")
	TObjectPtr<UStaticMeshComponent> PearMesh = nullptr;

	// ------------------------------------------------------------------ API

	/** Доля HP 0..1 (для HUD/тестов). */
	UFUNCTION(BlueprintPure, Category = "Sao|Target")
	float GetHealthFraction() const;

	/** Полная высота сущности, см (капсула). */
	UFUNCTION(BlueprintPure, Category = "Sao|Target")
	float GetEntityHeightCm() const;

	/** Вернуть мишень в живое состояние с полным HP (в том числе скрытую после смерти). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Target")
	void ResetTargetHealth();

	/** Нанести урон в обход меча — для консольных тестов и автотестов. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Target")
	float ApplyTestDamage(float Amount);

protected:
	UFUNCTION()
	void HandleDamaged(float DamageAmount, AActor* DamageCauser, AController* InstigatorController);

	/** Прочитать [SaoVR.Targets] из DefaultGame.ini (до BeginPlay, чтобы HP был верным). */
	void LoadSettings();

	void ResetHitReaction();

	// ------------------------------------------------------------------ качание

	/** Жёсткость пружины качания, 1/с^2. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sao|Target|Hit Reaction", meta = (ClampMin = "1.0"))
	float HitWobbleStiffness = 90.0f;

	/** Демпфирование качания, 1/с. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sao|Target|Hit Reaction", meta = (ClampMin = "0.1"))
	float HitWobbleDamping = 8.0f;

	/** Максимальный начальный импульс качания, град/с. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sao|Target|Hit Reaction", meta = (ClampMin = "0.0"))
	float HitWobbleImpulseDegPerSec = 85.0f;

	float WobblePitchDeg = 0.0f;
	float WobblePitchVelocity = 0.0f;
	float WobbleRollDeg = 0.0f;
	float WobbleRollVelocity = 0.0f;
	int32 HitCounter = 0;
};