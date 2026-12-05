// Copyright Epic Games, Inc. All Rights Reserved.
//
// Ветер в лицо: тонкие полосы, которые летят от центра кадра к его краям, когда
// игрок реально движется (ходьба) или делает выпад. Требование quizy 2026-11-18.
//
// Почему процедурный меш, а не Niagara:
//   * полосы живут в системе координат КАМЕРЫ (компонент висит на VRCamera),
//     поэтому сами поворачиваются за головой и не требуют ни одного ассета;
//   * нужен полный контроль над альфой каждой вершины (мягкие края по длине
//     и по ширине полосы) — это дешевле сделать в C++, чем строить Niagara;
//   * материал — тот же unlit M_SaoTrail, что у шлейфа клинка и осколков смерти:
//     цвет вершины * TrailColor, поэтому тон задаётся одним MID.
//
// Укачивания нет: камера не двигается, движется только картинка. Центр обзора
// остаётся чистым — полосы рождаются не ближе StartAngleMinDeg от оси взгляда
// и появляются только в периферии, а не перед прицелом.
#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"

#include "SaoWindEffectComponent.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UAudioComponent;

UCLASS(ClassGroup = (SaoVR), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoWindEffectComponent : public UProceduralMeshComponent
{
	GENERATED_BODY()

public:
	USaoWindEffectComponent(const FObjectInitializer& ObjectInitializer);

	// UPrimitiveComponent
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void BeginPlay() override;
	virtual void OnRegister() override;

	/**
	 * Цель интенсивности из ФАКТИЧЕСКОЙ скорости пешки (см/с).
	 * Пешка зовёт это каждый кадр; сама интенсивность доезжает плавно
	 * за FadeSeconds (в TickComponent), чтобы ветер не щёлкал вкл/выкл.
	 */
	void UpdateWindFromSpeed(float SpeedCmPerSecond);

	/** Принудительно задать цель интенсивности 0..1 (0 — ветер гаснет). */
	void SetWindIntensity(float InIntensity);

	/** Текущая (сглаженная) интенсивность 0..1 — её и печатает SaoEffects.Status. */
	float GetWindIntensity() const { return CurrentIntensity; }

	/** Сколько полос реально нарисовано в последнем кадре. */
	int32 GetActiveStreakCount() const { return ActiveStreakCount; }

	/** Есть ли сейчас видимая геометрия ветра. */
	bool IsWindActive() const { return bSectionBuilt && ActiveStreakCount > 0; }

	// ------------------------------------------------------------- настройки
	// Все числа — EditDefaultsOnly, чтобы править без пересборки (дефолты класса
	// видны в редакторе; Blueprint-логики в проекте нет).

	/** Максимум полос. Требование: 14–20 тонких квадов. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "14", ClampMax = "20"))
	int32 MaxStreaks = 18;

	/** Порог «игрок пошёл», см/с. Ниже — ветра нет (в покое 0). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "1.0"))
	float WalkSpeedThresholdCmPerSecond = 150.0f;

	/** Скорость, на которой ходьба даёт WalkIntensityMax (= MoveSpeed пешки). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "1.0"))
	float WalkSpeedFullCmPerSecond = 600.0f;

	/** Интенсивность на пороге ходьбы (требование: 0.35 при > 150 см/с). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float WalkIntensityMin = 0.35f;

	/** Интенсивность на полной скорости ходьбы (требование: до 0.6). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float WalkIntensityMax = 0.6f;

	/** Порог выпада = полная интенсивность (требование: > 1200 см/с -> 1.0). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "1.0"))
	float DashSpeedCmPerSecond = 1200.0f;

	/** Интенсивность выпада (требование: 1.0). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DashIntensity = 1.0f;

	/** Время плавного затухания/нарастания (требование: 0.25 с). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "0.01"))
	float FadeSeconds = 0.25f;

	/** Глубина, на которой полоса «рождается» (дальше — ближе к центру кадра), см. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "10.0"))
	float FarDepthCm = 300.0f;

	/** Глубина, на которой полоса пролетает мимо лица, см (не ближе near clip). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "5.0"))
	float NearDepthCm = 26.0f;

	/** Минимальный угол от оси взгляда при рождении, град: центр кадра не задет. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "5.0", ClampMax = "45.0"))
	float StartAngleMinDeg = 16.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "5.0", ClampMax = "60.0"))
	float StartAngleMaxDeg = 24.0f;

	/** Угол от оси взгляда в конце жизни, град: полоса уходит за край кадра. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "20.0", ClampMax = "85.0"))
	float EndAngleMinDeg = 48.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "25.0", ClampMax = "89.0"))
	float EndAngleMaxDeg = 62.0f;

	/** Угловая полуширина полосы, град: тонкая, не больше пары пикселей на глаз. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "0.05", ClampMax = "2.0"))
	float StreakWidthDeg = 0.35f;

	/** Базовый период пролёта, с (на полной интенсивности он короче — ветер быстрее). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "0.05"))
	float BasePeriodSeconds = 0.55f;

	/** Какая доля периода занята самой полосой (хвост — размытие движения). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "0.05", ClampMax = "0.9"))
	float TailFraction = 0.28f;

	/** Потолок альфы вершины: светимся, но не выжигаем кадр. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MaxAlpha = 0.5f;

	/** Бело-голубой тон ветра (уходит в параметр TrailColor материала). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind")
	FLinearColor TrailColor = FLinearColor(0.62f, 0.80f, 1.0f, 1.0f);

	/** Яркость материала (у M_SaoTrail это множитель к аддитивному свечению). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind", meta = (ClampMin = "0.0"))
	float TrailIntensity = 0.6f;

	/** Unlit-материал шлейфа; по умолчанию — /Game/Skills/Materials/M_SaoTrail. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Wind")
	TObjectPtr<UMaterialInterface> TrailMaterial = nullptr;

private:
	/** Одна полоса: только параметры, геометрия считается каждый кадр. */
	struct FSaoWindStreak
	{
		/** Сдвиг фазы 0..1 — полосы летят не синхронно. */
		float PhaseOffset = 0.0f;
		/** Текущая фаза 0..1: интегрируется по dt, поэтому смена интенсивности
		 *  не телепортирует полосу (меняется только скорость пролёта). */
		float Phase = 0.0f;
		/** Индивидуальный множитель периода. */
		float PeriodScale = 1.0f;
		/** Угол от оси взгляда в начале/конце пролёта, радианы. */
		float StartAngleRad = 0.0f;
		float EndAngleRad = 0.0f;
		/** Направление в плоскости кадра (Y,Z), единичный вектор. */
		FVector2D LateralDir = FVector2D(1.0f, 0.0f);
		/** Индивидуальная яркость (полосы не одинаковые). */
		float Brightness = 1.0f;
	};

	void RebuildStreakParams();
	void ClearWindGeometry();
	void UpdateWindAudio();

	/** Точка полосы в локальных координатах камеры для фазы 0..1. */
	FVector ComputeStreakPoint(const FSaoWindStreak& Streak, float Phase) const;

	/** Интенсивность по скорости: 0 в покое, 0.35..0.6 ходьба, 1.0 выпад. */
	float ComputeIntensityForSpeed(float SpeedCmPerSecond) const;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> TrailMaterialDynamic;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> WindAudio;

	/** Параметры полос, фиксированный seed — ветер не «дрожит» между кадрами. */
	TArray<FSaoWindStreak> Streaks;

	// Переиспользуемые буферы: секция создаётся один раз на MaxStreaks*6 вершин,
	// дальше только UpdateMeshSection — без пересоздания меша каждый кадр.
	TArray<FVector> VertexBuffer;
	TArray<int32> TriangleBuffer;
	TArray<FVector> NormalBuffer;
	TArray<FVector2D> UVBuffer;
	TArray<FLinearColor> ColorBuffer;
	TArray<FProcMeshTangent> TangentBuffer;

	float TargetIntensity = 0.0f;
	float CurrentIntensity = 0.0f;
	int32 ActiveStreakCount = 0;
	bool bSectionBuilt = false;
};