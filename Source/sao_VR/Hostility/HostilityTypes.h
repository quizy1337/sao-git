// Copyright Epic Games, Inc. All Rights Reserved.
//
// Система враждебности SAO: типы, конфиг и чистые правила цвета.
//
// Правила игроков (человек, который убил человека):
//   * зелёный  — по умолчанию, ни одного убийства человека;
//   * жёлтый   — 1..2 убийства человека, держится 2 игровых дня и снимается само;
//   * красный  — 3+ убийства человека (порог KillsForRed), навсегда.
// Окно наказания скользящее: убийства старше YellowDurationDays перестают
// считаться, поэтому жёлтый "истекает", а красный, однажды набранный, — нет.
//
// Правила мобов:
//   * зелёный  — невраждебный, урон его не меняет;
//   * жёлтый   — сам не нападает, но от ЛЮБОГО полученного урона краснеет и мстит;
//   * красный  — нападает сам.

#pragma once

#include "CoreMinimal.h"
#include "HostilityTypes.generated.h"

/** Цвет ромба враждебности. */
UENUM(BlueprintType)
enum class ESaoHostilityColor : uint8
{
	Green UMETA(DisplayName = "Зелёный (мирный)"),
	Yellow UMETA(DisplayName = "Жёлтый (агрессор)"),
	Red UMETA(DisplayName = "Красный (убийца)")
};

/** Кто перед нами: человек (игрок или NPC-человек) или моб. Правила цвета разные. */
UENUM(BlueprintType)
enum class ESaoHostilityRole : uint8
{
	Person UMETA(DisplayName = "Человек"),
	Mob UMETA(DisplayName = "Моб")
};

/** От чего отсчитывать точку ромба. */
UENUM(BlueprintType)
enum class ESaoMarkerAnchor : uint8
{
	/** По умолчанию: над головой/верхом существа (AboveHead). */
	Auto UMETA(DisplayName = "По роли"),
	/** Верх головы (верх капсулы) + HeightAboveAnchorCm. */
	AboveHead UMETA(DisplayName = "Над головой"),
	/** Середина тела (центр капсулы) + HeightAboveAnchorCm. */
	AboveBodyCenter UMETA(DisplayName = "Над серединой тела")
};

/** Человекочитаемое имя цвета — для логов и отладочных команд. */
inline const TCHAR* SaoHostilityColorName(ESaoHostilityColor Color)
{
	switch (Color)
	{
	case ESaoHostilityColor::Yellow: return TEXT("Yellow");
	case ESaoHostilityColor::Red:    return TEXT("Red");
	default:                         return TEXT("Green");
	}
}

/** Человекочитаемое имя роли. */
inline const TCHAR* SaoHostilityRoleName(ESaoHostilityRole Role)
{
	return Role == ESaoHostilityRole::Mob ? TEXT("Mob") : TEXT("Person");
}

/**
 * Учёт убийств людей одним человеком.
 *
 * KillTimes — игровые секунды каждого убийства (монотонно растут).
 * Окно наказания = YellowDurationDays * GameDayLengthSeconds: всё, что старше,
 * перестаёт считаться (жёлтый снимается), но bPermanentRed не снимается никогда.
 */
USTRUCT(BlueprintType)
struct SAO_VR_API FSaoPersonHostilityRecord
{
	GENERATED_BODY()

	/** Игровые секунды убийств человека, по возрастанию. */
	UPROPERTY(BlueprintReadOnly, Category = "Hostility")
	TArray<double> KillTimes;

	/** Набрал KillsForRed за окно — красный навсегда, время его не снимает. */
	UPROPERTY(BlueprintReadOnly, Category = "Hostility")
	bool bPermanentRed = false;

	/** Сколько убийств ещё в окне наказания (включая только что совершённые). */
	int32 CountKillsInWindow(double NowSeconds, double WindowSeconds) const
	{
		const double Cutoff = NowSeconds - WindowSeconds;
		int32 Count = 0;
		for (const double KillTime : KillTimes)
		{
			if (KillTime >= Cutoff)
			{
				++Count;
			}
		}
		return Count;
	}

	/** Регистрирует убийство: обрезает устаревшие, добавляет новое, ставит вечный красный при пороге. */
	void AddKill(double NowSeconds, double WindowSeconds, int32 KillsForRed)
	{
		PruneOlderThan(NowSeconds - WindowSeconds);
		KillTimes.Add(NowSeconds);
		if (CountKillsInWindow(NowSeconds, WindowSeconds) >= FMath::Max(1, KillsForRed))
		{
			bPermanentRed = true;
		}
	}

	/** Убирает убийства, которые уже не считаются. Время идёт только вперёд. */
	void PruneOlderThan(double CutoffSeconds)
	{
		int32 FirstKept = 0;
		while (FirstKept < KillTimes.Num() && KillTimes[FirstKept] < CutoffSeconds)
		{
			++FirstKept;
		}
		if (FirstKept > 0)
		{
			KillTimes.RemoveAt(0, FirstKept);
		}
	}

	/** Цвет по текущему состоянию. */
	ESaoHostilityColor GetColor(double NowSeconds, double WindowSeconds, int32 KillsForRed) const
	{
		const int32 Kills = CountKillsInWindow(NowSeconds, WindowSeconds);
		if (bPermanentRed || Kills >= FMath::Max(1, KillsForRed))
		{
			return ESaoHostilityColor::Red;
		}
		return Kills > 0 ? ESaoHostilityColor::Yellow : ESaoHostilityColor::Green;
	}

	/** Сколько секунд ещё держится жёлтый (0, если убийств в окне нет). */
	double GetSecondsUntilYellowEnds(double NowSeconds, double WindowSeconds) const
	{
		if (KillTimes.Num() == 0)
		{
			return 0.0;
		}
		const double LastKill = KillTimes.Last();
		return FMath::Max(0.0, LastKill + WindowSeconds - NowSeconds);
	}

	/** Полный сброс (отладочная команда). */
	void Reset()
	{
		KillTimes.Reset();
		bPermanentRed = false;
	}
};

/** Чистые правила без UObject — их проверяет SelfTest и автотесты. */
namespace SaoHostilityRules
{
	/** Цвет человека по числу убийств в окне наказания. */
	inline ESaoHostilityColor ColorForKills(int32 KillsInWindow, int32 KillsForRed, bool bPermanentRed)
	{
		if (bPermanentRed || KillsInWindow >= FMath::Max(1, KillsForRed))
		{
			return ESaoHostilityColor::Red;
		}
		return KillsInWindow > 0 ? ESaoHostilityColor::Yellow : ESaoHostilityColor::Green;
	}

	/**
	 * Правило мобов: урон краснит ТОЛЬКО жёлтого (он мстит).
	 * Зелёный остаётся зелёным, красный остаётся красным.
	 */
	inline ESaoHostilityColor ColorAfterMobDamage(ESaoHostilityColor Current)
	{
		return Current == ESaoHostilityColor::Yellow ? ESaoHostilityColor::Red : Current;
	}

	/** Может ли носитель цвета быть враждебным кому-либо. */
	inline bool IsHostileColor(ESaoHostilityColor Color)
	{
		return Color == ESaoHostilityColor::Red;
	}
}