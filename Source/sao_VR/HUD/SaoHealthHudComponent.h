// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "UObject/SoftObjectPtr.h"
#include "SaoHealthHudComponent.generated.h"

class AVRPlayerPawn;
class UHealthComponent;
class UMaterialInterface;
class USaoHealthHudWidget;
class UWidgetComponent;

/**
 * HUD здоровья игрока: мировой UMG-виджет у глаз.
 *
 * Компонент прикреплён К КАМЕРЕ: позу шлема движок применяет к камере в конце
 * кадра, поэтому дочерний виджет наследует её в том же кадре и стоит в кадре
 * намертво — взгляд вверх/вниз/вбок его не сдвигает (требование quizy
 * 2026-11-22). Режим «плавания» (плашка догоняет шлем с отставанием) остался
 * отладочным: SaoHudFloat 1.
 *
 * Вынесен из AVRPlayerPawn (тот стал God Object). Здесь живёт всё, что связано
 * с плашкой: создание виджета, материал «поверх стен», привязка к здоровью,
 * параметры плавания из [SaoVR.Hud] и сама покадровая доводка.
 *
 * Компонент НЕ тикает сам (PrimaryComponentTick.bCanEverTick = false): доводку
 * зовёт пешка через TickHud. Порядок важен — пешка зовёт её после поворота
 * стиком, иначе плашка отстаёт от поворота на кадр.
 */
UCLASS(ClassGroup=(SaoVR), meta=(BlueprintSpawnableComponent))
class SAO_VR_API USaoHealthHudComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoHealthHudComponent();

	/**
	 * Привязка к пешке: вешает виджет на VROrigin и собирает плашку.
	 * Зовётся из BeginPlay пешки, идемпотентно.
	 */
	void Init(AVRPlayerPawn* InPawn);

	/**
	 * Создаёт виджет, привязывает к здоровью, ставит материал и позу по глазам.
	 * Публичный: пешка зовёт его из PossessedBy (после того как стала локальной),
	 * а отладочный SaoHudShow — из консоли. Идемпотентно.
	 */
	void EnsureHealthHud();

	/** Покадровая доводка HUD за шлемом: пешка зовёт из своего Tick. */
	void TickHud(float DeltaSeconds);

	/** Ставит HUD ровно по глазам: спавн, телепорт, включение/выключение плавания. */
	void SnapHealthHudToView();

	/** Включает/выключает «плавание» HUD (1/0). Без рывка: кадр переустанавливается. */
	void SaoHudFloat(int32 bEnable);

	/** Пишет в лог состояние HUD: видимость, материал, дистанция, отставание. */
	void SaoHudStatus();

	/** Отладочное «показать HUD»: собирает плашку, если её ещё нет (идемпотентно). */
	void SaoHudShow();

	USaoHealthHudWidget* GetHealthHudWidget() const { return HealthHudWidget; }
	const FString& GetPlayerDisplayName() const { return PlayerDisplayName; }

	/** Включить/выключить мировой HUD здоровья из меню Options -> Graphics. */
	void SetHudEnabled(bool bEnabled);
	bool IsHudEnabled() const { return bHudEnabled; }

