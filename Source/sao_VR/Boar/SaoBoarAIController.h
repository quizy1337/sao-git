// Copyright Epic Games, Inc. All Rights Reserved.
//
// Мозг кабана: FSM без BehaviorTree и без AIModule.
//
// Почему не AAIController: модуль sao_VR не зависит от AIModule, а APawn хранит
// AIControllerClass как TSubclassOf<AController>, и APawn::SpawnDefaultController
// в 5.8 просто спавнит этот класс и делает Possess (Pawn.cpp:384). Значит своего
// контроллера достаточно, чтобы CharacterMovement получал движение, а UBT не
// трогался ради одной зависимости.
//
// Почему FSM на шесть состояний, а не BehaviorTree: дерево — ассет, а геймплей
// проекта живёт в C++ (решение AGENTS.md §5.1). Логики здесь на один switch.
//
// Тик контроллера включается и выключается вместе с телом кабана: дальше 25 м
// от игрока не тикает ни то, ни другое (entity culling, требование задачи).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Controller.h"

#include "Boar/SaoBoarTypes.h"

#include "SaoBoarAIController.generated.h"

class ASaoBoarCharacter;

UCLASS()
class SAO_VR_API ASaoBoarAIController : public AController
{
	GENERATED_BODY()

public:
	ASaoBoarAIController();

	virtual void Tick(float DeltaSeconds) override;

	/** Тик мозга, который зовёт тело (см. ASaoBoarCharacter::Tick). */
	void TickBrain(float DeltaSeconds);
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

	UFUNCTION(BlueprintPure, Category = "Sao|Boar|AI")
	ESaoBoarState GetBoarState() const { return State; }

	/** Кабан проснулся после culling-сна: решаем, идти домой или стоять. */
	void NotifyWoke();

	/** Кабана ударили — злимся, даже если игрок вне радиуса погони. */
	void NotifyAggro(AActor* Provoker);

	/** Кабан умер: FSM в Dead, все таймеры сняты. */
	void NotifyBoarDied();

	// -------------------------------------------------------------- параметры

	/** Ближе этого к точке — считаем, что пришли. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|AI", meta = (ClampMin = "10.0"))
	float ArriveRadiusCm = 70.0f;

	/** Сколько стоит в Idle, прежде чем пойти на следующую точку патруля. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|AI", meta = (ClampMin = "0.1"))
	float IdleSeconds = 1.2f;

	/** Во сколько раз дальше радиуса погони цель считается потерянной. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|AI", meta = (ClampMin = "1.0"))
	float LoseTargetMultiplier = 1.35f;

	/** Дальше этого от точки спавна кабан не патрулирует (страховка от ухода). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|AI", meta = (ClampMin = "100.0"))
	float MaxDistanceFromHomeCm = 1500.0f;

	/** Ниже этой скорости кабан считается застрявшим (без NavMesh это реально). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|AI", meta = (ClampMin = "1.0"))
	float StuckSpeedCmPerSecond = 15.0f;

	/** Сколько секунд «упорства в стену» терпим, прежде чем выбрать другую точку. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|AI", meta = (ClampMin = "0.2"))
	float StuckSecondsToGiveUp = 1.5f;

private:
	/** true = мозг тикает из тела; Tick контроллера тогда только аварийный. */
	bool bDrivenByCharacter = true;

	/** dt последнего тика: нужен MoveTowards для свип-смещения без NavMesh. */
	float LastDeltaSeconds = 0.0f;

	void EnterState(ESaoBoarState NewState);

	void TickIdle(float DeltaSeconds);
	void TickPatrol(float DeltaSeconds);
	void TickChase(float DeltaSeconds);
	void TickAttack(float DeltaSeconds);
	void TickReturn(float DeltaSeconds);

	/** Точки патруля вокруг дома: круг, детерминированно, без рандома в тике. */
	void BuildPatrolPoints();

	/** Идёт к точке; true — уже пришёл. */
	bool MoveTowards(const FVector& Destination);

	/** Копит «упорство» и сбрасывает цель, если кабан встал в стену. */
	void UpdateStuck(float DeltaSeconds);

	void OnWindupFinished();
	void OnCooldownFinished();

	TWeakObjectPtr<ASaoBoarCharacter> Boar;

	ESaoBoarState State = ESaoBoarState::Idle;

	FVector HomeLocation = FVector::ZeroVector;
	TArray<FVector> PatrolPoints;
	int32 PatrolIndex = 0;

	FTimerHandle WindupTimer;
	FTimerHandle CooldownTimer;

	/** Время следующего решения в Idle (World->GetTimeSeconds). */
	double NextDecisionTime = 0.0;

	float StuckAccumSeconds = 0.0f;
	bool bAttackCooldownReady = true;
};