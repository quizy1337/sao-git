// Copyright quizy. Все права зарезервированы.

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "PlaytestRig.h"


// ---------------------------------------------------------------------------
// Это замороженный контракт между слоями плагина: все три .cpp (XR, Input,
// Scenario) работают только с этими структурами и с публичным API из
// PlaytestRig.h. Не добавлять поля без правки PlaytestRig.h / всех слоев.
// ---------------------------------------------------------------------------

/** Тип шага сценария. */
enum class EPlaytestRigStepKind : uint8
{
	Note = 0,   // комментарий в сценарии, всегда проход
	Head,       // head: loc/rot — поза головы, мгновенно
	Hand,       // hand: side/loc/rot — поза кисти, мгновенно
	HandTo,     // handto: side/loc/rot/dur — плавно перевести кисть за dur сек
	Axis,       // axis: key/value — ось держится и шётся каждый кадр
	Key,        // key: key/down — цифровая клавиша
	Exec,       // exec: text — консольная команда в игре
	Expect,     // expect: text/regex + grace — ожидание по логу
	Shot,       // shot: text — скриншот
};

struct FPlaytestRigStep
{
	double At = 0.0;
	EPlaytestRigStepKind Kind = EPlaytestRigStepKind::Note;

	// поза (голова/кисть)
	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	EPlaytestRigSide Side = EPlaytestRigSide::Right;

	// ввод
	FName Key;
	float Value = 0.0f;
	bool bDown = true;

	// анимость
	double Duration = 0.0;    // handto / pulse
	double Grace = 0.75;      // ожидание по логу: сколько сек подождать

	// текст
	FString Text;             // exec-команда, regex ожидания, имя скриншота

	// состояние выполнения
	bool bStarted = false;
	bool bFinished = false;
	double StartClock = 0.0;
	FVector FromLocation = FVector::ZeroVector;
	FRotator FromRotation = FRotator::ZeroRotator;
	float FromValue = 0.0f;
	FString Result = TEXT("pending");   // ok / fail / passed / not-found
	FString Detail;
};

struct FPlaytestRigRun
{
	FString Name;
	FString Path;
	TArray<FPlaytestRigStep> Steps;

	double Clock = 0.0;
	double EndClock = 0.0;
	int64 LogCursor = 0;      // с какого монотонного номера строки (LogTotal) читать ожидания

	bool bActive = false;
	bool bFailed = false;
	int32 StepsRun = 0;
	int32 StepsFailed = 0;
	FString ReportPath;
};

struct FPlaytestRigPulse
{
	FName Key;
	double Remaining = 0.0;
};

struct FPlaytestRigState
{
	// ------------------------------------------------------------- настройки
	bool bEnabled = false;
	bool bXREnabled = false;
	FString ScenarioOnStart;      // из флага -PlaytestScenario=<Имя> (ini-ключа нет)
	float TimeScale = 1.0f;

	// Часы рига: время, накапливаемое только в Tick и сбрасываемое ResetAll.
	// FPlatformTime для тремора/дрейфа не годится: он привязан к моменту запуска
	// процесса, поэтому один и тот же сценарий давал разные позы от прогона к
	// прогону. RigTime начинается с нуля на каждый Reset, но её шаг — кадр
	// (DeltaTime), поэтому фаза тремора зависит от частоты кадров: при одном и
	// том же ходе и seed прогон повторяется, при другом FPS — расходится.
	double RigTime = 0.0;

	// ------------------------------------------------------------- позы (tracking space, см)
	FVector HeadLocation = FVector(0.0f, 0.0f, 160.0f);
	FRotator HeadRotation = FRotator::ZeroRotator;

	FVector HandLocation[2] =
	{
		FVector(28.0f, -18.0f, 115.0f),
		FVector(28.0f, 18.0f, 115.0f),
	};
	FRotator HandRotation[2] =
	{
		FRotator(-35.0f, 0.0f, 0.0f),
		FRotator(-35.0f, 0.0f, 0.0f),
	};
	bool bHandTracked[2] = { true, true };

	// ------------------------------------------------------------- ввод
	TMap<FName, float> Axes;          // удерживаемые оси (OculusTouch/Gamepad/MouseX...)
	TMap<FName, bool> Keys;           // цифровые клавиши
	TMap<FName, bool> KeysSent;       // что уже отправили в PlayerInput
	TArray<FPlaytestRigPulse> Pulses;

	// ------------------------------------------------------------- прогон
	FPlaytestRigRun Run;
	FString LastReportPath;

	/** Автозапуск из -PlaytestScenario уже пробовали в этом мире (сбрасывается при выходе из PIE). */
	bool bAutoStartDone = false;

	// ------------------------------------------------------------- человечность
	//
	// Живой игрок не держит позу идеально: у него физиологический тремор 8–12 Гц
	// амплитудой 0.2–0.8 см, голова покачивается слабее, а поза медленно уплывает.
	// Это часть ПЛАГИНА, а не тестов: искажение применяется в XR-слое при выдаче
	// позы, поэтому любой сценарий и любой скрипт видит «живого» игрока.
	bool bHumanTremor = true;
	float TremorCm = 0.35f;        // амплитуда дрожания кисти
	float TremorHz = 9.5f;         // частота тремора (физиологический диапазон)
	float HeadTremorCm = 0.15f;    // голова дрожит слабее
	float DriftCmPerSec = 0.25f;   // медленный увод позы (поза не «прибита»)
	int32 TremorSeed = 1337;       // зерно: с одним seed повторы прогона воспроизводимы

	// ------------------------------------------------------------- хаптика
	//
	// Заполняет модуль PlaytestRigHaptics: он перехватывает вибрацию контроллеров
	// (IInputDevice::SetChannelValues) и складывает сюда, чтобы скрипт мог её
	// проверить («нажал кнопку — мотор отозвался»).
	int32 HapticCount = 0;
	float LastHapticAmplitude = 0.0f;
	FString LastHapticSide = TEXT("none");
	double LastHapticTime = 0.0;

	// ------------------------------------------------------ playtest-скрипты
	//
	// Скрипт запускается из MCP (инструмент RunScript): плагин ставит путь здесь,
	// тикер вызывает Python-раннер playtest_runner.begin(). Скрипт играет в
	// отдельном потоке, команды идут по кадрам, а итог он возвращает сюда же
	// через PlaytestRigLibrary.set_script_result().
	FString ScriptPath;
	FString ScriptStatus = TEXT("idle");   // idle | starting | running | passed | failed
	FString ScriptReport;
	double ScriptStartedAt = 0.0;
	bool bScriptKickoffPending = false;

	// ------------------------------------------------------------- журнал
	TArray<FString> LogLines;
	int64 LogTotal = 0;               // сколько всего строк прошло через приёмник (не сбрасывается при обрезке)
	mutable FCriticalSection LogLock;

	// ------------------------------------------------------------- tik
	double Time = 0.0;
};
