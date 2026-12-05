// Copyright quizy. Все права зарезервированы.

#include "PlaytestRig.h"

#include "PlaytestRigState.h"
#include "Input/PlaytestRigInput.h"
#include "Scenario/PlaytestRigScenario.h"
#include "XR/PlaytestRigXR.h"

#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY(LogPlaytestRig);

namespace
{
	void ReleaseAndClearInput(FPlaytestRigState& State)
	{
		// Перед очисткой состояния отпускаем всё, что реально зажато в UPlayerInput:
		// без этого клавиша или ButtonAxis (Grip/Trigger) оставались в Pressed, и новый
		// сценарий начинался «с зажатой кнопкой». Единственный механизм на все сбросы.
		PlaytestRigInput::ReleaseAll(State);

		State.Axes.Reset();
		State.Keys.Reset();
		State.KeysSent.Reset();
		State.Pulses.Reset();
	}
}

FPlaytestRig& FPlaytestRig::Get()
{
	// Единственный экземпляр на процесс: плагину не нужен UObject-контейнер,
	// а тик и консольные команды должны видеть одно и то же состояние.
	static FPlaytestRig Instance;
	return Instance;
}

FPlaytestRig::FPlaytestRig()
	: StatePtr(MakeUnique<FPlaytestRigState>())
{
}

FPlaytestRig::~FPlaytestRig() = default;

void FPlaytestRig::Initialize()
{
	FPlaytestRigState& S = *StatePtr;

	// XR-слой регистрирует свои modular features ДО того, как движок выберет
	// HMD-модуль в FEngineLoop::PreInitHMDDevice(). Модуль плагина грузится на
	// PostConfigInit — раньше этого места.
	PlaytestRigXR::RegisterFeatures();

	// Журнал лога нужен сценарному слою для шагов "expect".
	PlaytestRigScenario::InstallLogCapture(S);

	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: initialized (enabled=%s, xr=%s, scenario='%s')"),
		S.bEnabled ? TEXT("yes") : TEXT("no"),
		S.bXREnabled ? TEXT("yes") : TEXT("no"),
		*S.ScenarioOnStart);

	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: %s"), *PlaytestRigXR::Describe());
}

void FPlaytestRig::Shutdown()
{
	FPlaytestRigState& S = *StatePtr;

	if (S.Run.bActive)
	{
		PlaytestRigScenario::Stop(S);
	}

	PlaytestRigScenario::RemoveLogCapture();
	PlaytestRigXR::UnregisterFeatures();
}

void FPlaytestRig::Tick(float DeltaTime)
{
	FPlaytestRigState& S = *StatePtr;
	if (!S.bEnabled)
	{
		return;
	}

	S.Time += DeltaTime;
	// Часы рига — единственный источник времени тремора/дрифта. Накапливаются
	// только здесь, по кадрам, поэтому не зависят от момента старта процесса.
	S.RigTime += static_cast<double>(DeltaTime);

	// Диагностика живого тика: раз в секунду видно, что плагин действительно
	// получает кадры и с каким dt. Без этой строки «сценарий не идёт» не отличить
	// от «тикер не тикает» — именно так и потерялся первый прогон.
	// Verbose: в обычной работе молчит, включается `log LogPlaytestRig Verbose`.
	static double NextHeartbeat = 0.0;
	if (S.Time >= NextHeartbeat)
	{
		NextHeartbeat = S.Time + 1.0;
		UE_LOG(LogPlaytestRig, Verbose, TEXT("PlaytestRig: tick t=%.2f dt=%.4f scenario='%s' clock=%.2f active=%s"),
			S.Time, DeltaTime, *S.Run.Name, S.Run.Clock, S.Run.bActive ? TEXT("yes") : TEXT("no"));
	}

	// Автозапуск сценария из -PlaytestScenario/ini ждёт первого кадра, в котором
	// уже есть игровой мир: до этого нет ни PlayerInput, ни мира для exec.
	// Флаг сбрасывается, когда мир исчез (конец PIE), — так следующий прогон
	// в редакторе снова стартует автоматически.
	if (PlaytestRigInput::ResolveWorld() == nullptr)
	{
		S.bAutoStartDone = false;
	}
	else if (!S.ScenarioOnStart.IsEmpty() && !S.Run.bActive && !S.bAutoStartDone)
	{
		S.bAutoStartDone = true;
		FString Error;
		if (!RunScenario(S.ScenarioOnStart, Error))
		{
			UE_LOG(LogPlaytestRig, Error, TEXT("PlaytestRig: autostart scenario '%s' failed: %s"),
				*S.ScenarioOnStart, *Error);
		}
	}

	// Порядок важен: сначала сценарный слой выставляет позы/оси текущего кадра,
	// потом инжектор отправляет их в PlayerInput — иначе ввод всегда отстаёт на кадр.
	PlaytestRigScenario::Tick(S, DeltaTime);
	PlaytestRigInput::Push(S, DeltaTime);
}

