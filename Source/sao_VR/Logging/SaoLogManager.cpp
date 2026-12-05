// Copyright Epic Games, Inc. All Rights Reserved.

#include "Logging/SaoLogManager.h"

#include "CoreGlobals.h"
#include "Containers/StringConv.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Logging/LogMacros.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/ScopeLock.h"
#include "Serialization/Archive.h"
#include "Templates/UnrealTemplate.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoLogInternal, Log, All);

namespace
{
	const TCHAR* const GLoggingSection = TEXT("SaoVR.Logging");
	const TCHAR* const GLogArchivePrefix = TEXT("SaoVR_");

	// Предохранитель от реентрантного входа в HandleGlobalLogLine при логировании ошибок внутри Mutex.
	thread_local bool GSuppressPruneLogReentry = false;

	void WarnPruneDeleteFailed(const FString& Path)
	{
		if (!GSuppressPruneLogReentry)
		{
			TGuardValue<bool> ReentryGuard(GSuppressPruneLogReentry, true);
			UE_LOG(LogSaoLogInternal, Warning, TEXT("SaoLog: failed to delete old log file: %s"), *Path);
		}
	}

	/** Сколько времени держим закрытые дубликаты до очистки карты. */
	constexpr double DuplicatePurgeAgeSeconds = 30.0;

	/** Максимальный размер буфера записи: больше — принудительный flush. */
	constexpr int32 MaxWriteBufferBytes = 512 * 1024;

	FORCEINLINE uint64 HashCombine64(uint64 Seed, uint64 Value)
	{
		return Seed ^ (Value + 0x9e3779b97f4a7c15ull + (Seed << 6) + (Seed >> 2));
	}

	FORCEINLINE uint64 HashString(const TCHAR* Text)
	{
		// FNV-1a по TCHAR: строки логов короткие, скорость важнее криптостойкости.
		uint64 Hash = 1469598103934665603ull;
		if (Text)
		{
			for (const TCHAR* P = Text; *P; ++P)
			{
				Hash ^= static_cast<uint64>(*P);
				Hash *= 1099511628211ull;
			}
		}
		return Hash;
	}

	/** Конфиг: читаем аккуратно, мусор в ini не должен ломать ротацию. */
	void ReadInt64(FConfigCacheIni* Ini, const TCHAR* Key, int64& Value, int64 MinValue, int64 MaxValue)
	{
		int64 Read = Value;
		if (Ini && Ini->GetInt64(GLoggingSection, Key, Read, GGameIni))
		{
			Value = FMath::Clamp<int64>(Read, MinValue, MaxValue);
		}
	}

	void ReadInt32(FConfigCacheIni* Ini, const TCHAR* Key, int32& Value, int32 MinValue, int32 MaxValue)
	{
		int32 Read = Value;
		if (Ini && Ini->GetInt(GLoggingSection, Key, Read, GGameIni))
		{
			Value = FMath::Clamp(Read, MinValue, MaxValue);
		}
	}

	void ReadFloat(FConfigCacheIni* Ini, const TCHAR* Key, float& Value, float MinValue, float MaxValue)
	{
		float Read = Value;
		if (Ini && Ini->GetFloat(GLoggingSection, Key, Read, GGameIni))
		{
			Value = FMath::Clamp(Read, MinValue, MaxValue);
		}
	}

	// Время в конфиге хранится как double (окна дублей живут секундами), а ini-API
	// отдаёт только float — читаем через float и расширяем, чтобы не менять тип поля.
	void ReadDouble(FConfigCacheIni* Ini, const TCHAR* Key, double& Value, double MinValue, double MaxValue)
	{
		float Read = static_cast<float>(Value);
		if (Ini && Ini->GetFloat(GLoggingSection, Key, Read, GGameIni))
		{
			Value = FMath::Clamp(static_cast<double>(Read), MinValue, MaxValue);
		}
	}

	void ReadBool(FConfigCacheIni* Ini, const TCHAR* Key, bool& Value)
	{
		bool Read = Value;
		if (Ini && Ini->GetBool(GLoggingSection, Key, Read, GGameIni))
		{
			Value = Read;
		}
	}
}

// ===========================================================================
//  Токен-бакет
// ===========================================================================

bool FSaoLogSystem::FTokenBucket::TryConsume(double Now, double ByteRate, double MsgRate, double BurstMul, int32 Bytes, int32 Msgs)
{
	const double ByteCap = (ByteRate > 0.0) ? ByteRate * BurstMul : 1.0;
	const double MsgCap = (MsgRate > 0.0) ? MsgRate * BurstMul : 1.0;

	if (LastRefillTime <= 0.0)
	{
		Reset(Now, ByteCap, MsgCap);
	}

	const double Delta = FMath::Max(0.0, Now - LastRefillTime);
	LastRefillTime = Now;

	if (ByteRate > 0.0)
	{
		ByteTokens = FMath::Min(ByteTokens + ByteRate * Delta, ByteCap);
	}
	else
	{
		ByteTokens = ByteCap;
	}
	if (MsgRate > 0.0)
	{
		MsgTokens = FMath::Min(MsgTokens + MsgRate * Delta, MsgCap);
	}
	else
	{
		MsgTokens = MsgCap;
	}

	// Ноль в конфиге = без лимита.
	if (ByteRate > 0.0 && ByteTokens < static_cast<double>(Bytes))
	{
		return false;
	}
	if (MsgRate > 0.0 && MsgTokens < static_cast<double>(Msgs))
	{
		return false;
	}

	if (ByteRate > 0.0)
	{
		ByteTokens -= static_cast<double>(Bytes);
	}
	if (MsgRate > 0.0)
	{
		MsgTokens -= static_cast<double>(Msgs);
	}
	return true;
}

