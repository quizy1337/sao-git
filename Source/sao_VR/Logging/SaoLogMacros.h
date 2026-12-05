// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformTime.h"
#include "Logging/LogMacros.h"
#include "Logging/SaoLogManager.h"
#include "Logging/SaoVRLogCategories.h"
#include "SaoVRLog.h"

/**
 * Макросы логирования проекта SAO VR с защитой от флуда и дубликатов.
 *
 * Использование:
 *   SAO_LOG(LogSaoSkills, Log, TEXT("Скилл %s заряжен за %.2f с"), *SkillName, ChargeTime);
 *   SAO_LOG_VERBOSE(LogSaoHands, TEXT("Кисть левая: pitch=%.1f yaw=%.1f"), Pitch, Yaw);
 *   SAO_LOG_WARNING(LogSaoMenu, TEXT("Кнопка меню не найдена: %s"), *ButtonName);
 *   SAO_LOG_ERROR(LogSaoHostility, TEXT("Ошибка репутации: %s"), *ErrorMsg);
 *   SAO_LOG_IMPORTANT(LogSaoVR, Log, TEXT("Критичное событие без троттлинга"));
 *   SAO_LOG_THROTTLED(LogSaoLocomotion, Verbose, 1.0, TEXT("Позиция: %s"), *Loc.ToString());
 *   SAO_LOG_ONCE(LogSaoHUD, Warning, TEXT("Материал HUD не найден"));
 *
 * Как работает защита от роста логов:
 *   1. Сначала проверяется UE_LOG_ACTIVE(Category, Verbosity) — если категория подавлена,
 *      строка даже не форматируется (нулевые накладные расходы).
 *   2. Затем FSaoLogSystem::TryAcquireGameLog проверяет token-bucket лимиты (байт/с и сообщ/с)
 *      и окно схлопывания повторяющихся сообщений.
 *   3. Если сообщение прошло — оно уходит в стандартный UE_LOG (и в консоль/Saved/Logs/sao_VR.log,
 *      и в ротируемый архив Saved/Logs/SaoVR/ через FSaoLogOutputDevice).
 *   4. Если ранее были подавлены дубликаты — перед новым сообщением выводится сводка
 *      "[suppressed N identical messages]".
 */

namespace SaoLogPrivate
{
	FORCEINLINE uint32 HashCallsite(const ANSICHAR* File, int32 Line)
	{
		uint32 Hash = 2166136261u;
		if (File)
		{
			for (const ANSICHAR* P = File; *P; ++P)
			{
				Hash ^= static_cast<uint8>(*P);
				Hash *= 16777619u;
			}
		}
		Hash ^= static_cast<uint32>(Line);
		Hash *= 16777619u;
		return Hash;
	}

	template <typename CategoryType>
	FORCEINLINE void EmitFilteredString(
		const CategoryType& Category,
		ELogVerbosity::Type Verbosity,
		const ANSICHAR* File,
		int32 Line,
		bool bBypassThrottle,
		const FString& Formatted)
	{
		FString SummaryLine;
		const uint32 CallsiteHash = HashCallsite(File, Line);

		if (FSaoLogSystem::Get().TryAcquireGameLog(
			Category.GetCategoryName(),
			Verbosity,
			*Formatted,
			CallsiteHash,
			bBypassThrottle,
			SummaryLine))
		{
			if (!SummaryLine.IsEmpty())
			{
				FMsg::Logf_Internal(File, Line, Category.GetCategoryName(), ELogVerbosity::Log, TEXT("%s"), *SummaryLine);
			}
			FMsg::Logf_Internal(File, Line, Category.GetCategoryName(), Verbosity, TEXT("%s"), *Formatted);
		}
	}
}