FPlaytestRigState& FPlaytestRig::GetState()
{
	return *StatePtr;
}

const FPlaytestRigState& FPlaytestRig::GetState() const
{
	return *StatePtr;
}

bool FPlaytestRig::IsEnabled() const
{
	return StatePtr->bEnabled;
}

bool FPlaytestRig::IsXREnabled() const
{
	return StatePtr->bXREnabled;
}

void FPlaytestRig::SetHead(const FVector& Location, const FRotator& Rotation)
{
	StatePtr->HeadLocation = Location;
	StatePtr->HeadRotation = Rotation;
}

void FPlaytestRig::SetHand(EPlaytestRigSide Side, const FVector& Location, const FRotator& Rotation)
{
	const int32 Index = (Side == EPlaytestRigSide::Left) ? 0 : 1;
	StatePtr->HandLocation[Index] = Location;
	StatePtr->HandRotation[Index] = Rotation;
}

void FPlaytestRig::SetHandTracked(EPlaytestRigSide Side, bool bTracked)
{
	const int32 Index = (Side == EPlaytestRigSide::Left) ? 0 : 1;
	StatePtr->bHandTracked[Index] = bTracked;
}

void FPlaytestRig::GetHead(FVector& OutLocation, FRotator& OutRotation) const
{
	OutLocation = StatePtr->HeadLocation;
	OutRotation = StatePtr->HeadRotation;
}

bool FPlaytestRig::GetHand(EPlaytestRigSide Side, FVector& OutLocation, FRotator& OutRotation) const
{
	const int32 Index = (Side == EPlaytestRigSide::Left) ? 0 : 1;
	OutLocation = StatePtr->HandLocation[Index];
	OutRotation = StatePtr->HandRotation[Index];
	return StatePtr->bHandTracked[Index];
}

bool FPlaytestRig::IsHandTracked(EPlaytestRigSide Side) const
{
	return StatePtr->bHandTracked[(Side == EPlaytestRigSide::Left) ? 0 : 1];
}

void FPlaytestRig::SetAxis(FName Key, float Value)
{
	if (Key.IsNone())
	{
		return;
	}
	StatePtr->Axes.FindOrAdd(Key) = Value;
}

void FPlaytestRig::ClearAxis(FName Key)
{
	// Не удаляем из карты: ноль нужно ещё раз отправить, иначе в PlayerInput
	// останется последнее значение и стик «залипнет».
	if (float* Value = StatePtr->Axes.Find(Key))
	{
		*Value = 0.0f;
	}
}

void FPlaytestRig::SetKey(FName Key, bool bDown)
{
	if (Key.IsNone())
	{
		return;
	}
	StatePtr->Keys.FindOrAdd(Key) = bDown;
}

void FPlaytestRig::PulseKey(FName Key, float Duration)
{
	SetKey(Key, true);

	FPlaytestRigPulse Pulse;
	Pulse.Key = Key;
	Pulse.Remaining = FMath::Max(0.0, static_cast<double>(Duration));
	StatePtr->Pulses.Add(Pulse);
}