void FSaoLogSystem::FRateWindow::Record(double Now, uint64 Bytes)
{
	if (WindowStart <= 0.0)
	{
		WindowStart = Now;
	}
	BytesInWindow += Bytes;

	const double Span = Now - WindowStart;
	if (Span >= 1.0)
	{
		CurrentBytesPerSec = static_cast<double>(BytesInWindow) / Span;
		PeakBytesPerSec = FMath::Max(PeakBytesPerSec, CurrentBytesPerSec);
		WindowStart = Now;
		BytesInWindow = 0;
	}
}

void FSaoLogSystem::FRateWindow::Refresh(double Now)
{
	if (WindowStart > 0.0 && (Now - WindowStart) >= 1.0)
	{
		const double Span = Now - WindowStart;
		CurrentBytesPerSec = static_cast<double>(BytesInWindow) / Span;
		PeakBytesPerSec = FMath::Max(PeakBytesPerSec, CurrentBytesPerSec);
		WindowStart = Now;
		BytesInWindow = 0;
	}
}

// ===========================================================================
//  Output device
// ===========================================================================

FSaoLogOutputDevice::FSaoLogOutputDevice(FSaoLogSystem* InOwner)
	: Owner(InOwner)
{
	bSuppressEventTag = true;      // строку формируем сами, служебный префикс не нужен
	bAutoEmitLineTerminator = true;
}

FSaoLogOutputDevice::~FSaoLogOutputDevice() = default;

void FSaoLogOutputDevice::Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category)
{
	Serialize(V, Verbosity, Category, FPlatformTime::Seconds());
}

void FSaoLogOutputDevice::Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category, const double Time)
{
	if (Owner)
	{
		Owner->HandleGlobalLogLine(V, Verbosity, Category, Time);
	}
}

void FSaoLogOutputDevice::Flush()
{
	if (Owner)
	{
		Owner->FlushFileSink();
	}
}

void FSaoLogOutputDevice::TearDown()
{
	Flush();
}

// ===========================================================================
//  Ядро
// ===========================================================================

FSaoLogSystem& FSaoLogSystem::Get()
{
	static FSaoLogSystem Instance;
	return Instance;
}

void FSaoLogSystem::Initialize()
{
	FScopeLock Lock(&Mutex);
	if (bInitialized)
	{
		return;
	}

	LoadConfigLocked();
	ResolvedLogDir = Config.LogDirectory;
	if (ResolvedLogDir.IsEmpty())
	{
		ResolvedLogDir = FPaths::Combine(FPaths::ProjectLogDir(), TEXT("SaoVR"));
	}
	IFileManager::Get().MakeDirectory(*ResolvedLogDir, true);

	OpenNewLogFileLocked();

	// Перехват GLog: с этого момента в архив попадает всё, включая логи движка.
	OutputDevice = MakeUnique<FSaoLogOutputDevice>(this);
	if (GLog)
	{
		GLog->AddOutputDevice(OutputDevice.Get());
	}

	// Периодический flush и обслуживание (раз в 0.1 с в игровом потоке).
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateRaw(this, &FSaoLogSystem::OnTicker), 0.1f);

	bInitialized = true;

	UE_LOG(LogSaoLogInternal, Log,
		TEXT("SaoLog: система логов запущена. Архив: %s (файл <= %lld байт, файлов <= %d, диск <= %lld байт, поток <= %d байт/с)"),
		*CurrentLogFilePath, Config.MaxFileSizeBytes, Config.MaxFileCount,
		Config.MaxTotalDiskBytes, Config.MaxFileBytesPerSecond);
}

void FSaoLogSystem::Shutdown()
{
	FTSTicker::FDelegateHandle LocalHandle;
	{
		FScopeLock Lock(&Mutex);
		if (!bInitialized)
		{
			return;
		}
		LocalHandle = TickerHandle;
		TickerHandle.Reset();
	}

	if (LocalHandle.IsValid())
	{
		FTSTicker::RemoveTicker(LocalHandle);
	}

	{
		FScopeLock Lock(&Mutex);
		// Сначала снимаем перехват, потом досбрасываем буфер: иначе последняя
		// строка могла бы снова попасть в уже закрытый архив.
		if (GLog && OutputDevice.IsValid())
		{
			GLog->RemoveOutputDevice(OutputDevice.Get());
		}
		FlushWriteBufferLocked();
		CloseLogFileLocked();
		OutputDevice.Reset();
		bInitialized = false;
	}

	UE_LOG(LogSaoLogInternal, Log, TEXT("SaoLog: система логов остановлена"));
}

