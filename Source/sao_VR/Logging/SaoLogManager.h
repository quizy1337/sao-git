// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "HAL/CriticalSection.h"
#include "Logging/LogVerbosity.h"
#include "Misc/OutputDevice.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "SaoLogManager.generated.h"

class FArchive;

/**
 * Конфигурация системы логирования SAO VR (читается из DefaultGame.ini [SaoVR.Logging]).
 */
struct SAO_VR_API FSaoLogConfig
{
	bool bEnabled = true;
	bool bEnableFileSink = true;
	FString LogDirectory;

	// Ротация файлов (Saved/Logs/SaoVR/SaoVR_*.log)
	int64 MaxFileSizeBytes = 2 * 1024 * 1024;   // 2 MiB на файл
	int32 MaxFileCount = 10;                    // максимум 10 файлов
	int64 MaxTotalDiskBytes = 20 * 1024 * 1024; // максимум 20 MiB на диске
	float FlushIntervalSeconds = 0.25f;

	// Защита от флуда (pre-UE_LOG для игровых макросов SAO_LOG*)
	int32 MaxGameBytesPerSecond = 65536;        // 64 KiB/s
	int32 MaxGameMessagesPerSecond = 200;

	// Защита от флуда (глобальный перехватчик GLog -> ротируемый файл, включая логи движка)
	int32 MaxFileBytesPerSecond = 131072;       // 128 KiB/s (строго << 2 MB/s)
	int32 MaxFileMessagesPerSecond = 400;

	// Лимит на одну категорию (чтобы одна шумная категория не забила весь бюджет)
	int32 PerCategoryMaxBytesPerSecond = 24576; // 24 KiB/s
	int32 PerCategoryMaxMessagesPerSecond = 60;

	// Отдельный потолок для Warning/Error (чтобы ошибка в Tick не раздула лог)
	int32 ErrorWarningMaxBytesPerSecond = 32768; // 32 KiB/s
	int32 ErrorWarningMaxMessagesPerSecond = 50;

	// Допустимый кратковременный всплеск (token bucket capacity = Rate * BurstMultiplier)
	float BurstMultiplier = 2.0f;

	// Схлопывание повторяющихся сообщений
	double DuplicateWindowSeconds = 2.0;
	int32 MaxIdenticalPerWindow = 2;
};

/**
 * Статистика по одной категории логов.
 */
struct SAO_VR_API FSaoLogCategoryStats
{
	uint64 EmittedMessages = 0;
	uint64 EmittedBytes = 0;
	uint64 DroppedByRateLimit = 0;
	uint64 CollapsedDuplicates = 0;
};

/**
 * Снимок состояния системы логов для диагностики и самотеста.
 */
struct SAO_VR_API FSaoLogStatsSnapshot
{
	FString CurrentLogFilePath;
	int64 CurrentFileBytes = 0;
	int32 RotationCount = 0;

	uint64 GameEmittedMessages = 0;
	uint64 GameEmittedBytes = 0;
	uint64 GameDroppedMessages = 0;
	uint64 GameCollapsedDuplicates = 0;

	uint64 FileWrittenMessages = 0;
	uint64 FileWrittenBytes = 0;
	uint64 FileDroppedMessages = 0;
	uint64 FileCollapsedDuplicates = 0;

	double CurrentFileBytesPerSec = 0.0;
	double PeakFileBytesPerSec = 0.0;
	double CurrentGameBytesPerSec = 0.0;
	double PeakGameBytesPerSec = 0.0;

	TMap<FName, FSaoLogCategoryStats> PerCategory;
};

/**
 * Потокобезопасный перехватчик GLog с ротацией файлов, буферизацией,
 * token-bucket ограничением скорости и схлопыванием дубликатов.
 */
class SAO_VR_API FSaoLogOutputDevice final : public FOutputDevice
{
public:
	explicit FSaoLogOutputDevice(class FSaoLogSystem* InOwner);
	virtual ~FSaoLogOutputDevice() override;

	virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override;
	virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category, const double Time) override;
	virtual void Flush() override;
	virtual void TearDown() override;

	virtual bool CanBeUsedOnAnyThread() const override { return true; }
	virtual bool CanBeUsedOnPanicThread() const override { return false; }

private:
	class FSaoLogSystem* Owner = nullptr;
};

/**
 * Ядро системы логирования SAO VR.
 *
 * Инициализируется при загрузке модуля (StartupModule), поэтому работает с 0-го кадра
 * в -game, PIE, редакторе и командлетах — ещё до создания GameInstance.
 *
 * Двухуровневая защита от роста логов на мегабайты в секунду:
 *   1. Pre-UE_LOG фильтр (TryAcquireGameLog) в макросах SAO_LOG*: отсекает флуд и дубли
 *      до форматирования и до попадания в UE_LOG (защищает и Saved/Logs/sao_VR.log).
 *   2. Глобальный перехватчик GLog (FSaoLogOutputDevice): пишет ВСЕ логи (игры и движка)
 *      в ротируемый архив Saved/Logs/SaoVR/ с жёстким потолком байт/с и схлопыванием дублей.
 */
class SAO_VR_API FSaoLogSystem
{
public:
	static FSaoLogSystem& Get();

	void Initialize();
	void Shutdown();
	bool IsInitialized() const { return bInitialized; }

	void ReloadConfig();

	/**
	 * Быстрая проверка до форматирования строки (по категории и вербозности).
	 */
	bool CanPotentiallyEmitGameLog(FName Category, ELogVerbosity::Type Verbosity) const;

	/**
	 * Проверка и учёт игрового сообщения перед вызовом UE_LOG.
	 * Если сообщение схлопнуто как дубль или отброшено лимитом — возвращает false.
	 * При необходимости заполняет OutSummaryLine (сводка по ранее подавленным дублям).
	 */
	bool TryAcquireGameLog(
		FName Category,
		ELogVerbosity::Type Verbosity,
		const TCHAR* Message,
		uint32 CallsiteHash,
		bool bBypassThrottle,
		FString& OutSummaryLine);

	/**
	 * Обработка любой строки, пришедшей из GLog (движок + игра), и запись в ротируемый файл.
	 */
	void HandleGlobalLogLine(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category, double Time);

	void FlushFileSink();
	void ForceRotateFile();

	void SetGlobalRateLimits(int32 InMaxFileBytesPerSec, int32 InMaxFileMsgPerSec, int32 InMaxGameBytesPerSec = -1);
	void SetCategoryLimit(FName Category, int32 MaxBytesPerSec, int32 MaxMsgPerSec);
	void ResetCategoryThrottle(FName Category);

	FSaoLogConfig GetConfig() const;
	FSaoLogStatsSnapshot GetStatsSnapshot() const;
	FString FormatStatusReport() const;

	/** Встроенный самотест (вызывается командой SaoLog.SelfTest). */
	bool RunSelfTest(FString& OutReport);

private:
	FSaoLogSystem() = default;
	~FSaoLogSystem() = default;
	FSaoLogSystem(const FSaoLogSystem&) = delete;
	FSaoLogSystem& operator=(const FSaoLogSystem&) = delete;

	struct FTokenBucket
	{
		double ByteTokens = 0.0;
		double MsgTokens = 0.0;
		double LastRefillTime = 0.0;

		void Reset(double Now, double ByteCap, double MsgCap)
		{
			ByteTokens = ByteCap;
			MsgTokens = MsgCap;
			LastRefillTime = Now;
		}

		bool TryConsume(double Now, double ByteRate, double MsgRate, double BurstMul, int32 Bytes, int32 Msgs = 1);
	};

	struct FDuplicateEntry
	{
		uint64 Hash = 0;
		FName Category;
		ELogVerbosity::Type Verbosity = ELogVerbosity::Log;
		double WindowStartTime = 0.0;
		int32 CountInWindow = 0;
		int32 SuppressedCount = 0;
		FString Preview;
	};