bool FPlaytestRig::RunScenario(const FString& NameOrPath, FString& OutError)
{
	OutError.Reset();

	FPlaytestRigState& S = *StatePtr;
	if (S.Run.bActive)
	{
		OutError = TEXT("другой сценарий уже идёт");
		return false;
	}

	if (!PlaytestRigScenario::LoadRun(S, NameOrPath, OutError))
	{
		return false;
	}

	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: scenario '%s' started (%d steps, %.2f s)"),
		*S.Run.Name, S.Run.Steps.Num(), S.Run.EndClock);
	return true;
}

void FPlaytestRig::StopScenario()
{
	FPlaytestRigState& S = *StatePtr;

	PlaytestRigScenario::Stop(S);
	ReleaseAndClearInput(S);
}

bool FPlaytestRig::IsScenarioRunning() const
{
	return StatePtr->Run.bActive;
}

FString FPlaytestRig::GetLastReportPath() const
{
	return StatePtr->LastReportPath;
}

void FPlaytestRig::TakeScreenshot(const FString& Name)
{
	PlaytestRigInput::TakeScreenshot(Name);
}

bool FPlaytestRig::IsHumanTremorEnabled() const
{
	return StatePtr->bHumanTremor && StatePtr->TremorCm > 0.0f;
}

void FPlaytestRig::SetHumanTremor(bool bEnabled)
{
	StatePtr->bHumanTremor = bEnabled;
	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: human tremor %s (amp=%.2f cm, %.1f Hz, drift=%.2f cm/s)"),
		bEnabled ? TEXT("on") : TEXT("off"),
		StatePtr->TremorCm, StatePtr->TremorHz, StatePtr->DriftCmPerSec);
}

FVector FPlaytestRig::GetTremorOffset(double Time, float AmplitudeCm) const
{
	const FPlaytestRigState& S = *StatePtr;
	if (!S.bHumanTremor || AmplitudeCm <= 0.0f)
	{
		return FVector::ZeroVector;
	}

	// Время — часы рига (накопленное в Tick и сбрасываемое Playtest.Reset), а не
	// FPlatformTime: иначе поза зависела бы от момента запуска процесса. Seed
	// сдвигает фазу всего рисунка дрожания (X, Y, Z вместе) — разные seed дают
	// разные, но устойчивые прогоны; разводят оси уже множители частот ниже.
	// Физиологический тремор — не белый шум, а несколько близких частот: 8–12 Гц
	// у кисти, слабее у головы. Сумма двух синусов + слабый джиттер даёт
	// движение, которое не выглядит ни «идеальным», ни «случайным».
	const double SeededTime = Time + 0.001 * static_cast<double>(S.TremorSeed % 1000);
	const double Phase = 2.0 * UE_DOUBLE_PI * static_cast<double>(S.TremorHz) * SeededTime;

	const double X = FMath::Sin(Phase) * 0.6 + FMath::Sin(Phase * 1.27 + 1.1) * 0.4;
	const double Y = FMath::Sin(Phase * 0.94 + 2.0) * 0.55 + FMath::Sin(Phase * 1.41 + 0.4) * 0.45;
	const double Z = FMath::Sin(Phase * 0.71 + 2.9) * 0.5;

	// Медленный увод: поза «уплывает» на единицы миллиметров за секунды.
	const double Drift = static_cast<double>(S.DriftCmPerSec) * SeededTime;

	return FVector(
		static_cast<float>(X * AmplitudeCm + FMath::Sin(Drift * 0.7) * 0.3 * AmplitudeCm),
		static_cast<float>(Y * AmplitudeCm + FMath::Cos(Drift * 0.5) * 0.3 * AmplitudeCm),
		static_cast<float>(Z * AmplitudeCm));
}

void FPlaytestRig::RecordHaptic(const FString& Side, float Amplitude)
{
	FPlaytestRigState& S = *StatePtr;

	++S.HapticCount;
	S.LastHapticAmplitude = Amplitude;
	S.LastHapticSide = Side;
	S.LastHapticTime = FPlatformTime::Seconds();

	UE_LOG(LogPlaytestRig, Log,
		TEXT("PlaytestRig: haptic side=%s amplitude=%.2f total=%d"),
		*Side, Amplitude, S.HapticCount);
}