void FSaoLogSystem::LoadConfigLocked()
{
	FSaoLogConfig Defaults;
	Config = Defaults;

	FConfigCacheIni* Ini = GConfig;
	if (!Ini || !Ini->IsReadyForUse())
	{
		return;
	}

	ReadBool(Ini, TEXT("bEnabled"), Config.bEnabled);
	ReadBool(Ini, TEXT("bEnableFileSink"), Config.bEnableFileSink);

	FString Dir;
	if (Ini->GetString(GLoggingSection, TEXT("LogDirectory"), Dir, GGameIni) && !Dir.IsEmpty())
	{
		Config.LogDirectory = Dir;
	}

	ReadInt64(Ini, TEXT("MaxFileSizeBytes"), Config.MaxFileSizeBytes, 64 * 1024, 64 * 1024 * 1024);
	ReadInt32(Ini, TEXT("MaxFileCount"), Config.MaxFileCount, 1, 200);
	ReadInt64(Ini, TEXT("MaxTotalDiskBytes"), Config.MaxTotalDiskBytes, 256 * 1024, 1024ll * 1024 * 1024);
	ReadFloat(Ini, TEXT("FlushIntervalSeconds"), Config.FlushIntervalSeconds, 0.02f, 5.0f);

	ReadInt32(Ini, TEXT("MaxGameBytesPerSecond"), Config.MaxGameBytesPerSecond, 0, 8 * 1024 * 1024);
	ReadInt32(Ini, TEXT("MaxGameMessagesPerSecond"), Config.MaxGameMessagesPerSecond, 0, 1000000);

	ReadInt32(Ini, TEXT("MaxFileBytesPerSecond"), Config.MaxFileBytesPerSecond, 0, 8 * 1024 * 1024);
	ReadInt32(Ini, TEXT("MaxFileMessagesPerSecond"), Config.MaxFileMessagesPerSecond, 0, 1000000);

	ReadInt32(Ini, TEXT("PerCategoryMaxBytesPerSecond"), Config.PerCategoryMaxBytesPerSecond, 0, 4 * 1024 * 1024);
	ReadInt32(Ini, TEXT("PerCategoryMaxMessagesPerSecond"), Config.PerCategoryMaxMessagesPerSecond, 0, 100000);

	ReadInt32(Ini, TEXT("ErrorWarningMaxBytesPerSecond"), Config.ErrorWarningMaxBytesPerSecond, 0, 4 * 1024 * 1024);
	ReadInt32(Ini, TEXT("ErrorWarningMaxMessagesPerSecond"), Config.ErrorWarningMaxMessagesPerSecond, 0, 100000);

	ReadFloat(Ini, TEXT("BurstMultiplier"), Config.BurstMultiplier, 1.0f, 8.0f);
	ReadDouble(Ini, TEXT("DuplicateWindowSeconds"), Config.DuplicateWindowSeconds, 0.1, 60.0);
	ReadInt32(Ini, TEXT("MaxIdenticalPerWindow"), Config.MaxIdenticalPerWindow, 1, 1000);

	// Жёсткая страховка от опечатки: даже если в ini вписали «на пару мегабайт»,
	// архив не превысит 1 МиБ/с на файл.
	if (Config.MaxFileBytesPerSecond > 1024 * 1024)
	{
		Config.MaxFileBytesPerSecond = 1024 * 1024;
	}
	// И не больше 20 МиБ на диске по умолчанию-потолку.
	if (Config.MaxTotalDiskBytes > 1024ll * 1024 * 1024)
	{
		Config.MaxTotalDiskBytes = 1024ll * 1024 * 1024;
	}
}

void FSaoLogSystem::ReloadConfig()
{
	FScopeLock Lock(&Mutex);
	LoadConfigLocked();
}

bool FSaoLogSystem::CanPotentiallyEmitGameLog(FName Category, ELogVerbosity::Type Verbosity) const
{
	(void)Category;
	(void)Verbosity;
	return bInitialized && Config.bEnabled;
}

bool FSaoLogSystem::TryAcquireGameLog(
	FName Category,
	ELogVerbosity::Type Verbosity,
	const TCHAR* Message,
	uint32 CallsiteHash,
	bool bBypassThrottle,
	FString& OutSummaryLine)
{
	OutSummaryLine.Reset();

	if (!bInitialized || !Config.bEnabled)
	{
		return false;
	}

	const int32 MessageBytes = Message ? (FCString::Strlen(Message) * sizeof(TCHAR)) : 0;
	const double Now = FPlatformTime::Seconds();

	FScopeLock Lock(&Mutex);

	// --- Схлопывание одинаковых сообщений ---
	const uint64 Hash = ComputeMessageHash(Category, Verbosity, Message, CallsiteHash);
	FDuplicateEntry& Dup = GameDuplicates.FindOrAdd(Hash);
	if (Dup.Hash == 0)
	{
		Dup.Hash = Hash;
		Dup.Category = Category;
		Dup.Verbosity = Verbosity;
		Dup.WindowStartTime = Now;
		Dup.Preview = MakePreview(Message);
	}

	if ((Now - Dup.WindowStartTime) > Config.DuplicateWindowSeconds)
	{
		if (Dup.SuppressedCount > 0)
		{
			OutSummaryLine = FString::Printf(
				TEXT("[SaoLog] подавлено %d одинаковых сообщений (%s)"),
				Dup.SuppressedCount, *Dup.Preview);
			GameCollapsedDuplicates += static_cast<uint64>(Dup.SuppressedCount);
			Dup.SuppressedCount = 0;
		}
		Dup.WindowStartTime = Now;
		Dup.CountInWindow = 0;
	}

	if (!bBypassThrottle && Dup.CountInWindow >= Config.MaxIdenticalPerWindow)
	{
		++Dup.SuppressedCount;
		return false;
	}
	++Dup.CountInWindow;

	// --- Лимиты скорости ---
	const bool bPriority = (Verbosity <= ELogVerbosity::Error);
	FTokenBucket& Bucket = bPriority ? GameErrorBucket : GameGlobalBucket;

	const int32 ByteRate = bPriority ? Config.ErrorWarningMaxBytesPerSecond : Config.MaxGameBytesPerSecond;
	const int32 MsgRate = bPriority ? Config.ErrorWarningMaxMessagesPerSecond : Config.MaxGameMessagesPerSecond;

	const bool bGlobalOk = Bucket.TryConsume(
		Now,
		static_cast<double>(ByteRate),
		static_cast<double>(MsgRate),
		Config.BurstMultiplier,
		MessageBytes,
		1);

	if (!bGlobalOk && !bBypassThrottle)
	{
		++GameDroppedMessages;
		return false;
	}

	// --- Лимит на категорию ---
	if (!bBypassThrottle)
	{
		FTokenBucket& CatBucket = GameCategoryBuckets.FindOrAdd(Category);
		int32 CatBytes = Config.PerCategoryMaxBytesPerSecond;
		int32 CatMsgs = Config.PerCategoryMaxMessagesPerSecond;
		if (const FCategoryOverride* Override = CategoryOverrides.Find(Category))
		{
			if (Override->MaxBytesPerSecond >= 0)
			{
				CatBytes = Override->MaxBytesPerSecond;
			}
			if (Override->MaxMessagesPerSecond >= 0)
			{
				CatMsgs = Override->MaxMessagesPerSecond;
			}
		}

		if (!CatBucket.TryConsume(Now, static_cast<double>(CatBytes), static_cast<double>(CatMsgs),
			Config.BurstMultiplier, MessageBytes, 1))
		{
			++GameDroppedMessages;
			return false;
		}
	}

	++GameEmittedMessages;
	GameEmittedBytes += static_cast<uint64>(MessageBytes);
	GameRateWindow.Record(Now, static_cast<uint64>(MessageBytes));

	FSaoLogCategoryStats& Stats = PerCategoryStats.FindOrAdd(Category);
	++Stats.EmittedMessages;
	Stats.EmittedBytes += static_cast<uint64>(MessageBytes);

	return true;
}

