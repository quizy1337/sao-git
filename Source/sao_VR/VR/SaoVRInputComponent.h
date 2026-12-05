// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "InputCoreTypes.h"
#include "SaoVRInputComponent.generated.h"

class AVRPlayerPawn;
class UInputAction;
class UInputMappingContext;
class UInputComponent;
struct FInputActionValue;

/**
 * Ввод VR-игрока: вся раскладка AVRPlayerPawn в одном компоненте.
 *
 * IMC и InputAction живут в рантайме (NewObject), ассетов ввода в проекте нет.
 * Компонент знает, какие клавиши OpenXR слушают стики/грип/триггер, и раздаёт
 * события по адресатам: ходьба и поворот — своим полям (их читает Tick пешки),
 * поза кистей — USaoVRHandsComponent, жест меню — USaoVRMenuComponent.
 *
 * Так пешка перестала быть ещё и картой ввода: добавить действие — значит
 * тронуть только этот файл.
 */
UCLASS(ClassGroup = (SaoVR), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoVRInputComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoVRInputComponent();

	/** Пешка, за которой закреплена раскладка (зовётся из BeginPlay пешки). */
	void Init(AVRPlayerPawn* InPawn);

	/** Создаёт runtime-IMC/IA (один раз), вешает контекст на локального игрока
	 *  и привязывает действия к PlayerInputComponent.
	 */
	void SetupInput(UInputComponent* PlayerInputComponent);

	/**
	 * Сбросить накопленное состояние (смерть/телепорт): оси стиков в ноль и
	 * отпущенный грип/триггер. Enhanced Input после снятия контекста не пришлёт
	 * Completed, поэтому сброс делаем руками.
	 */
	void ResetInputState();

	// ---- состояние стиков для Tick пешки (значения уже с мёртвой зоной) ----
	float GetForwardInput() const { return ForwardInput; }
	float GetRightInput() const { return RightInput; }
	float GetTurnInput() const { return TurnInput; }

	/** Мёртвая зона стика: ниже неё вход считается нулевым. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VR|Locomotion",
		meta = (ClampMin = "0.0", ClampMax = "0.9"))
	float StickDeadZone = 0.15f;

private:
	/** Взять пешку из владельца, если Init ещё не пришёл (порядок BeginPlay/PawnClientRestart). */
	void EnsurePawn();

	/** Создать IMC/IA и разложить по клавишам OpenXR. */
	void EnsureMapping();

	/** Добавить контекст ввода локальному игроку и снять шаблонный IMC_Default. */
	void AddMappingContextToLocalPlayer();

	/** Привязки действий/клавиш к PlayerInputComponent (Enhanced Input обязателен). */
	void BindActions(UInputComponent* PlayerInputComponent);

	// ------------------------------------------------------------ локомоция
	void OnMoveForward(const FInputActionValue& Value);
	void OnMoveRight(const FInputActionValue& Value);
	void OnTurn(const FInputActionValue& Value);

	// ---------------------------------------------------------------- меню
	void OnMenuGripStarted(const FInputActionValue& Value);
	void OnMenuGripCompleted(const FInputActionValue& Value);
	void OnMenuTriggerStarted(const FInputActionValue& Value);
	void OnMenuTriggerCompleted(const FInputActionValue& Value);

	// ---------------------------------------------------------------- кисти
	void OnHandGripAxis(const FInputActionValue& Value, EControllerHand Hand);
	void OnHandGripReset(const FInputActionValue& Value, EControllerHand Hand);
	void OnHandIndexCurlAxis(const FInputActionValue& Value, EControllerHand Hand);
	void OnHandThumbUp(const FInputActionValue& Value, EControllerHand Hand, float Constant);

	/** Пешка-владелец (валиден после Init). */
	UPROPERTY(Transient)
	TObjectPtr<AVRPlayerPawn> Pawn;

	/** Runtime-контекст ввода: создаётся один раз. */
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> VRMapping;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MoveForwardAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MoveRightAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> TurnAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MenuGripAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MenuTriggerAction;

	/** IA_Hand_Grasp_*: ось грипа 0..1 → сгиб СРЕДНЕГО, безымянного и мизинца. */
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> HandGraspLeftAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> HandGraspRightAction;

	/** IA_Hand_IndexCurl_*: ось триггера 0..1 → сгиб ТОЛЬКО указательного. */
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> HandIndexCurlLeftAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> HandIndexCurlRightAction;

	/** IA_Hand_ThumbUp_*: большой палец; в шаблоне 1, когда кнопки/стик ОТПУЩЕНЫ. */
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> HandThumbUpLeftAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> HandThumbUpRightAction;

	float ForwardInput = 0.0f;
	float RightInput = 0.0f;

	/** Отклонение стика поворота (-1..1); поворот применяется в Tick пешки с реальным dt. */
	float TurnInput = 0.0f;
};