	struct FCategoryOverride
	{
		int32 MaxBytesPerSecond = -1;
		int32 MaxMessagesPerSecond = -1;
	};

	struct FRateWindow
	{
		double WindowStart = 0.0;
		uint64 BytesInWindow = 0;
		double CurrentBytesPerSec = 0.0;
		double PeakBytesPerSec = 0.0;

		void Record(double Now, uint64 Bytes);
		void Refresh(double Now);
	};

	bool OnTicker(float DeltaTime);
	void LoadConfigLocked();
	void OpenNewLogFileLocked();
	void CloseLogFileLocked();
	void PruneOldLogFilesLocked();
	void FlushWriteBufferLocked();
	void AppendLineToBufferLocked(const FString& Line, bool bImmediateFlush);
	void FlushExpiredDuplicatesLocked(double Now, bool bEmitToFile, bool bEmitToGameLog);

	static bool IsPriorityMessage(FName Category, ELogVerbosity::Type Verbosity, const TCHAR* Message);
	static uint64 ComputeMessageHash(FName Category, ELogVerbosity::Type Verbosity, const TCHAR* Message, uint32 CallsiteHash);
	static FString MakePreview(const TCHAR* Message, int32 MaxLen = 96);
	static const TCHAR* VerbosityToString(ELogVerbosity::Type Verbosity);

	mutable FCriticalSection Mutex;
	bool bInitialized = false;
	FSaoLogConfig Config;

	// Pre-UE_LOG состояние (игровые макросы)
	FTokenBucket GameGlobalBucket;
	FTokenBucket GameErrorBucket;
	TMap<FName, FTokenBucket> GameCategoryBuckets;
	TMap<uint64, FDuplicateEntry> GameDuplicates;
	FRateWindow GameRateWindow;
	uint64 GameEmittedMessages = 0;
	uint64 GameEmittedBytes = 0;
	uint64 GameDroppedMessages = 0;
	uint64 GameCollapsedDuplicates = 0;

	// Состояние файлового перехватчика GLog
	FTokenBucket FileGlobalBucket;
	FTokenBucket FileErrorBucket;
	TMap<FName, FTokenBucket> FileCategoryBuckets;
	TMap<uint64, FDuplicateEntry> FileDuplicates;
	FRateWindow FileRateWindow;
	uint64 FileWrittenMessages = 0;
	uint64 FileWrittenBytes = 0;
	uint64 FileDroppedMessages = 0;
	uint64 FileCollapsedDuplicates = 0;

	TMap<FName, FCategoryOverride> CategoryOverrides;
	TMap<FName, FSaoLogCategoryStats> PerCategoryStats;

	// Файловый вывод
	TUniquePtr<FSaoLogOutputDevice> OutputDevice;
	TUniquePtr<FArchive> FileWriter;
	TArray<uint8> WriteBuffer;
	FString ResolvedLogDir;
	FString CurrentLogFilePath;
	int64 CurrentFileBytes = 0;
	int32 RotationIndex = 0;
	double LastFlushTime = 0.0;

	FTSTicker::FDelegateHandle TickerHandle;
};

/**
 * Blueprint/Subsystem-фасад над FSaoLogSystem для удобного доступа из игрового кода и UMG.
 */
UCLASS()
class SAO_VR_API USaoLogManager : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable, Category = "SAO|Logging")
	void FlushLogs();

	UFUNCTION(BlueprintCallable, Category = "SAO|Logging")
	void ForceLogRotation();

	UFUNCTION(BlueprintCallable, Category = "SAO|Logging")
	FString GetLogStatusReport() const;

	UFUNCTION(BlueprintCallable, Category = "SAO|Logging")
	void SetGlobalRateLimit(int32 MaxFileBytesPerSec, int32 MaxFileMsgPerSec, int32 MaxGameBytesPerSec = -1);
};
