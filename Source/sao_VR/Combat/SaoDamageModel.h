// Copyright Epic Games, Inc. All Rights Reserved.
//
// Модель урона по противнику (требование quizy 2026-11-18).
//
// Урон больше НЕ «за касание»: он считается как
//   БазовыйУронМеча * МножительСкорости * МножительПокрытия * МножительЗоны.
//
//  1. Скорость кончика клинка: 0 м/с -> 0, 15 м/с (и выше) -> 1.0.
//  2. Покрытие хитбокса: насколько меч прошёл по телу — от края до края = 1.0.
//     Считается как расстояние между первой и самой дальней точкой контакта,
//     делённое на диаметр коллизии цели (2 * радиус капсулы).
//  3. Зона: ноги 50%, тело 85%, голова/шея/предплечье 100%.
//
// Математика вынесена в отдельный UObject без состояния, чтобы её можно было
// проверять без мира (self-test) и чтобы оружие/моб не дублировали формулы.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "SaoDamageModel.generated.h"

/** Зона попадания. Предплечье/шея считаются зоной Head (100%), как просил quizy. */
UENUM(BlueprintType)
enum class ESaoHitZone : uint8
{
	Legs	UMETA(DisplayName = "Legs"),
	Body	UMETA(DisplayName = "Body"),
	Head	UMETA(DisplayName = "Head / Neck / Forearm"),
	MAX		UMETA(Hidden)
};

/** Настройки боевой модели. Читаются из секции [SaoVR.Combat] (DefaultGame.ini). */
struct SAO_VR_API FSaoCombatSettings
{
	/** Скорость, при которой множитель скорости равен 1.0 (м/с). */
	float MaxSpeedMps = 15.0f;
	/** Нижняя граница шкалы скорости (м/с). */
	float MinSpeedMps = 0.0f;
	/** Минимальный множитель покрытия: даже скользящий удар не должен давать 0. */
	float MinCoverageMultiplier = 0.10f;
	/** Множители зон. */
	float LegsMultiplier = 0.50f;
	float BodyMultiplier = 0.85f;
	float HeadMultiplier = 1.00f;
	/** Границы зон по высоте: доля роста от ступней (0 — пол, 1 — макушка). */
	float LegsTopFraction = 0.40f;
	float BodyTopFraction = 0.85f;
};

/** Разбор одного попадания: виден в логе, exec-команде и в VFX. */
USTRUCT(BlueprintType)
struct SAO_VR_API FSaoDamageBreakdown
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Combat")
	float BaseDamage = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Combat")
	float TipSpeedMps = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Combat")
	float SpeedMultiplier = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Combat")
	float CoverageCm = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Combat")
	float CoverageMultiplier = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Combat")
	ESaoHitZone Zone = ESaoHitZone::Body;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Combat")
	float ZoneMultiplier = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Combat")
	float FinalDamage = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Combat")
	float HeightFraction = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Combat")
	bool bValid = false;

	FString ToString() const;
};

/**
 * Чистая математика урона. Никакого мира и состояния — только формулы из ТЗ.
 */
UCLASS()
class SAO_VR_API USaoDamageModel : public UObject
{
	GENERATED_BODY()

public:
	/** Настройки из [SaoVR.Combat]; кэшируются, сбрасываются ResetSettings(). */
	static const FSaoCombatSettings& GetSettings();

	/** Перечитать ini (self-test/горячая правка). */
	static void ResetSettings();

	/** clamp((Mps - Min) / (Max - Min), 0, 1). */
	static float ComputeSpeedMultiplier(float TipSpeedMps, const FSaoCombatSettings& Settings);

	/** clamp(CoverageCm / DiameterCm, MinCoverage, 1). */
	static float ComputeCoverageMultiplier(float CoverageCm, float BodyDiameterCm, const FSaoCombatSettings& Settings);

	/** Зона по доле роста: 0 — ступни, 1 — макушка. */
	static ESaoHitZone ZoneFromHeightFraction(float HeightFraction, const FSaoCombatSettings& Settings);

	/** Зона по явным границам (для целей с другой пропорцией тела: кабан, и т.п.). */
	static ESaoHitZone ZoneFromFractions(float HeightFraction, float LegsMaxFraction, float HeadMinFraction);

	static float ZoneMultiplier(ESaoHitZone Zone, const FSaoCombatSettings& Settings);

	/** Полный расчёт: база * скорость * покрытие * зона. */
	static FSaoDamageBreakdown Evaluate(
		float BaseDamage,
		float TipSpeedMps,
		float CoverageCm,
		float BodyDiameterCm,
		float HeightFraction);

	/**
	 * То же, но с границами зон конкретной цели: у кабана голова на 55% роста,
	 * а не на 85%, как у гуманоида. Иначе удар по морде считался бы «телом».
	 */
	static FSaoDamageBreakdown EvaluateWithProfile(
		float BaseDamage,
		float TipSpeedMps,
		float CoverageCm,
		float BodyDiameterCm,
		float HeightFraction,
		float LegsMaxFraction,
		float HeadMinFraction);

	/** Человекочитаемое имя зоны для логов. */
	static const TCHAR* ZoneToString(ESaoHitZone Zone);
};