void FPlaytestRig::StartScript(const FString& Path)
{
	FPlaytestRigState& S = *StatePtr;

	// Блокируем только реально идущий скрипт: «starting» мог застрять, если прошлый
	// запуск упал до старта — тогда новый запуск должен быть возможен.
	if (S.ScriptStatus == TEXT("running"))
	{
		UE_LOG(LogPlaytestRig, Warning, TEXT("PlaytestRig: скрипт уже идёт (%s), новый не ставлю"), *S.ScriptPath);
		return;
	}

	S.ScriptPath = Path;
	S.ScriptStatus = TEXT("starting");
	S.ScriptReport.Empty();
	S.ScriptStartedAt = FPlatformTime::Seconds();
	S.bScriptKickoffPending = true;

	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: script queued: %s"), *Path);
}

bool FPlaytestRig::TakeScriptKickoff(FString& OutPath)
{
	FPlaytestRigState& S = *StatePtr;
	if (!S.bScriptKickoffPending)
	{
		return false;
	}

	S.bScriptKickoffPending = false;
	OutPath = S.ScriptPath;
	return true;
}

void FPlaytestRig::StopScript()
{
	FPlaytestRigState& S = *StatePtr;
	S.ScriptStatus = TEXT("idle");
	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: script stopped"));
}

void FPlaytestRig::SetScriptResult(bool bPassed, const FString& Report)
{
	FPlaytestRigState& S = *StatePtr;
	S.ScriptStatus = bPassed ? TEXT("passed") : TEXT("failed");
	S.ScriptReport = Report;

	const double Elapsed = (S.ScriptStartedAt > 0.0) ? (FPlatformTime::Seconds() - S.ScriptStartedAt) : 0.0;
	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: script %s (%.1f s)"),
		bPassed ? TEXT("PASS") : TEXT("FAIL"), Elapsed);
}

FString FPlaytestRig::GetScriptStatusLine() const
{
	const FPlaytestRigState& S = *StatePtr;

	FString Line = FString::Printf(TEXT("script: %s  path=%s"), *S.ScriptStatus, *S.ScriptPath);
	if (!S.ScriptReport.IsEmpty())
	{
		Line += TEXT("\n") + S.ScriptReport;
	}
	return Line;
}

FPlaytestRigState* FPlaytestRig::GetMutableState()
{
	return StatePtr.Get();
}

void FPlaytestRig::ResetAll()
{
	FPlaytestRigState& S = *StatePtr;

	StopScenario();

	S.HeadLocation = FVector(0.0f, 0.0f, 160.0f);
	S.HeadRotation = FRotator::ZeroRotator;
	S.HandLocation[0] = FVector(28.0f, -18.0f, 115.0f);
	S.HandLocation[1] = FVector(28.0f, 18.0f, 115.0f);
	S.HandRotation[0] = FRotator(-35.0f, 0.0f, 0.0f);
	S.HandRotation[1] = FRotator(-35.0f, 0.0f, 0.0f);
	S.bHandTracked[0] = true;
	S.bHandTracked[1] = true;

	// Часы рига — часть состояния прогона, а не процесса: тремор/дрейф считаются
	// от RigTime, и без сброса второй прогон в том же процессе начинался бы с
	// ненулевого времени (другая фаза дрожания при том же seed). Проверено
	// Playtest.Reset в сценарии reset_release.
	S.RigTime = 0.0;

	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: state reset"));
}