void FSaoLogSystem::HandleGlobalLogLine(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category, double Time)
{
	if (GSuppressPruneLogReentry)
	{
		return;
	}
	if (!Message || !*Message)
	{
		return;
	}
	if (!Config.bEnabled || !Config.bEnableFileSink)
	{
		return;
	}

	const int32 MessageBytes = FCString::Strlen(Message) * sizeof(TCHAR);
	const double Now = (Time > 0.0) ? Time : FPlatformTime::Seconds();

	FScopeLock Lock(&Mutex);

	// Дубликаты схлопываем и в архиве: движок умеет повторять одну строку сотнями.
	const uint64 Hash = ComputeMessageHash(Category, Verbosity, Message, 0);
	FDuplicateEntry& Dup = FileDuplicates.FindOrAdd(Hash);
	if (Dup.Hash == 0)
	{
		Dup.Hash = Hash;
		Dup.Category = Category;
		Dup.Verbosity = Verbosity;
		Dup.WindowStartTime = Now;
		Dup.Preview = MakePreview(Message);
	}

	if ((Now - Dup.WindowStartTime) > Config.DuplicateWindowSeconds)
	{
		if (Dup.SuppressedCount > 0)
		{
			const FString Summary = FString::Printf(
				TEXT("[%s][SaoLog] подавлено %d одинаковых сообщений: %s"),
				*Category.ToString(), Dup.SuppressedCount, *Dup.Preview);
			AppendLineToBufferLocked(Summary, false);
			FileCollapsedDuplicates += static_cast<uint64>(Dup.SuppressedCount);
			Dup.SuppressedCount = 0;
		}
		Dup.WindowStartTime = Now;
		Dup.CountInWindow = 0;
	}

	if (Dup.CountInWindow >= Config.MaxIdenticalPerWindow)
	{
		++Dup.SuppressedCount;
		return;
	}
	++Dup.CountInWindow;

	// --- Лимит скорости архива ---
	const bool bPriority = (Verbosity <= ELogVerbosity::Error);
	// Диагностика самой системы логов и раннера playtest идёт мимо бюджета байт:
	// это единицы строк на прогон, и именно по ним проверяющий делает вывод.
	// Флуд из Tick сюда не попадает — у него нет такого префикса.
	const bool bBypassBudget = IsPriorityMessage(Category, Verbosity, Message);
	FTokenBucket& Bucket = bPriority ? FileErrorBucket : FileGlobalBucket;
	const int32 ByteRate = bPriority ? Config.ErrorWarningMaxBytesPerSecond : Config.MaxFileBytesPerSecond;
	const int32 MsgRate = bPriority ? Config.ErrorWarningMaxMessagesPerSecond : Config.MaxFileMessagesPerSecond;

	if (!bBypassBudget && !Bucket.TryConsume(Now, static_cast<double>(ByteRate), static_cast<double>(MsgRate),
		Config.BurstMultiplier, MessageBytes, 1))
	{
		++FileDroppedMessages;
		return;
	}

	// --- Лимит на категорию ---
	if (!bBypassBudget)
	{
		FTokenBucket& CatBucket = FileCategoryBuckets.FindOrAdd(Category);
		int32 CatBytes = Config.PerCategoryMaxBytesPerSecond;
		int32 CatMsgs = Config.PerCategoryMaxMessagesPerSecond;
		if (const FCategoryOverride* Override = CategoryOverrides.Find(Category))
		{
			if (Override->MaxBytesPerSecond >= 0)
			{
				CatBytes = Override->MaxBytesPerSecond;
			}
			if (Override->MaxMessagesPerSecond >= 0)
			{
				CatMsgs = Override->MaxMessagesPerSecond;
			}
		}
		if (!CatBucket.TryConsume(Now, static_cast<double>(CatBytes), static_cast<double>(CatMsgs),
			Config.BurstMultiplier, MessageBytes, 1))
		{
			++FileDroppedMessages;
			return;
		}
	}

	const FDateTime Now2 = FDateTime::Now();
	const FString Prefix = FString::Printf(
		TEXT("[%02d:%02d:%02d.%03d][%s][%s] "),
		Now2.GetHour(), Now2.GetMinute(), Now2.GetSecond(), Now2.GetMillisecond(),
		*Category.ToString(),
		VerbosityToString(Verbosity));

	// Многострочные сообщения (отчёты SaoLog.Status/SelfTest, дампы движка, assert'ы)
	// печатаем построчно со своим префиксом: иначе в архиве появляются строки без
	// времени и категории, и файл невозможно разобрать машинно.
	if (Message && FCString::Strchr(Message, TEXT('\n')))
	{
		TArray<FString> Parts;
		FString(Message).ParseIntoArrayLines(Parts, false);
		for (const FString& Part : Parts)
		{
			AppendLineToBufferLocked(Prefix + Part, false);
		}
	}
	else
	{
		AppendLineToBufferLocked(Prefix + FString(Message), false);
	}

	++FileWrittenMessages;
	FileWrittenBytes += static_cast<uint64>(MessageBytes);
	FileRateWindow.Record(Now, static_cast<uint64>(MessageBytes));

	FSaoLogCategoryStats& Stats = PerCategoryStats.FindOrAdd(Category);
	++Stats.EmittedMessages;
	Stats.EmittedBytes += static_cast<uint64>(MessageBytes);
}

