// Copyright Epic Games, Inc. All Rights Reserved.
//
// Репутация людей (игроков и NPC-людей) — единственный источник истины по цвету
// человека. Живёт в GameInstance, поэтому переживает переходы между уровнями:
// красный статус "безвозвратный" не сбрасывается загрузкой карты.
//
// Часы игры: GameDayLengthSeconds реального времени = 1 игровой день (по умолчанию
// 20 минут). Тикает USaoHostilityWorldSubsystem в игровом мире, поэтому пауза
// редактора не ускоряет истечение жёлтого статуса.
//
// Настройка без перекомпиляции (Config=Game):
//   [/Script/sao_VR.SaoHostilitySubsystem]
//   KillsForRed=3
//   YellowDurationDays=2.0
//   GameDayLengthSeconds=1200.0

#pragma once

#include "CoreMinimal.h"
#include "Hostility/HostilityTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "SaoHostilitySubsystem.generated.h"

UCLASS(Config = Game, DefaultConfig)
class SAO_VR_API USaoHostilitySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Доступ из любого актора/компонента (null в редакторе без GameInstance). */
	static USaoHostilitySubsystem* Get(const UObject* WorldContextObject);

	// ------------------------------------------------------------------ config

	/** Сколько убийств человека за окно наказания делают игрока красным навсегда. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Rules", meta = (ClampMin = "1"))
	int32 KillsForRed = 3;

	/** Сколько игровых дней держится жёлтый статус (окно, в котором считаются убийства). */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Rules", meta = (ClampMin = "0.0"))
	float YellowDurationDays = 2.0f;

	/** Длина одного игрового дня в секундах реального времени (на стенде — 20 минут). */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Rules", meta = (ClampMin = "1.0"))
	float GameDayLengthSeconds = 1200.0f;

	/** Писать каждое убийство и смену цвета в лог. */
	UPROPERTY(Config, EditDefaultsOnly, Category = "Rules")
	bool bLogColorChanges = true;

	// ------------------------------------------------------------------ clock

	/** Продвинуть игровые часы (вызывает world-подсистема каждый кадр). */
	void AdvanceGameTime(double DeltaSeconds);

	/** Сколько игровых секунд прошло с начала сессии. */
	UFUNCTION(BlueprintPure, Category = "Hostility")
	double GetGameTimeSeconds() const { return GameTimeSeconds; }

	/** Окно наказания в секундах: YellowDurationDays * GameDayLengthSeconds. */
	UFUNCTION(BlueprintPure, Category = "Hostility")
	double GetWindowSeconds() const { return static_cast<double>(FMath::Max(0.0f, YellowDurationDays)) * GetGameDayLengthSeconds(); }

	UFUNCTION(BlueprintPure, Category = "Hostility")
	double GetGameDayLengthSeconds() const { return static_cast<double>(FMath::Max(1.0f, GameDayLengthSeconds)); }

	// ---------------------------------------------------------------- records

	/** Цвет человека по его идентификатору (неизвестный — зелёный). */
	UFUNCTION(BlueprintPure, Category = "Hostility")
	ESaoHostilityColor GetPersonColor(const FString& PersonId) const;

	/** Сколько убийств человека ещё в окне наказания. */
	UFUNCTION(BlueprintPure, Category = "Hostility")
	int32 GetPersonKillCount(const FString& PersonId) const;

	/** Сколько секунд ещё держится жёлтый статус (0, если его нет). */
	UFUNCTION(BlueprintPure, Category = "Hostility")
	double GetYellowSecondsLeft(const FString& PersonId) const;

	/**
	 * Убийство человека человеком. Возвращает новый цвет убийцы.
	 * Убийство моба сюда не попадает — за него статус не меняется.
	 */
	UFUNCTION(BlueprintCallable, Category = "Hostility")
	ESaoHostilityColor ReportPersonKilled(const FString& KillerId, const FString& VictimId);

	/** Сброс репутации одного человека (отладка). */
	UFUNCTION(BlueprintCallable, Category = "Hostility")
	void ResetPerson(const FString& PersonId);

	/** Сброс всей репутации (отладка/новый сеанс). */
	UFUNCTION(BlueprintCallable, Category = "Hostility")
	void ResetAll();

	const FSaoPersonHostilityRecord* FindRecord(const FString& PersonId) const;

	/** Все известные идентификаторы людей (для SaoHostility.Status). */
	void GetKnownPeople(TArray<FString>& OutIds) const;

	/** Отладочный сдвиг часов (SaoHostility.Advance). */
	void DebugAdvanceGameTime(double Seconds);

private:
	/** Репутация по идентификатору человека. UPROPERTY — чтобы не потерялась между уровнями. */
	UPROPERTY()
	TMap<FString, FSaoPersonHostilityRecord> Records;

	/** Игровые часы сессии, в секундах. */
	double GameTimeSeconds = 0.0;
};