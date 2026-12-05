// Copyright quizy. Все права зарезервированы.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "PlaytestRigLibrary.generated.h"

class AActor;
class APawn;
class UWorld;

/**
 * Мост «скрипт → игра» для playtest-скриптов на Python.
 *
 * Зачем отдельная библиотека: из Python в режиме -game нет прямого способа
 * получить UWorld (EditorLevelLibrary работает только в редакторе, а
 * SystemLibrary.get_world() — метод объекта, а не статик). Здесь собраны
 * ровно те функции, которых не хватает, чтобы скрипт мог управлять игроком
 * и читать состояние — как `unity command script.eval`, только по игре.
 *
 * Доступ из Python:
 *     import unreal
 *     lib = unreal.PlaytestRigLibrary
 *     lib.get_player_location()
 */
UCLASS()
class PLAYTESTRIG_API UPlaytestRigLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Игровой мир (PIE или -game). nullptr, если игра не запущена. */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static UWorld* GetGameWorld();

	/** Пешка локального игрока. */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static APawn* GetPlayerPawn();

	/** Мировая позиция пешки (см). */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static FVector GetPlayerLocation();

	/** Yaw пешки в градусах. */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static float GetPlayerYaw();

	/** Все акторы указанного класса в мире. */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static TArray<AActor*> FindActorsByClass(UClass* ActorClass);

	/** Выполнить консольную команду игры (Playtest.*, SaoMenuStatus, SaoTarget.*…). */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static bool ExecCommand(const FString& Command);

	/**
	 * Прочитать числовое/bool-свойство актора по C++-имени ("Health", "bMenuVisible").
	 * Возвращает строку вида "150.0" / "true" / "n/a".
	 */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static FString GetActorProperty(AActor* Actor, const FString& PropertyName);

	/**
	 * Записать итог playtest-скрипта в состояние плагина: его читает MCP
	 * (GetScriptResult). Вызывает Python-раннер, когда скрипт закончился.
	 */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static void SetScriptResult(bool bPassed, const FString& Report);

	/** Сообщить плагину, что скрипт реально стартовал (после kickoff). */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static void MarkScriptRunning();

	/** Расстояние между двумя точками в см. */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static float DistanceCm(const FVector& A, const FVector& B);

	/** Позиция камеры игрока (см, мир). */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static FVector GetCameraLocation();

	/** Поворот камеры игрока (градусы). */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static FRotator GetCameraRotation();

	/**
	 * Угол между направлением взгляда игрока и направлением на актор (градусы).
	 * 0 — актор ровно по центру взгляда. Именно эта проверка отличает
	 * «меню открылось» от «меню видно игроку».
	 */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static float GetAngleToActor(AActor* Actor);

	/** Актор в поле зрения камеры (угол + дистанция). */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static bool IsActorInView(AActor* Actor, float MaxAngleDeg = 30.0f, float MaxDistanceCm = 0.0f);

	/**
	 * Мировая позиция кисти игрока (компонент контроллера, на котором висит кисть).
	 * bRight=true — правая рука.
	 */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static FVector GetHandLocation(bool bRight);

	/**
	 * Кисть в поле зрения игрока: угол до неё, дистанция и то, что она ПЕРЕД
	 * камерой (а не сзади). Трекер спереди — «за спиной руки» не бывает, такой
	 * жест игра не увидит и меню откроется не там, где игрок смотрит.
	 */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static bool IsHandInView(bool bRight, float MaxAngleDeg = 45.0f);

	/** Горизонтальный FOV камеры игрока в градусах. */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static float GetCameraFOV();

	/**
	 * Точная проекция точки на экран: X/Y в 0..1 (0,0 — левый верх, 1,1 — правый низ).
	 * Если точка за камерой, вернёт (-1, -1) — это и есть «вне поля зрения».
	 * Именно так получаются настоящие края видимости, без эвристики с углом.
	 */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static FVector2D ProjectToScreen(const FVector& WorldLocation);

	/** Точка видна камерой: перед ней и внутри экрана с запасом Margin (0..0.5). */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static bool IsPointInView(const FVector& WorldLocation, float Margin = 0.0f);

	/** Экранные координаты кисти (0..1) или (-1,-1), если она вне кадра. */
	UFUNCTION(BlueprintCallable, Category = "PlaytestRig")
	static FVector2D GetHandScreenPosition(bool bRight);
};