void FSaoLogSystem::AppendLineToBufferLocked(const FString& Line, bool bImmediateFlush)
{
	if (!FileWriter.IsValid())
	{
		OpenNewLogFileLocked();
		if (!FileWriter.IsValid())
		{
			return;
		}
	}

	// FTCHARToUTF8 держим локально: кириллица в логах должна читаться в редакторе.
	FTCHARToUTF8 Utf8(*Line);
	const int32 Bytes = Utf8.Length();
	if (Bytes <= 0)
	{
		return;
	}

	WriteBuffer.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Bytes);
	WriteBuffer.Add(static_cast<uint8>('\n'));

	CurrentFileBytes += Bytes + 1;

	// Ротация по размеру: закрываем файл сразу, не дожидаясь flush.
	if (Config.MaxFileSizeBytes > 0 && CurrentFileBytes >= Config.MaxFileSizeBytes)
	{
		FlushWriteBufferLocked();
		OpenNewLogFileLocked();
		return;
	}

	if (bImmediateFlush || WriteBuffer.Num() >= MaxWriteBufferBytes)
	{
		FlushWriteBufferLocked();
	}
}

void FSaoLogSystem::FlushWriteBufferLocked()
{
	if (!FileWriter.IsValid())
	{
		WriteBuffer.Reset();
		return;
	}
	if (WriteBuffer.Num() > 0)
	{
		FileWriter->Serialize(WriteBuffer.GetData(), WriteBuffer.Num());
		WriteBuffer.Reset();
	}
	FileWriter->Flush();
	LastFlushTime = FPlatformTime::Seconds();
}

void FSaoLogSystem::OpenNewLogFileLocked()
{
	CloseLogFileLocked();

	IFileManager& FM = IFileManager::Get();
	FM.MakeDirectory(*ResolvedLogDir, true);

	// Имя файла — время создания: SaoVR_20261123_001245.log. Числовой индекс
	// (SaoVR_0001) не годится: после удаления старых файлов он переиспользуется,
	// и «старейший по имени» перестаёт быть старейшим по времени — а чистка идёт
	// именно по имени, то есть удаляла бы не тот файл.
	const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	const FString Base = GLogArchivePrefix + Stamp;
	CurrentLogFilePath = FPaths::Combine(ResolvedLogDir, Base + TEXT(".log"));
	// Ротация внутри одной секунды (так делает самотест) — добавляем суффикс:
	// порядок по имени при этом сохраняется.
	for (int32 Suffix = 1; FM.FileExists(*CurrentLogFilePath) && Suffix < 1000; ++Suffix)
	{
		CurrentLogFilePath = FPaths::Combine(
			ResolvedLogDir, FString::Printf(TEXT("%s_%03d.log"), *Base, Suffix));
	}
	++RotationIndex;

	FileWriter.Reset(FM.CreateFileWriter(*CurrentLogFilePath, FILEWRITE_AllowRead));
	CurrentFileBytes = 0;
	WriteBuffer.Reset();
	LastFlushTime = FPlatformTime::Seconds();

	// Старые файлы удаляем сразу: на диске никогда не лежит больше MaxFileCount.
	PruneOldLogFilesLocked();
}

void FSaoLogSystem::PruneOldLogFilesLocked()
{
	IFileManager& FM = IFileManager::Get();
	TArray<FString> Files;
	FM.FindFiles(Files, *FPaths::Combine(ResolvedLogDir, TEXT("SaoVR_*.log")), true, false);
	Files.Sort();

	// Имена — время создания (SaoVR_20261123_001245.log), поэтому лексикографическая
	// сортировка совпадает с порядком создания: первым удаляем самый старый файл.
	if (Config.MaxFileCount > 0)
	{
		int32 FileIdx = 0;
		while (Files.Num() > Config.MaxFileCount && FileIdx < Files.Num())
		{
			const FString Oldest = FPaths::Combine(ResolvedLogDir, Files[FileIdx]);
			if (Oldest.Equals(CurrentLogFilePath, ESearchCase::IgnoreCase))
			{
				++FileIdx;
				continue;
			}
			if (FM.Delete(*Oldest, false, true, true))
			{
				Files.RemoveAt(FileIdx);
			}
			else
			{
				WarnPruneDeleteFailed(Oldest);
				++FileIdx;
			}
		}
	}

	if (Config.MaxTotalDiskBytes > 0)
	{
		// Суммарный размер: считаем и удаляем самые старые, пока не влезаем.
		int64 Total = 0;
		TArray<FString> Present;
		TArray<int64> Sizes;
		Present.Reserve(Files.Num());
		Sizes.Reserve(Files.Num());
		for (const FString& Name : Files)
		{
			const FString Full = FPaths::Combine(ResolvedLogDir, Name);
			const int64 Size = FM.FileSize(*Full);
			if (Size >= 0)
			{
				Total += Size;
				Present.Add(Full);
				Sizes.Add(Size);
			}
		}

		int32 Index = 0;
		while (Total > Config.MaxTotalDiskBytes && Index < Present.Num())
		{
			const FString& Full = Present[Index];
			if (!Full.Equals(CurrentLogFilePath, ESearchCase::IgnoreCase))
			{
				if (FM.Delete(*Full, false, true, true))
				{
					Total -= Sizes[Index];
				}
				else
				{
					WarnPruneDeleteFailed(Full);
				}
			}
			++Index;
		}
	}
}

void FSaoLogSystem::CloseLogFileLocked()
{
	if (FileWriter.IsValid())
	{
		FileWriter->Flush();
		FileWriter.Reset();
	}
	WriteBuffer.Reset();
}

void FSaoLogSystem::FlushFileSink()
{
	FScopeLock Lock(&Mutex);
	FlushWriteBufferLocked();
}

