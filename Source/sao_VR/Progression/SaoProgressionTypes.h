// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "SaoProgressionTypes.generated.h"

/** Ветка графа прокачки (задаёт цвет акцента, категорию и группировку в UI). */
UENUM(BlueprintType)
enum class ESaoProgressionBranch : uint8
{
	Core = 0,
	Vitality = 1,
	Blade = 2,
	Skill = 3,
	Agility = 4
};

/** Статическое описание узла графа прокачки (единый источник для подсистемы и виджета). */
struct SAO_VR_API FSaoProgressionNodeDef
{
	int32 Id = 0;
	FName Key;
	const TCHAR* Title = TEXT("");
	const TCHAR* ShortLabel = TEXT("");
	const TCHAR* CategoryLabel = TEXT("");
	const TCHAR* Description = TEXT("");
	const TCHAR* PerRankBonusText = TEXT("");
	const TCHAR* IconPath = TEXT("");
	ESaoProgressionBranch Branch = ESaoProgressionBranch::Core;

	/** Позиция узла относительно центра области графа, px (1 px == 0.06 см). */
	FVector2f GraphOffset = FVector2f::ZeroVector;
	float RadiusPx = 36.0f;
	int32 MaxRank = 1;
	int32 CostSP = 1;

	/** Узлы-предшественники (для разблокировки достаточно хотя бы одного с рангом >= 1; INDEX_NONE = нет). */
	int32 PrereqA = INDEX_NONE;
	int32 PrereqB = INDEX_NONE;
};

/** Направленное ребро графа зависимостей. */
struct SAO_VR_API FSaoProgressionEdgeDef
{
	int32 FromId = 0;
	int32 ToId = 0;
};

/** Агрегированные боевые и физические бонусы от прокачанных узлов графа. */
USTRUCT(BlueprintType)
struct SAO_VR_API FSaoProgressionBonuses
{
	GENERATED_BODY()

	/** Прибавка к максимуму здоровья игрока (сверх базы 100). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Progression")
	float BonusMaxHealth = 0.0f;

	/** Множитель базового урона клинка (1.0 = база). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Progression")
	float SwordDamageScale = 1.0f;

	/** Множитель урона и дальности скиллов (Lunge / CrossStrike). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Progression")
	float SkillDamageScale = 1.0f;

	/** Прибавка к дальности полёта волн Двойного удара, см. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Progression")
	float CrossWaveRangeBonusCm = 0.0f;

	/** Множитель скорости бега. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Progression")
	float MoveSpeedScale = 1.0f;

	/** Ускорение заряда скилла в motion-слотах (1.0 = 0.5 с; 1.5 -> 0.33 с). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Progression")
	float ChargeSpeedScale = 1.0f;

	/** Прибавка к коэффициенту ширины хитбокса на выпаде. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Progression")
	float HitboxWidthScaleBonus = 0.0f;

	/** Множитель скорости выпада. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Progression")
	float LungeSpeedScale = 1.0f;

	/** Лечение игрока при убийстве моба (Aincrad Aegis). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Progression")
	float KillHealAmount = 0.0f;
};

/**
 * Снимок состояния прокачки для UI (меню аватара, граф и инспектор) без прямых зависимостей от подсистемы.
 */
struct SAO_VR_API FSaoProgressionViewModel
{
	static constexpr int32 NodeCount = 9;

	int32 Level = 1;
	int32 Exp = 0;
	int32 ExpToNextLevel = 250;
	int32 Col = 0;
	int32 SkillPoints = 0;
	int32 Ranks[NodeCount] = { 1, 0, 0, 0, 0, 0, 0, 0, 0 };
	FSaoProgressionBonuses Bonuses;
};
