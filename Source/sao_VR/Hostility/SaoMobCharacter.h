// Copyright Epic Games, Inc. All Rights Reserved.
//
// Моб системы враждебности.
//
//   * зелёный — стоит на месте, никого не трогает;
//   * жёлтый  — стоит на месте, но от полученного урона становится красным
//               (это делает UHostilityComponent) и мстит конкретному обидчику;
//   * красный — сам ищет ближайшего человека в радиусе агро, идёт к нему и бьёт.
//
// ИИ намеренно без Behavior Tree/NavMesh: один тик, прямая ходьба по вектору.
// Так систему можно проверить на любом уровне, включая пустой демо-стенд.

#pragma once

#include "CoreMinimal.h"
#include "Hostility/SaoHostilityCharacter.h"
#include "SaoMobCharacter.generated.h"

class USaoMobDeathComponent;

UCLASS()
class SAO_VR_API ASaoMobCharacter : public ASaoHostilityCharacter
{
	GENERATED_BODY()

public:
	ASaoMobCharacter();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Радиус поиска цели, см (красный моб идёт к ближайшему человеку в этом радиусе). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob", meta = (ClampMin = "0.0"))
	float AggroRadiusCm = 2500.0f;

	/** Дистанция удара, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob", meta = (ClampMin = "10.0"))
	float AttackRangeCm = 190.0f;

	/** Скорость преследования, см/с. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob", meta = (ClampMin = "1.0"))
	float ChaseSpeedCmS = 240.0f;

	/** Урон одного удара. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob", meta = (ClampMin = "0.0"))
	float AttackDamage = 8.0f;

	/** Пауза между ударами, секунды. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob", meta = (ClampMin = "0.1"))
	float AttackIntervalSeconds = 1.6f;

	/** Награда за убийство моба для окна Result (Exp / Col / Items). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob|Reward", meta = (ClampMin = "0"))
	int32 RewardExp = 120;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob|Reward", meta = (ClampMin = "0"))
	int32 RewardCol = 60;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob|Reward", meta = (ClampMin = "0"))
	int32 RewardItems = 1;

	/** Моб стал красным из-за урона: запомнить обидчика (мстит именно ему). */
	void OnEscalatedToRed(AActor* Attacker);

	/** Принудительно задать цель мести (отладка/демо). */
	UFUNCTION(BlueprintCallable, Category = "Mob")
	void SetRetaliateTarget(AActor* Target);

	/** Текущая цель: обидчик (месть) или ближайший человек, выбранный ИИ. */
	UFUNCTION(BlueprintPure, Category = "Mob")
	AActor* GetCurrentTarget() const
	{
		if (RetaliateTarget.IsValid())
		{
			return RetaliateTarget.Get();
		}
		return CachedNearbyPerson.IsValid() ? CachedNearbyPerson.Get() : nullptr;
	}

	/** Ближайший живой человек (по реестру world-подсистемы) в радиусе, см. */
	UFUNCTION(BlueprintCallable, Category = "Mob")
	AActor* FindNearestPerson() const;

protected:
	virtual void HandleDied(AActor* Killer, AController* KillerController) override;
	virtual void Respawn() override;
	void HideMobCorpse();

	void TickAggression(float DeltaSeconds);
	void PerformAttack(AActor* Target);

	static bool IsAliveTarget(const AActor* Target);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Mob|Death")
	TObjectPtr<USaoMobDeathComponent> MobDeathComponent = nullptr;

	TWeakObjectPtr<AActor> RetaliateTarget;

	double NextAttackTime = 0.0;

	/** Последний выбранный ближайший человек, чтобы не искать его каждый кадр. */
	TWeakObjectPtr<AActor> CachedNearbyPerson;
	double NextNearbySearchTime = 0.0;

	TWeakObjectPtr<AActor> LastDeathKiller;
	TWeakObjectPtr<AController> LastDeathKillerController;
	bool bPendingKillNotification = false;
};