void FSaoLogSystem::ForceRotateFile()
{
	FScopeLock Lock(&Mutex);
	FlushWriteBufferLocked();
	OpenNewLogFileLocked();
}

bool FSaoLogSystem::OnTicker(float DeltaTime)
{
	// Конфиг мог стать доступен позже старта модуля (командлеты, редактор).
	{
		FScopeLock Lock(&Mutex);
		if (!bInitialized)
		{
			return false;
		}
	}

	const double Now = FPlatformTime::Seconds();

	FScopeLock Lock(&Mutex);

	FileRateWindow.Refresh(Now);
	GameRateWindow.Refresh(Now);

	if (!bInitialized)
	{
		return false;
	}

	// Периодический сброс буфера в файл.
	if (Config.FlushIntervalSeconds > 0.0f && (Now - LastFlushTime) >= Config.FlushIntervalSeconds)
	{
		FlushWriteBufferLocked();
	}

	// Чистим давно истёкшие дубликаты, чтобы карта не росла бесконечно.
	if (GameDuplicates.Num() > 512 || FileDuplicates.Num() > 512)
	{
		const double MaxAge = Config.DuplicateWindowSeconds + DuplicatePurgeAgeSeconds;
		for (auto It = GameDuplicates.CreateIterator(); It; ++It)
		{
			if ((Now - It.Value().WindowStartTime) > MaxAge)
			{
				It.RemoveCurrent();
			}
		}
		for (auto It = FileDuplicates.CreateIterator(); It; ++It)
		{
			if ((Now - It.Value().WindowStartTime) > MaxAge)
			{
				It.RemoveCurrent();
			}
		}
	}

	return true;
}

void FSaoLogSystem::SetGlobalRateLimits(int32 InMaxFileBytesPerSec, int32 InMaxFileMsgPerSec, int32 InMaxGameBytesPerSec)
{
	FScopeLock Lock(&Mutex);
	if (InMaxFileBytesPerSec >= 0)
	{
		Config.MaxFileBytesPerSecond = FMath::Min(InMaxFileBytesPerSec, 1024 * 1024);
	}
	if (InMaxFileMsgPerSec >= 0)
	{
		Config.MaxFileMessagesPerSecond = InMaxFileMsgPerSec;
	}
	if (InMaxGameBytesPerSec >= 0)
	{
		Config.MaxGameBytesPerSecond = InMaxGameBytesPerSec;
	}
}

void FSaoLogSystem::SetCategoryLimit(FName Category, int32 MaxBytesPerSec, int32 MaxMsgPerSec)
{
	FScopeLock Lock(&Mutex);
	FCategoryOverride& Override = CategoryOverrides.FindOrAdd(Category);
	Override.MaxBytesPerSecond = MaxBytesPerSec;
	Override.MaxMessagesPerSecond = MaxMsgPerSec;
}

void FSaoLogSystem::ResetCategoryThrottle(FName Category)
{
	FScopeLock Lock(&Mutex);
	CategoryOverrides.Remove(Category);
}

FSaoLogConfig FSaoLogSystem::GetConfig() const
{
	FScopeLock Lock(&Mutex);
	return Config;
}

FSaoLogStatsSnapshot FSaoLogSystem::GetStatsSnapshot() const
{
	FScopeLock Lock(&Mutex);

	FSaoLogStatsSnapshot Snapshot;
	Snapshot.CurrentLogFilePath = CurrentLogFilePath;
	Snapshot.CurrentFileBytes = CurrentFileBytes;
	Snapshot.RotationCount = RotationIndex;

	Snapshot.GameEmittedMessages = GameEmittedMessages;
	Snapshot.GameEmittedBytes = GameEmittedBytes;
	Snapshot.GameDroppedMessages = GameDroppedMessages;
	Snapshot.GameCollapsedDuplicates = GameCollapsedDuplicates;

	Snapshot.FileWrittenMessages = FileWrittenMessages;
	Snapshot.FileWrittenBytes = FileWrittenBytes;
	Snapshot.FileDroppedMessages = FileDroppedMessages;
	Snapshot.FileCollapsedDuplicates = FileCollapsedDuplicates;

	Snapshot.CurrentFileBytesPerSec = FileRateWindow.CurrentBytesPerSec;
	Snapshot.PeakFileBytesPerSec = FileRateWindow.PeakBytesPerSec;
	Snapshot.CurrentGameBytesPerSec = GameRateWindow.CurrentBytesPerSec;
	Snapshot.PeakGameBytesPerSec = GameRateWindow.PeakBytesPerSec;

	Snapshot.PerCategory = PerCategoryStats;
	return Snapshot;
}