#define SAO_LOG_IMPL(Category, Verbosity, bBypassThrottle, Format, ...) \
	do \
	{ \
		if (UE_LOG_ACTIVE(Category, Verbosity)) \
		{ \
			if constexpr ((::ELogVerbosity::Verbosity & ::ELogVerbosity::VerbosityMask) == ::ELogVerbosity::Fatal) \
			{ \
				UE_LOG(Category, Verbosity, Format, ##__VA_ARGS__); \
			} \
			else \
			{ \
				const FString SaoFormattedMsg = FString::Printf(Format, ##__VA_ARGS__); \
				::SaoLogPrivate::EmitFilteredString( \
					Category, \
					::ELogVerbosity::Verbosity, \
					__FILE__, \
					__LINE__, \
					bBypassThrottle, \
					SaoFormattedMsg); \
			} \
		} \
	} while (0)

/** Основной макрос логирования с троттлингом и схлопыванием дублей. */
#define SAO_LOG(Category, Verbosity, Format, ...) \
	SAO_LOG_IMPL(Category, Verbosity, false, Format, ##__VA_ARGS__)

/** Важное событие (смерть, смена состояния, результат теста) — обходит троттлинг, но пишется в общий архив. */
#define SAO_LOG_IMPORTANT(Category, Verbosity, Format, ...) \
	SAO_LOG_IMPL(Category, Verbosity, true, Format, ##__VA_ARGS__)

/** Условный лог с троттлингом. */
#define SAO_CLOG(Condition, Category, Verbosity, Format, ...) \
	do \
	{ \
		if (Condition) \
		{ \
			SAO_LOG_IMPL(Category, Verbosity, false, Format, ##__VA_ARGS__); \
		} \
	} while (0)

/**
 * Лог с локальным интервалом (для Tick и частых событий):
 * не форматирует строку чаще раза в IntervalSec секунд на данном callsite.
 */
#define SAO_LOG_THROTTLED(Category, Verbosity, IntervalSec, Format, ...) \
	do \
	{ \
		if (UE_LOG_ACTIVE(Category, Verbosity)) \
		{ \
			static double SaoLastLogTime = -1.0e9; \
			static uint32 SaoSuppressedHere = 0; \
			const double SaoNow = FPlatformTime::Seconds(); \
			if ((SaoNow - SaoLastLogTime) >= static_cast<double>(IntervalSec)) \
			{ \
				const uint32 SaoPrevSuppressed = SaoSuppressedHere; \
				SaoSuppressedHere = 0; \
				SaoLastLogTime = SaoNow; \
				FString SaoFormattedMsg = FString::Printf(Format, ##__VA_ARGS__); \
				if (SaoPrevSuppressed > 0) \
				{ \
					SaoFormattedMsg += FString::Printf(TEXT(" [throttled %u calls]"), SaoPrevSuppressed); \
				} \
				::SaoLogPrivate::EmitFilteredString( \
					Category, \
					::ELogVerbosity::Verbosity, \
					__FILE__, \
					__LINE__, \
					false, \
					SaoFormattedMsg); \
			} \
			else \
			{ \
				++SaoSuppressedHere; \
			} \
		} \
	} while (0)

/** Лог ровно один раз за сессию на данном callsite. */
#define SAO_LOG_ONCE(Category, Verbosity, Format, ...) \
	do \
	{ \
		if (UE_LOG_ACTIVE(Category, Verbosity)) \
		{ \
			static bool bSaoLoggedOnce = false; \
			if (!bSaoLoggedOnce) \
			{ \
				bSaoLoggedOnce = true; \
				SAO_LOG_IMPL(Category, Verbosity, true, Format, ##__VA_ARGS__); \
			} \
		} \
	} while (0)

#define SAO_LOG_LOG(Category, Format, ...)         SAO_LOG(Category, Log, Format, ##__VA_ARGS__)
#define SAO_LOG_VERBOSE(Category, Format, ...)     SAO_LOG(Category, Verbose, Format, ##__VA_ARGS__)
#define SAO_LOG_VERYVERBOSE(Category, Format, ...) SAO_LOG(Category, VeryVerbose, Format, ##__VA_ARGS__)
#define SAO_LOG_WARNING(Category, Format, ...)     SAO_LOG(Category, Warning, Format, ##__VA_ARGS__)
#define SAO_LOG_ERROR(Category, Format, ...)       SAO_LOG(Category, Error, Format, ##__VA_ARGS__)
#define SAO_LOG_DISPLAY(Category, Format, ...)     SAO_LOG(Category, Display, Format, ##__VA_ARGS__)
#define SAO_LOG_FATAL(Category, Format, ...)       SAO_LOG(Category, Fatal, Format, ##__VA_ARGS__)
