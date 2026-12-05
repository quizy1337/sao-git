// Copyright Epic Games, Inc. All Rights Reserved.
//
// Консольные команды системы логирования SAO VR.
//
// Почему FAutoConsoleCommand, а не UFUNCTION(Exec): команды должны находиться
// независимо от того, кто обрабатывает строку (GEngine->Exec, пешка, -ExecCmds),
// и работать ещё до появления мира — из того же StartModule, что и сама система.
//
// Команды:
//   SaoLog.Status                       — состояние: файл, потоки, лимиты, топ категорий;
//   SaoLog.SelfTest                     — встроенный самотест ротации/лимитов/дублей;
//   SaoLog.Rotate                       — принудительная ротация архива;
//   SaoLog.Flush                        — сбросить буфер на диск;
//   SaoLog.SetLimits <Bps> <MsgPerSec>  — лимиты архива в рантайме;
//   SaoLog.SetCategory <Cat> <Bps> <Msg>— лимит конкретной категории;
//   SaoLog.ResetCategory <Cat>          — вернуть категорию к общему лимиту;
//   SaoLog.Stress <Sec> <Bytes>         — проливка флуда с проверкой потолка роста.

#include "Logging/SaoLogManager.h"

#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Logging/LogVerbosity.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
	void SaoLogStatus(const TArray<FString>& Args, FOutputDevice& Ar)
	{
		// Первая строка — компактная и машинно-читаемая: по ней playtest-сценарий
		// (Tools/playtest/scenarios/logs.py) проверяет, что архив открыт и лимиты
		// пришли из [SaoVR.Logging], не разбирая многострочный отчёт.
		const FSaoLogStatsSnapshot S = FSaoLogSystem::Get().GetStatsSnapshot();
		const FSaoLogConfig C = FSaoLogSystem::Get().GetConfig();
		Ar.Logf(TEXT("[SaoLog.Status] файл=%s записано=%llu байт отброшено=%llu лимит_файла=%d лимит_игры=%d игра_прошло=%llu игра_отброшено=%llu"),
			S.CurrentLogFilePath.IsEmpty() ? TEXT("<нет>") : *S.CurrentLogFilePath,
			S.FileWrittenBytes,
			S.FileDroppedMessages,
			C.MaxFileBytesPerSecond,
			C.MaxGameBytesPerSecond,
			S.GameEmittedMessages,
			S.GameDroppedMessages);

		Ar.Logf(TEXT("%s"), *FSaoLogSystem::Get().FormatStatusReport());
	}

	void SaoLogSelfTest(const TArray<FString>& Args, FOutputDevice& Ar)
	{
		FString Report;
		FSaoLogSystem::Get().RunSelfTest(Report);
		Ar.Logf(TEXT("%s"), *Report);
	}

	void SaoLogRotate(const TArray<FString>& Args, FOutputDevice& Ar)
	{
		FSaoLogSystem::Get().ForceRotateFile();
		Ar.Logf(TEXT("[SaoLog.Rotate] архив ротирован: %s"),
			*FSaoLogSystem::Get().GetStatsSnapshot().CurrentLogFilePath);
	}

	void SaoLogFlush(const TArray<FString>& Args, FOutputDevice& Ar)
	{
		FSaoLogSystem::Get().FlushFileSink();
		Ar.Logf(TEXT("[SaoLog.Flush] буфер сброшен на диск"));
	}

	void SaoLogSetLimits(const TArray<FString>& Args, FOutputDevice& Ar)
	{
		if (Args.Num() < 2)
		{
			Ar.Logf(TEXT("usage: SaoLog.SetLimits <BytesPerSecond> <MessagesPerSecond> [GameBytesPerSecond]"));
			return;
		}
		const int32 Bytes = FCString::Atoi(*Args[0]);
		const int32 Msgs = FCString::Atoi(*Args[1]);
		const int32 GameBytes = (Args.Num() > 2) ? FCString::Atoi(*Args[2]) : -1;
		FSaoLogSystem::Get().SetGlobalRateLimits(Bytes, Msgs, GameBytes);

		const FSaoLogConfig C = FSaoLogSystem::Get().GetConfig();
		Ar.Logf(TEXT("[SaoLog.SetLimits] файл: <= %d байт/с, <= %d сообщ/с; игра: <= %d байт/с"),
			C.MaxFileBytesPerSecond, C.MaxFileMessagesPerSecond, C.MaxGameBytesPerSecond);
	}

	void SaoLogSetCategory(const TArray<FString>& Args, FOutputDevice& Ar)
	{
		if (Args.Num() < 3)
		{
			Ar.Logf(TEXT("usage: SaoLog.SetCategory <CategoryName> <BytesPerSecond> <MessagesPerSecond>"));
			return;
		}
		const FName Category(*Args[0]);
		const int32 Bytes = FCString::Atoi(*Args[1]);
		const int32 Msgs = FCString::Atoi(*Args[2]);
		FSaoLogSystem::Get().SetCategoryLimit(Category, Bytes, Msgs);
		Ar.Logf(TEXT("[SaoLog.SetCategory] %s: <= %d байт/с, <= %d сообщ/с"), *Category.ToString(), Bytes, Msgs);
	}

	void SaoLogResetCategory(const TArray<FString>& Args, FOutputDevice& Ar)
	{
		if (Args.Num() < 1)
		{
			Ar.Logf(TEXT("usage: SaoLog.ResetCategory <CategoryName>"));
			return;
		}
		const FName Category(*Args[0]);
		FSaoLogSystem::Get().ResetCategoryThrottle(Category);
		Ar.Logf(TEXT("[SaoLog.ResetCategory] %s: общий лимит"), *Category.ToString());
	}

	/**
	 * Проливка флуда: N секунд генерируем сообщения через оба контура (игровой
	 * pre-UE_LOG и файловый архив) и меряем, сколько реально записалось.
	 * Это и есть доказательство «логи не растут на мегабайты в секунду».
	 */
	void SaoLogStress(const TArray<FString>& Args, FOutputDevice& Ar)
	{
		const float Seconds = (Args.Num() > 0) ? FMath::Clamp(FCString::Atof(*Args[0]), 0.2f, 20.0f) : 2.0f;
		const int32 BytesPerMessage = (Args.Num() > 1) ? FMath::Clamp(FCString::Atoi(*Args[1]), 8, 900) : 200;

		FSaoLogSystem& System = FSaoLogSystem::Get();
		const FSaoLogStatsSnapshot Before = System.GetStatsSnapshot();

		const FString Payload = FString::ChrN(BytesPerMessage, TEXT('X'));
		const FName StressCategory(TEXT("LogSaoLog"));
		const double Start = FPlatformTime::Seconds();
		double End = Start + Seconds;

		int64 Attempts = 0;
		int64 GameAccepted = 0;
		int64 FileAccepted = 0;

		while (FPlatformTime::Seconds() < End)
		{
			for (int32 Inner = 0; Inner < 200; ++Inner)
			{
				++Attempts;
				const FString Line = FString::Printf(TEXT("[stress] %lld %s"), Attempts, *Payload);

				FString Summary;
				if (System.TryAcquireGameLog(StressCategory, ELogVerbosity::Log, *Line, 0x5157u, false, Summary))
				{
					++GameAccepted;
				}
				System.HandleGlobalLogLine(*Line, ELogVerbosity::Log, StressCategory, FPlatformTime::Seconds());
				++FileAccepted;
			}
		}

		System.FlushFileSink();
		const FSaoLogStatsSnapshot After = System.GetStatsSnapshot();
		const double Elapsed = FMath::Max(FPlatformTime::Seconds() - Start, 0.001);

		const int64 GameDelta = static_cast<int64>(After.GameEmittedMessages - Before.GameEmittedMessages);
		const int64 GameDropped = static_cast<int64>(After.GameDroppedMessages - Before.GameDroppedMessages);
		const int64 FileDelta = static_cast<int64>(After.FileWrittenMessages - Before.FileWrittenMessages);
		const int64 FileDropped = static_cast<int64>(After.FileDroppedMessages - Before.FileDroppedMessages);
		const int64 FileBytesDelta = static_cast<int64>(After.FileWrittenBytes - Before.FileWrittenBytes);

		const double GameBps = static_cast<double>(GameDelta) * BytesPerMessage / Elapsed;
		const double FileBps = static_cast<double>(FileBytesDelta) / Elapsed;

		const FSaoLogConfig C = System.GetConfig();
		const bool bGameOk = C.MaxGameBytesPerSecond <= 0
			|| GameBps <= C.MaxGameBytesPerSecond * (C.BurstMultiplier + 0.5);
		const bool bFileOk = C.MaxFileBytesPerSecond <= 0
			|| FileBps <= C.MaxFileBytesPerSecond * (C.BurstMultiplier + 0.5);

		Ar.Logf(TEXT("[SaoLog.Stress] игровой контур: %s, архив: %s"),
			bGameOk ? TEXT("PASS") : TEXT("FAIL"),
			bFileOk ? TEXT("PASS") : TEXT("FAIL"));
		Ar.Logf(TEXT("[SaoLog.Stress] за %.2f с: попыток %lld, игровой контур принял %lld (отброшено %lld), файл принял %lld (отброшено %lld, %lld байт)"),
			Elapsed, Attempts, GameDelta, GameDropped, FileDelta, FileDropped, FileBytesDelta);
		Ar.Logf(TEXT("[SaoLog.Stress] скорость: игра %.1f KiB/s (лимит %d), файл %.1f KiB/s (лимит %d)"),
			GameBps / 1024.0, C.MaxGameBytesPerSecond, FileBps / 1024.0, C.MaxFileBytesPerSecond);
	}

	FAutoConsoleCommandWithArgsAndOutputDevice GSaoLogStatusCmd(
		TEXT("SaoLog.Status"),
		TEXT("SaoLog.Status — состояние системы логов: файл, потоки, лимиты, топ категорий."),
		FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateStatic(&SaoLogStatus));

	FAutoConsoleCommandWithArgsAndOutputDevice GSaoLogSelfTestCmd(
		TEXT("SaoLog.SelfTest"),
		TEXT("SaoLog.SelfTest — встроенный самотест: ротация, лимиты, схлопывание дублей."),
		FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateStatic(&SaoLogSelfTest));

	FAutoConsoleCommandWithArgsAndOutputDevice GSaoLogRotateCmd(
		TEXT("SaoLog.Rotate"),
		TEXT("SaoLog.Rotate — принудительно ротировать архив логов."),
		FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateStatic(&SaoLogRotate));

	FAutoConsoleCommandWithArgsAndOutputDevice GSaoLogFlushCmd(
		TEXT("SaoLog.Flush"),
		TEXT("SaoLog.Flush — сбросить буфер логов на диск."),
		FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateStatic(&SaoLogFlush));

	FAutoConsoleCommandWithArgsAndOutputDevice GSaoLogSetLimitsCmd(
		TEXT("SaoLog.SetLimits"),
		TEXT("SaoLog.SetLimits <BytesPerSecond> <MessagesPerSecond> [GameBytesPerSecond] — лимиты архива в рантайме."),
		FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateStatic(&SaoLogSetLimits));

	FAutoConsoleCommandWithArgsAndOutputDevice GSaoLogSetCategoryCmd(
		TEXT("SaoLog.SetCategory"),
		TEXT("SaoLog.SetCategory <CategoryName> <BytesPerSecond> <MessagesPerSecond> — лимит одной категории."),
		FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateStatic(&SaoLogSetCategory));

	FAutoConsoleCommandWithArgsAndOutputDevice GSaoLogResetCategoryCmd(
		TEXT("SaoLog.ResetCategory"),
		TEXT("SaoLog.ResetCategory <CategoryName> — вернуть категорию к общему лимиту."),
		FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateStatic(&SaoLogResetCategory));

	FAutoConsoleCommandWithArgsAndOutputDevice GSaoLogStressCmd(
		TEXT("SaoLog.Stress"),
		TEXT("SaoLog.Stress <Seconds> <BytesPerMessage> — проливка флуда с проверкой потолка роста."),
		FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateStatic(&SaoLogStress));
}