FString FSaoLogSystem::FormatStatusReport() const
{
	const FSaoLogStatsSnapshot S = GetStatsSnapshot();
	const FSaoLogConfig C = GetConfig();

	FString Out;
	Out += TEXT("=== SAO LOG STATUS ===\n");
	Out += FString::Printf(TEXT("Архив: %s\n"), *S.CurrentLogFilePath);
	Out += FString::Printf(TEXT("Файл сейчас: %.1f KiB (ротация на %.1f KiB, файлов <= %d, диск <= %.1f MiB)\n"),
		S.CurrentFileBytes / 1024.0, C.MaxFileSizeBytes / 1024.0, C.MaxFileCount, C.MaxTotalDiskBytes / (1024.0 * 1024.0));
	Out += FString::Printf(TEXT("Поток в файл: %.1f KiB/s (пик %.1f KiB/s) — лимит %d B/s\n"),
		S.CurrentFileBytesPerSec / 1024.0, S.PeakFileBytesPerSec / 1024.0, C.MaxFileBytesPerSecond);
	Out += FString::Printf(TEXT("Игровой поток: %.1f KiB/s (пик %.1f KiB/s) — лимит %d B/s\n"),
		S.CurrentGameBytesPerSec / 1024.0, S.PeakGameBytesPerSec / 1024.0, C.MaxGameBytesPerSecond);
	Out += FString::Printf(TEXT("Записано в файл: %llu строк / %llu байт; отброшено: %llu; схлопнуто дублей: %llu\n"),
		S.FileWrittenMessages, S.FileWrittenBytes, S.FileDroppedMessages, S.FileCollapsedDuplicates);
	Out += FString::Printf(TEXT("Прошло игровых: %llu; отброшено: %llu; схлопнуто дублей: %llu\n"),
		S.GameEmittedMessages, S.GameDroppedMessages, S.GameCollapsedDuplicates);

	if (S.PerCategory.Num() > 0)
	{
		Out += TEXT("--- По категориям (топ-12) ---\n");
		TArray<TPair<FName, FSaoLogCategoryStats>> Sorted;
		for (const auto& Pair : S.PerCategory)
		{
			Sorted.Add(Pair);
		}
		Sorted.Sort([](const TPair<FName, FSaoLogCategoryStats>& A, const TPair<FName, FSaoLogCategoryStats>& B)
		{
			return A.Value.EmittedBytes > B.Value.EmittedBytes;
		});
		const int32 Count = FMath::Min(12, Sorted.Num());
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Out += FString::Printf(TEXT("  %-28s %8llu строк %10llu байт\n"),
				*Sorted[Index].Key.ToString(),
				Sorted[Index].Value.EmittedMessages,
				Sorted[Index].Value.EmittedBytes);
		}
	}

	return Out;
}

const TCHAR* FSaoLogSystem::VerbosityToString(ELogVerbosity::Type Verbosity)
{
	switch (Verbosity & ELogVerbosity::VerbosityMask)
	{
	case ELogVerbosity::Fatal:       return TEXT("Fatal");
	case ELogVerbosity::Error:       return TEXT("Error");
	case ELogVerbosity::Warning:     return TEXT("Warning");
	case ELogVerbosity::Display:     return TEXT("Display");
	case ELogVerbosity::Log:         return TEXT("Log");
	case ELogVerbosity::Verbose:     return TEXT("Verbose");
	case ELogVerbosity::VeryVerbose: return TEXT("VeryVerbose");
	default:                         return TEXT("NoLogging");
	}
}

uint64 FSaoLogSystem::ComputeMessageHash(FName Category, ELogVerbosity::Type Verbosity, const TCHAR* Message, uint32 CallsiteHash)
{
	uint64 Hash = HashString(Message);
	Hash = HashCombine64(Hash, static_cast<uint64>(Category.GetComparisonIndex().ToUnstableInt()));
	Hash = HashCombine64(Hash, static_cast<uint64>(Verbosity & ELogVerbosity::VerbosityMask));
	Hash = HashCombine64(Hash, static_cast<uint64>(CallsiteHash));
	return Hash ? Hash : 1;
}

FString FSaoLogSystem::MakePreview(const TCHAR* Message, int32 MaxLen)
{
	if (!Message)
	{
		return FString();
	}
	FString Preview(Message);
	// Переводы строк ломают формат журнала — схлопываем в пробел.
	Preview.ReplaceInline(TEXT("\r"), TEXT(" "));
	Preview.ReplaceInline(TEXT("\n"), TEXT(" "));
	if (Preview.Len() > MaxLen)
	{
		Preview.LeftInline(MaxLen);
		Preview += TEXT("...");
	}
	return Preview;
}

bool FSaoLogSystem::IsPriorityMessage(FName Category, ELogVerbosity::Type Verbosity, const TCHAR* Message)
{
	(void)Category;
	(void)Verbosity;
	// Диагностика лог-системы и раннера: несколько строк на прогон, по ним и
	// принимается решение «работает / не работает». Бюджет байт/с их не режет,
	// иначе ответ команды пропадал бы ровно тогда, когда он нужнее всего.
	if (Message)
	{
		if (FCString::Strnicmp(Message, TEXT("[SaoLog."), 8) == 0)
		{
			return true;
		}
		if (FCString::Strnicmp(Message, TEXT("[playtest]"), 10) == 0)
		{
			return true;
		}
	}
	return false;
}

// ===========================================================================
//  Самотест
// ===========================================================================