protected:
	/**
	 * Лениво создаёт виджет HUD: NewObject + настройки + привязка к VROrigin +
	 * RegisterComponent. Именно так, а не CreateDefaultSubobject в конструкторе:
	 * сценовый компонент внутри другого компонента в движке не задокументирован
	 * и в PIE не проверялся, а NewObject+RegisterComponent — проверенный в проекте
	 * путь (тем же способом создаётся купол неба). Возвращает nullptr без пешки.
	 */
	UWidgetComponent* CreateHealthHudComponent();

	/** Идемпотентно перевешивает готовый виджет на КАМЕРУ (или VR-корень, если её нет). */
	void AttachHealthHudToCamera();

	/** Один раз назначает компоненту HUD материал «поверх всего». */
	void EnsureHealthHudMaterial();

	/** Читает параметры плавания из [SaoVR.Hud] (Config/DefaultGame.ini). */
	void LoadHudFloatSettings();

	/** Тело TickHud: сглаженный кадр глаз, клип лага, idle-покачивание. */
	void UpdateHealthHudFloating(float DeltaSeconds);

	/** Пешка-владелец. Нужна за камерой, здоровьем и VR-корнем. */
	UPROPERTY(Transient)
	TObjectPtr<AVRPlayerPawn> Pawn;

	/**
	 * Виджет HUD. Создаётся в рантайме (EnsureHealthHud -> CreateHealthHudComponent),
	 * а не подобъектом в конструкторе: держим проверенный в проекте путь NewObject.
	 * Outer — пешка, поэтому компонент попадает в её список и регистрируется штатно.
	 */
	UPROPERTY(Transient)
	TObjectPtr<UWidgetComponent> HealthHudComponent;

	UPROPERTY(Transient)
	TObjectPtr<USaoHealthHudWidget> HealthHudWidget;

	/** Положение HUD относительно глаз: X — вперёд, Y — вправо, Z — вверх, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD")
	FVector HealthHudOffsetCm = FVector(140.0f, -95.0f, 60.0f);

	/** Масштаб канвы HUD: 0.115 = 96.6 x 17.0 см в мире. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD", meta = (ClampMin = "0.01"))
	float HealthHudScale = 0.115f;

	/** Ник в плашке HUD. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD")
	FString PlayerDisplayName = TEXT("quizy");

	/**
	 * Материал HUD «поверх всего»: translucent + Disable Depth Test
	 * (Content/HUD/M_HudAlwaysOnTop). Мировой UMG рисуется квадом, поэтому
	 * материал подменяется как у обычного меша, и стены плашку не перекрывают.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "HUD")
	TSoftObjectPtr<UMaterialInterface> HealthHudMaterial;

	/** Сглаженный кадр глаз, который догоняет плашка. */
	FVector HudFrameLocation = FVector::ZeroVector;
	FRotator HudFrameRotation = FRotator::ZeroRotator;
	float HudFloatTime = 0.0f;
	bool bHudFrameValid = false;
	bool bHudMaterialApplied = false;
	bool bHudFloatSettingsLoaded = false;

	// Параметры плавания. По умолчанию плавание ВЫКЛЮЧЕНО: плашка прикреплена
	// к камере и стоит в кадре жёстко (требование quizy 2026-11-22: «смотришь
	// вверх/вниз — она не должна менять положение»). Плавание осталось
	// отладочным режимом: SaoHudFloat 1 / [SaoVR.Hud] FloatEnabled=True.
	bool bHudFloatEnabled = false;
	/** 1/с: скорость доворота (меньше — ленивее и плавнее). */
	float HudFloatRotationSpeed = 12.0f;
	/** 1/с: скорость доводки позиции (почти жёстко, иначе HUD отстаёт на ходу). */
	float HudFloatLocationSpeed = 30.0f;
	/** Предел отставания по углу, град: дальше плашка не уходит из поля зрения. */
	float HudFloatMaxLagDeg = 15.0f;
	/** Скачок шлема за кадр больше этого угла = снап-поворот, доворачиваем мгновенно. */
	float HudFloatSnapAngleDeg = 30.0f;
	/** Скачок глаз больше этого расстояния = телепорт, доворачиваем мгновенно. */
	float HudFloatSnapDistanceCm = 300.0f;
	/** «Дыхание»: амплитуда по вертикали, см. */
	float HudIdleBobCm = 0.7f;
	float HudIdleBobPeriodSec = 5.5f;
	/** «Дыхание»: покачивание рысканья, град. */
	float HudIdleSwayDeg = 0.45f;
	float HudIdleSwayPeriodSec = 8.0f;
	bool bHudEnabled = true;
};