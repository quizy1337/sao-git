// Copyright Epic Games, Inc. All Rights Reserved.
//
// Смерть и оживление VR-игрока вынесены из AVRPlayerPawn в отдельный компонент.
//
// Почему компонент: пешка была God Object (599 строк .h / 2665 строк .cpp), и
// смерть в ней была не «своей» ответственностью — она трогала руки, оружие, меню,
// ввод, CharacterMovement и осколки, ничем из этого не владея. Здесь она получает
// всё через узкий публичный API пешки (GetHands/GetMenu/GetSkillComponent/...),
// а пешка перестаёт знать, как именно выглядит распад игрока.
//
// Компонент не тикает: смерть приходит событием UHealthComponent::OnDeath, а
// осколки (ASaoDeathShards) живут собственной жизнью. Покадровой работы у смерти
// нет, поэтому в кадре компонент не стоит ничего.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SaoPlayerDeathComponent.generated.h"

class AActor;
class AController;
class AVRPlayerPawn;

/**
 * Смерть игрока: презентация распада и возврат в строй после оживления.
 *
 * Поток:
 *   смерть  — UHealthComponent::OnDeath → HandleHealthDeath → ApplyPlayerDeath
 *             (осколки в объёме капсулы, скрыть руки/оружие, глушение ввода и движения);
 *   оживление — UHealthComponent::OnHealthChanged с HP > 0 → RestoreAfterDeath
 *             (руки/оружие обратно, ввод и ходьба включены).
 *
 * Идемпотентность обязательна: OnDeath может прийти и с сетевым OnRep, и от
 * повторного ApplyDamage, поэтому повторная презентация не дублирует осколки.
 */
UCLASS(ClassGroup=(SaoVR), meta=(BlueprintSpawnableComponent))
class SAO_VR_API USaoPlayerDeathComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoPlayerDeathComponent();

	/**
	 * Привязка к пешке и подписка на здоровье.
	 * Зовётся из BeginPlay пешки; идемпотентна — повторный вызов (PossessedBy,
	 * Live Coding, повторный BeginPlay) дублей подписки не создаёт.
	 */
	void Init(AVRPlayerPawn* InPawn);

	/**
	 * Смерть игрока: осколки в центре капсулы, скрыть руки/оружие, глушить ввод.
	 * Публичный, потому что в пешке он тоже был публичным (им пользуются отладка
	 * и QA-сценарии), а не только обработчик OnDeath.
	 */
	void ApplyPlayerDeath(AActor* Killer);

	/** Вернуть игрока в строй после оживления (отладочные SaoHpSet/Revive). */
	void RestoreAfterDeath();

	/** Игрок в презентации смерти (осколки + блокировка ввода) — для SaoEffects.Status. */
	bool IsPlayerDead() const { return bPlayerDead; }

	// ---------------------------------------------------------------- настройки
	/** Сколько осколков разлетается при смерти игрока. */
	UPROPERTY(EditDefaultsOnly, Category = "VR|Effects", meta = (ClampMin = "1", ClampMax = "128"))
	int32 PlayerDeathShardCount = 24;

	/** Сколько живёт распад игрока, с. */
	UPROPERTY(EditDefaultsOnly, Category = "VR|Effects", meta = (ClampMin = "0.1"))
	float PlayerDeathShardLifeSeconds = 1.2f;

	/** Холодный бело-голубой тон осколков игрока (мобы распадаются в красный). */
	UPROPERTY(EditDefaultsOnly, Category = "VR|Effects")
	FLinearColor PlayerDeathShardColor = FLinearColor(0.55f, 0.72f, 1.0f, 0.9f);

	/** Светлая кромка осколков игрока. */
	UPROPERTY(EditDefaultsOnly, Category = "VR|Effects")
	FLinearColor PlayerDeathShardEdgeColor = FLinearColor(0.95f, 0.98f, 1.0f, 0.95f);

private:
	/**
	 * Смерть: событие здоровья → презентация распада.
	 * UFUNCTION обязателен: OnDeath — DYNAMIC-делегат, AddUniqueDynamic требует
	 * рефлексии у обработчика.
	 */
	UFUNCTION()
	void HandleHealthDeath(AActor* Killer, AController* KillerController);

	/** Оживление (Revive/ResetHealth/SaoHpSet) возвращает управление и руки на место. */
	UFUNCTION()
	void HandleHealthChanged(float NewHealth, float MaxHealth, float Delta);

	/**
	 * Пешка, которой принадлежит компонент.
	 * Transient: это не конфиг и не ассет, при готовке/сохранении ссылка не нужна.
	 */
	UPROPERTY(Transient)
	TObjectPtr<AVRPlayerPawn> Pawn;

	/**
	 * Презентация смерти уже применена: повторные OnDeath не дублируют осколки.
	 * Намеренно не UPROPERTY — это чистое состояние сессии, сериализовать нечего
	 * (как и в пешке до переноса).
	 */
	bool bPlayerDead = false;
};