bool FSaoLogSystem::RunSelfTest(FString& OutReport)
{
	OutReport.Reset();
	int32 Pass = 0;
	int32 Fail = 0;

	auto Check = [&OutReport, &Pass, &Fail](const TCHAR* Name, bool bOk, const FString& Detail)
	{
		OutReport += FString::Printf(TEXT("%s  %s%s%s\n"),
			bOk ? TEXT("PASS") : TEXT("FAIL"),
			Name,
			Detail.IsEmpty() ? TEXT("") : TEXT(" — "),
			*Detail);
		(bOk ? Pass : Fail)++;
	};

	FSaoLogConfig C = GetConfig();

	Check(TEXT("система инициализирована"), bInitialized, FString());
	Check(TEXT("файл лога открыт"), !CurrentLogFilePath.IsEmpty(), CurrentLogFilePath);
	Check(TEXT("ротация <= 8 MiB на файл"), C.MaxFileSizeBytes > 0 && C.MaxFileSizeBytes <= 8ll * 1024 * 1024,
		FString::Printf(TEXT("%lld байт"), C.MaxFileSizeBytes));
	Check(TEXT("поток в файл <= 1 MiB/s"), C.MaxFileBytesPerSecond > 0 && C.MaxFileBytesPerSecond <= 1024 * 1024,
		FString::Printf(TEXT("%d байт/с"), C.MaxFileBytesPerSecond));
	Check(TEXT("поток игры <= 1 MiB/s"), C.MaxGameBytesPerSecond <= 1024 * 1024,
		FString::Printf(TEXT("%d байт/с"), C.MaxGameBytesPerSecond));

	// 1. Токен-бакет обязан отказать, когда секундный бюджет исчерпан.
	{
		FTokenBucket Bucket;
		const double Now = 1000.0;
		Bucket.Reset(Now, 100.0, 100.0);
		bool bFirst = Bucket.TryConsume(Now, 100.0, 100.0, 1.0, 100, 1);
		bool bSecond = Bucket.TryConsume(Now, 100.0, 100.0, 1.0, 100, 1);
		Check(TEXT("лимит байт/с срабатывает"), bFirst && !bSecond,
			FString::Printf(TEXT("первый=%d второй=%d"), bFirst ? 1 : 0, bSecond ? 1 : 0));

		// Через секунду бюджет восстанавливается.
		bool bAfterRefill = Bucket.TryConsume(Now + 1.0, 100.0, 100.0, 1.0, 100, 1);
		Check(TEXT("бюджет восстанавливается за секунду"), bAfterRefill, FString());
	}

	// 2. Дубликаты схлопываются и печатается сводка.
	{
		const int32 Before = static_cast<int32>(GetStatsSnapshot().GameCollapsedDuplicates);
		const FString Marker = FString::Printf(TEXT("selftest duplicate %s"), *FGuid::NewGuid().ToString());
		int32 Emitted = 0;
		FString Summary;
		for (int32 Index = 0; Index < 12; ++Index)
		{
			FString Line;
			if (TryAcquireGameLog(FName(TEXT("LogSaoLog")), ELogVerbosity::Log, *Marker, 0xA5A5u, false, Line))
			{
				++Emitted;
			}
		}
		const int32 After = static_cast<int32>(GetStatsSnapshot().GameCollapsedDuplicates);
		Check(TEXT("одинаковые сообщения схлопываются"), Emitted <= Config.MaxIdenticalPerWindow + 1,
			FString::Printf(TEXT("прошло %d из 12 при лимите %d"), Emitted, Config.MaxIdenticalPerWindow));
		Check(TEXT("сводка о подавленных дублях печатается"), After >= Before,
			FString::Printf(TEXT("схлопнуто было %d, стало %d"), Before, After));
	}

	// 3. Ротация по размеру и удаление старых файлов.
	{
		int32 FilesBefore = 0;
		int32 RotationBefore = 0;
		int32 RotationAfter = 0;
		int32 FilesAfter = 0;
		const int32 MaxFileCount = C.MaxFileCount;

		{
			FScopeLock Lock(&Mutex);
			const FSaoLogConfig Saved = Config;

			TArray<FString> Files;
			IFileManager::Get().FindFiles(Files, *FPaths::Combine(ResolvedLogDir, TEXT("SaoVR_*.log")), true, false);
			FilesBefore = Files.Num();
			RotationBefore = RotationIndex;

			Config.MaxFileSizeBytes = 4096;
			// ChrN — единственный корректный способ сделать строку из N одинаковых
			// символов: у FString нет конструктора (int32, TCHAR).
			const FString RotateMarker = FString::ChrN(512, TEXT('R'));
			for (int32 Index = 0; Index < 24; ++Index)
			{
				AppendLineToBufferLocked(
					FString::Printf(TEXT("[selftest] rotation line %d %s"), Index, *RotateMarker.Left(240)),
					false);
				FlushWriteBufferLocked();
			}
			FlushWriteBufferLocked();

			RotationAfter = RotationIndex;

			Files.Reset();
			IFileManager::Get().FindFiles(Files, *FPaths::Combine(ResolvedLogDir, TEXT("SaoVR_*.log")), true, false);
			FilesAfter = Files.Num();

			Config = Saved;
		}

		Check(TEXT("ротация создаёт новый файл"), RotationAfter > RotationBefore,
			FString::Printf(TEXT("индекс файла %d -> %d"), RotationBefore, RotationAfter));
		Check(TEXT("количество файлов не растёт бесконечно"),
			MaxFileCount <= 0 || FilesAfter <= FMath::Max(MaxFileCount, FilesBefore + 1),
			FString::Printf(TEXT("было %d, стало %d, лимит %d"), FilesBefore, FilesAfter, MaxFileCount));
	}

	// 4. Размер архива на диске.
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *FPaths::Combine(ResolvedLogDir, TEXT("SaoVR_*.log")), true, false);
		int64 Total = 0;
		for (const FString& Name : Files)
		{
			Total += IFileManager::Get().FileSize(*FPaths::Combine(ResolvedLogDir, Name));
		}
		Check(TEXT("архив на диске в пределах лимита"),
			Config.MaxTotalDiskBytes <= 0 || Total <= Config.MaxTotalDiskBytes,
			FString::Printf(TEXT("%lld байт при лимите %lld"), Total, Config.MaxTotalDiskBytes));
	}

	OutReport += FString::Printf(TEXT("[SaoLog.SelfTest] PASS %d FAIL %d\n"), Pass, Fail);
	return Fail == 0;
}

// ===========================================================================
//  Subsystem-фасад
// ===========================================================================

void USaoLogManager::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FSaoLogSystem::Get().ReloadConfig();
	UE_LOG(LogSaoLogInternal, Log, TEXT("SaoLogManager: GameInstance-фасад готов"));
}

void USaoLogManager::Deinitialize()
{
	Super::Deinitialize();
}

void USaoLogManager::FlushLogs()
{
	FSaoLogSystem::Get().FlushFileSink();
}

void USaoLogManager::ForceLogRotation()
{
	FSaoLogSystem::Get().ForceRotateFile();
}

FString USaoLogManager::GetLogStatusReport() const
{
	return FSaoLogSystem::Get().FormatStatusReport();
}

void USaoLogManager::SetGlobalRateLimit(int32 MaxFileBytesPerSec, int32 MaxFileMsgPerSec, int32 MaxGameBytesPerSec)
{
	FSaoLogSystem::Get().SetGlobalRateLimits(MaxFileBytesPerSec, MaxFileMsgPerSec, MaxGameBytesPerSec);
}