// Copyright Epic Games, Inc. All Rights Reserved.
//
// Мир-подсистема системы враждебности:
//   * тикает игровые часы (жёлтый статус истекает по игровым дням, а не по кадрам);
//   * сама вешает компоненты враждебности/здоровья/ромба на пешку локального игрока —
//     так система работает без единой правки в AVRPlayerPawn;
//   * держит реестр людей (по нему красные мобы ищут ближайшую жертву);
//   * спавнит демо-стенд и обслуживает консольные команды SaoHostility.*;
//
// Демо-стенд: 3 человека (зелёный/жёлтый/красный) и 3 моба (зелёный/жёлтый/красный)
// впереди игрока. Индексы 1..3 — люди, 4..6 — мобы (4 зелёный, 5 жёлтый, 6 красный).

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "Hostility/HostilityTypes.h"
#include "SaoHostilityWorldSubsystem.generated.h"

class APawn;
class USaoHostilityComponent;

UCLASS()
class SAO_VR_API USaoHostilityWorldSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override
	{
		return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
	}

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	static USaoHostilityWorldSubsystem* Get(const UObject* WorldContextObject);

	// ------------------------------------------------------------- registry

	/** Реестр людей: сюда попадают все с ролью Person (для поиска цели мобами). */
	void RegisterPerson(USaoHostilityComponent* Person);
	void UnregisterPerson(USaoHostilityComponent* Person);

	/** Ближайший живой человек в радиусе (см). Exclude — не рассматривать этого актора. */
	AActor* FindNearestPerson(const FVector& Location, float MaxRadiusCm, const AActor* Exclude = nullptr) const;

	int32 GetRegisteredPersonCount() const;

	// ------------------------------------------------------------ bootstrap

	APawn* GetLocalPlayerPawn() const;

	/** Компонент враждебности локального игрока (null, пока не подключён). */
	USaoHostilityComponent* GetPlayerHostility() const;

	/** Подключить компоненты к пешке игрока прямо сейчас (идемпотентно). */
	USaoHostilityComponent* EnsurePlayerHostility();

	/** Перечитать репутацию у всех зарегистрированных людей (после Advance/Reset). */
	void RefreshAllPersons();

	// ----------------------------------------------------------------- demo

	void SpawnDemo();
	void ClearDemo();
	int32 GetDemoActorCount() const;

	/** 1..3 — люди, 4..6 — мобы; nullptr, если стенд не заспавнен. */
	AActor* GetDemoActor(int32 OneBasedIndex) const;

	/** Нанести урон демо-актору от имени игрока (индекс 1..6). */
	bool DamageDemoActor(int32 OneBasedIndex, float Damage, AActor* Causer, AController* Instigator);

	/** Убить до Count живых демо-людей от имени игрока. Возвращает, сколько убито. */
	int32 KillDemoPeople(int32 Count, AController* KillerController, AActor* Killer);

	/** Текстовая сводка состояния (консольная команда SaoHostility.Status). */
	void PrintStatus(FOutputDevice& Ar);

protected:
	/** Раз в 0.5 с: у пешек без компонента враждебности он создаётся. */
	void BootstrapPlayers();

	UFUNCTION()
	void HandlePlayerDied(AActor* Killer);

	/** Люди (компоненты враждебности с ролью Person). */
	UPROPERTY()
	TArray<TWeakObjectPtr<USaoHostilityComponent>> Persons;

	/** Демо-акторы стенда: 3 человека, затем 3 моба. */
	UPROPERTY()
	TArray<TWeakObjectPtr<AActor>> DemoActors;

	TWeakObjectPtr<APawn> BootstrappedPawn;
	TWeakObjectPtr<USaoHostilityComponent> PlayerHostility;

	float BootstrapAccumulator = 0.0f;

	/** Таймер демо-возрождения игрока после смерти. */
	FTimerHandle PlayerReviveTimer;

};
