// Copyright Epic Games, Inc. All Rights Reserved.
//
// Парирование меч-меч (требование quizy 2026-12-01):
//   * клинки при столкновении отскакивают (оба);
//   * обе стороны получают 1 с «неуязвимости от этого столкновения» — случайное
//     касание после отскока урона не наносит;
//   * в точке контакта — искры и звук стали об сталь;
//   * удар, который парировали, не наносит урон ни игроку, ни мобу.
//
// Почему подсистема, а не компонент на оружии: столкновение — свойство ПАРЫ
// клинков, и решать его должен один арбитр, а не два компонента, спорящих, чей
// удар «настоящий». Подсистема видит все зарегистрированные клинки, считает
// расстояние между отрезками лезвий и хранит обоюдную неуязвимость.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

#include "SaoParrySubsystem.generated.h"

class ASaoWeaponActor;
class USoundBase;

/** Пара «кто с кем» уже парировала: до какого времени урон между ними погашен. */
struct FSaoParryImmunity
{
	TWeakObjectPtr<const AActor> First;
	TWeakObjectPtr<const AActor> Second;
	double ExpirySeconds = 0.0;
};

/** Кулдаун пары клинков, чтобы один взмах не рождал десяток «парирований». */
struct FSaoClashCooldown
{
	TWeakObjectPtr<const AActor> FirstWeapon;
	TWeakObjectPtr<const AActor> SecondWeapon;
	double NextAllowedTime = 0.0;
};

/** Настройки из секции [SaoVR.Parry] (DefaultGame.ini). */
struct FSaoParrySettings
{
	bool bEnabled = true;
	/** Насколько близко должны сойтись отрезки лезвий, см. */
	float ClashDistanceCm = 9.0f;
	/** Минимальная скорость кончика хотя бы одного клинка, м/с. */
	float MinClashSpeedMps = 3.0f;
	/** Пауза между парированиями одной пары клинков, с. */
	float PairCooldownSeconds = 0.40f;
	/** Обоюдная неуязвимость после парирования, с (требование quizy: 1.0). */
	float ImmunitySeconds = 1.0f;
	/** Отскок клинка, см. */
	float RecoilCm = 11.0f;
	/** Длительность отскока, с. */
	float RecoilSeconds = 0.17f;
	/** Сила тактильного отклика 0..1. */
	float HapticScale = 0.85f;
};

DECLARE_MULTICAST_DELEGATE_FourParams(FOnSaoBladeParry, ASaoWeaponActor* /*First*/,
	ASaoWeaponActor* /*Second*/, const FVector& /*Point*/, const FVector& /*Normal*/);

/**
 * Арбитр столкновений клинков. Тикает подсистема мира, а не оружие: пара
 * проверяется один раз за кадр независимо от того, сколько клинков в мире.
 */
UCLASS()
class SAO_VR_API USaoParrySubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Подсистема ближайшего мира; null, если мира нет. */
	static USaoParrySubsystem* Get(const UObject* WorldContext);

	void RegisterWeapon(ASaoWeaponActor* Weapon);
	void UnregisterWeapon(ASaoWeaponActor* Weapon);

	/** Уже парировали и ещё не прошла секунда? Тогда урон между этими акторами не идёт. */
	UFUNCTION(BlueprintPure, Category = "Sao|Parry")
	bool IsImmune(const AActor* First, const AActor* Second) const;

	/** Выдать неуязвимость паре вручную (тесты и будущие способности). */
	void AddImmunity(AActor* First, AActor* Second, float Seconds);

	/** Принудительно разрешить столкновение (отладка/самотест), без проверки расстояния. */
	bool ForceClash(ASaoWeaponActor* First, ASaoWeaponActor* Second, const FVector& PointOverride = FVector::ZeroVector);

	/** Проверка геометрии без мира: отрезки лезвий сошлись? */
	static bool SegmentsClash(const FVector& A0, const FVector& A1, const FVector& B0, const FVector& B1,
		float ThresholdCm, FVector& OutPoint, FVector& OutNormal);

	const TArray<TWeakObjectPtr<ASaoWeaponActor>>& GetWeapons() const { return Weapons; }
	const FSaoParrySettings& GetSettings() const { return Settings; }
	void ReloadSettings();

	int32 GetParryCount() const { return ParryCount; }
	int32 GetImmunityCount() const;
	double GetLastParryTime() const { return LastParryTime; }
	FVector GetLastParryPoint() const { return LastParryPoint; }

	void ResetStats();

	FOnSaoBladeParry OnBladeParried;

private:
	void ResolveClash(ASaoWeaponActor* First, ASaoWeaponActor* Second, const FVector& Point, const FVector& Normal);
	void PlayEffects(ASaoWeaponActor* First, ASaoWeaponActor* Second, const FVector& Point, const FVector& Normal);
	double GetTimeSeconds() const;
	bool IsCoolingDown(const ASaoWeaponActor* First, const ASaoWeaponActor* Second, double Now) const;
	void MarkCooldown(const ASaoWeaponActor* First, const ASaoWeaponActor* Second, double Now);
	void Prune(double Now);

	TArray<TWeakObjectPtr<ASaoWeaponActor>> Weapons;
	TArray<FSaoParryImmunity> Immunities;
	TArray<FSaoClashCooldown> Cooldowns;
	TArray<TObjectPtr<USoundBase>> ClashSounds;

	FSaoParrySettings Settings;
	int32 ParryCount = 0;
	double LastParryTime = -1.0;
	FVector LastParryPoint = FVector::ZeroVector;
};
