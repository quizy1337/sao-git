// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HealthComponent.generated.h"

class AActor;
class AController;

/** Здоровье изменилось. Delta положительная при лечении, отрицательная при уроне. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSaoHealthChanged, float, NewHealth, float, MaxHealth, float, Delta);

/** Нанесён реальный урон (после клампа по текущему HP). */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSaoDamaged, float, DamageAmount, AActor*, DamageCauser, AController*, InstigatorController);

/** Лечение прошло; HealAmount — сколько реально восстановлено. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSaoHealed, float, HealAmount, float, NewHealth);

/** Сущность умерла. На клиентах событие приходит из OnRep, Killer может быть nullptr. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSaoDeath, AActor*, Killer, AController*, KillerController);

/**
 * Здоровье любой сущности: игрока, моба, разрушаемого объекта.
 *
 * Компонент намеренно не тикает и не опрашивается каждый кадр: наружу отдаются
 * только события (OnHealthChanged / OnDamaged / OnHealed / OnDeath), поэтому HUD,
 * звук и VFX подписываются на них и не тратят CPU в покое.
 *
 * Сетевой контракт:
 *   - урон/лечение применяются только на сервере (BlueprintAuthorityOnly);
 *   - CurrentHealth / MaxHealth / bIsDead реплицируются, на клиентах делегаты
 *     рассылаются из OnRep;
 *   - если компонент ещё не прикреплён к актору (юнит-тест, инструмент), проверка
 *     авторитета пропускается — это позволяет тестировать математику без мира.
 *
 * Как подключить к персонажу:
 *   1. UHealthComponent* Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));
 *   2. в TakeDamage() персонажа: Health->ApplyDamage(ActualDamage, DamageCauser, EventInstigator);
 *   3. HUD/звук: Health->OnHealthChanged.AddDynamic(...); Health->OnDeath.AddDynamic(...).
 *
 * Если позже появятся баффы, сопротивления и способности — этот компонент остаётся
 * источником HP, а GAS AttributeSet можно навесить сверху и синхронизировать в одном
 * месте (ApplyDamage/Heal), не меняя потребителей событий.
 */
UCLASS(ClassGroup = (Sao), meta = (BlueprintSpawnableComponent))
class SAO_VR_API UHealthComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHealthComponent();

	/** Полное здоровье. Не может быть меньше 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health", meta = (ClampMin = "1.0"))
	float MaxHealth = 100.0f;

	/** Текущее здоровье. Реплицируется; на клиентах обновляется через OnRep. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Health", ReplicatedUsing = OnRep_CurrentHealth)
	float CurrentHealth = 100.0f;

	/** Смерть наступает при CurrentHealth <= 0 и срабатывает ровно один раз. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Health", ReplicatedUsing = OnRep_IsDead)
	bool bIsDead = false;

	/** Начать игру с полным здоровьем (стандарт). Выключите, если HP задаётся вручную. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health")
	bool bStartAtFullHealth = true;

	/** Временная неуязвимость (спавн, катсцена, i-frames). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Health")
	bool bInvulnerable = false;

	UPROPERTY(BlueprintAssignable, Category = "Health")
	FSaoHealthChanged OnHealthChanged;

	UPROPERTY(BlueprintAssignable, Category = "Health")
	FSaoDamaged OnDamaged;

	UPROPERTY(BlueprintAssignable, Category = "Health")
	FSaoHealed OnHealed;

	UPROPERTY(BlueprintAssignable, Category = "Health")
	FSaoDeath OnDeath;

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/**
	 * Наносит урон. Возвращает реально снятое HP (0, если урон отклонён).
	 * Вызывать на сервере; стандартный путь UE — AActor::TakeDamage ->
	 * UGameplayStatics::ApplyDamage -> этот метод.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Health")
	float ApplyDamage(float Amount, AActor* DamageCauser = nullptr, AController* InstigatorController = nullptr);

	/** Лечит живую сущность, не превышая MaxHealth. Возвращает реально восстановленное HP. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Health")
	float Heal(float Amount);

	/** Прямая установка HP с клампом. 0 означает смерть. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Health")
	void SetHealth(float NewHealth);

	/** Меняет максимум; bHealToFull одновременно воскрешает и лечит до нового максимума. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Health")
	void SetMaxHealth(float NewMaxHealth, bool bHealToFull = false);

	/** Воскрешает с указанным HP (по умолчанию — полное). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Health")
	void Revive(float NewHealth = -1.0f);

	/** Сбрасывает HP на максимум (например, при респавне). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Health")
	void ResetHealth();

	UFUNCTION(BlueprintPure, Category = "Health")
	float GetHealth() const { return CurrentHealth; }

	UFUNCTION(BlueprintPure, Category = "Health")
	float GetMaxHealth() const { return MaxHealth; }

	/** 0..1 для полосок и порогов цвета. */
	UFUNCTION(BlueprintPure, Category = "Health")
	float GetHealthPercent() const;

	UFUNCTION(BlueprintPure, Category = "Health")
	bool IsDead() const { return bIsDead; }

	UFUNCTION(BlueprintPure, Category = "Health")
	bool IsAlive() const { return !bIsDead; }

protected:
	UFUNCTION()
	void OnRep_CurrentHealth();

	UFUNCTION()
	void OnRep_MaxHealth();

	UFUNCTION()
	void OnRep_IsDead();

private:
	/** У компонента без владельца (тесты/инструменты) авторитет не требуется. */
	bool HasAuthority() const;

	void BroadcastHealthChanged(float Delta);

	/** Переводит сущность в смерть ровно один раз. */
	void EnterDeath(AActor* Killer, AController* KillerController);
};