bool FPlaytestRig::ExecConsoleCommand(const FString& Command)
{
	UWorld* World = PlaytestRigInput::ResolveWorld();
	if (World == nullptr || GEngine == nullptr)
	{
		UE_LOG(LogPlaytestRig, Warning, TEXT("PlaytestRig: exec '%s' — игрового мира нет"), *Command);
		return false;
	}

	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: exec '%s'"), *Command);

	// Сначала цепочка игрока: UFUNCTION(Exec) на пешке/контроллере (SaoMenuStatus,
	// SaoTarget.* и т.п.) живут только в ней, GEngine->Exec их не находит и молча
	// возвращает false — из-за этого шаг exec в первых прогонах «падал».
	// Цепочка: UPlayer::ProcessConsoleExec (Player.cpp:125-153) перебирает PlayerInput,
	// пешку, HUD, GameMode, CheatManager, GameState и CameraManager.
	APlayerController* PlayerController = World->GetFirstPlayerController();
	ULocalPlayer* LocalPlayer = (PlayerController != nullptr) ? PlayerController->GetLocalPlayer() : nullptr;
	APawn* Pawn = (PlayerController != nullptr) ? PlayerController->GetPawnOrSpectator() : nullptr;

	// 1) Цепочка игрока: PlayerInput → пешка → HUD → GameMode → CheatManager → GameState
	// (UPlayer::ProcessConsoleExec, Player.cpp:125-153). Именно она обрабатывает
	// UFUNCTION(Exec) на пешке — GEngine->Exec такие функции не видит.
	if (LocalPlayer != nullptr && LocalPlayer->ProcessConsoleExec(*Command, *GLog, nullptr))
	{
		return true;
	}

	// 2) Прямой вызов на пешке: в -game цепочка UPlayer иногда не собрана (нет
	// ExecActor), а пешка есть. Дублируем её последний шаг явно.
	if (Pawn != nullptr && Pawn->ProcessConsoleExec(*Command, *GLog, Pawn))
	{
		return true;
	}

	// 3) Движковые и зарегистрированные консольные команды (Playtest.*, stat...).
	if (GEngine->Exec(World, *Command))
	{
		return true;
	}

	UE_LOG(LogPlaytestRig, Warning,
		TEXT("PlaytestRig: exec '%s' не выполнен (PC=%s, LocalPlayer=%s, Pawn=%s)"),
		*Command,
		PlayerController ? TEXT("yes") : TEXT("no"),
		LocalPlayer ? TEXT("yes") : TEXT("no"),
		Pawn ? *Pawn->GetClass()->GetName() : TEXT("no"));

	return false;
}

FString FPlaytestRig::Status() const
{
	const FPlaytestRigState& S = *StatePtr;

	FString Out;
	Out += FString::Printf(TEXT("PlaytestRig: %s, XR=%s, t=%.2f s\n"),
		S.bEnabled ? TEXT("enabled") : TEXT("disabled"),
		S.bXREnabled ? TEXT("on") : TEXT("off"),
		S.Time);

	const FRotator& HeadRot = S.HeadRotation;
	Out += FString::Printf(TEXT("  head: loc=(%.1f, %.1f, %.1f) rot=(%.1f, %.1f, %.1f)\n"),
		S.HeadLocation.X, S.HeadLocation.Y, S.HeadLocation.Z,
		HeadRot.Pitch, HeadRot.Yaw, HeadRot.Roll);

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const TCHAR* SideName = (Index == 0) ? TEXT("L") : TEXT("R");
		Out += FString::Printf(TEXT("  hand %s: loc=(%.1f, %.1f, %.1f) rot=(%.1f, %.1f, %.1f) tracked=%s\n"),
			SideName,
			S.HandLocation[Index].X, S.HandLocation[Index].Y, S.HandLocation[Index].Z,
			S.HandRotation[Index].Pitch, S.HandRotation[Index].Yaw, S.HandRotation[Index].Roll,
			S.bHandTracked[Index] ? TEXT("yes") : TEXT("no"));
	}

	Out += PlaytestRigInput::Describe(S);
	Out += TEXT("\n");

	if (S.Run.bActive)
	{
		Out += FString::Printf(TEXT("  scenario '%s': %.2f / %.2f s, steps=%d, failed=%d\n"),
			*S.Run.Name, S.Run.Clock, S.Run.EndClock, S.Run.StepsRun, S.Run.StepsFailed);
	}
	else
	{
		Out += TEXT("  scenario: idle\n");
	}

	if (!S.LastReportPath.IsEmpty())
	{
		Out += FString::Printf(TEXT("  last report: %s\n"), *S.LastReportPath);
	}

	return Out;
}
