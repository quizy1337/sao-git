// Copyright quizy. Все права зарезервированы.

#include "PlaytestRig.h"

#include "PlaytestRigState.h"
#include "Scenario/PlaytestRigScenario.h"

#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
// PlayerInput.h нужен для IsValid(PC->PlayerInput.Get()): без полного типа
// UPlayerInput компилятор не может привести его к UObject* (C2664).
#include "GameFramework/PlayerInput.h"
#include "HAL/IConsoleManager.h"
#include "Modules/ModuleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#if PLAYTESTRIG_WITH_PYTHON
#include "IPythonScriptPlugin.h"
#endif

namespace
{
	bool ParseNumberArgs(const TArray<FString>& Args, int32 Offset, int32 Count, float* OutValues)
	{
		if (Args.Num() < Offset + Count)
		{
			return false;
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			OutValues[Index] = FCString::Atof(*Args[Offset + Index]);
		}
		return true;
	}

	EPlaytestRigSide ParseSide(const FString& Text)
	{
		return (Text.StartsWith(TEXT("l"), ESearchCase::IgnoreCase)) ? EPlaytestRigSide::Left : EPlaytestRigSide::Right;
	}

	// ---------------------------------------------------------------- команды

	void CmdStatus(const TArray<FString>& Args, UWorld* World)
	{
		// Логируем ПОСТРОЧНО: один UE_LOG с многострочным текстом доезжает до
		// сценарного приёмника лога только первой строкой, и шаг expect не может
		// проверить позы/оси. Построчный вывод делает каждое поле отдельной строкой,
		// доступной для проверки (см. FString::ParseIntoArrayLines,
		// UnrealString.h.inl:1770).
		const FString Text = FPlaytestRig::Get().Status();
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines, /*bCullEmpty*/ false);
		for (const FString& Line : Lines)
		{
			UE_LOG(LogPlaytestRig, Display, TEXT("%s"), *Line);
		}
	}

	void CmdHead(const TArray<FString>& Args, UWorld* World)
	{
		float Values[6];
		if (!ParseNumberArgs(Args, 0, 6, Values))
		{
			UE_LOG(LogPlaytestRig, Warning, TEXT("Playtest.Head x y z pitch yaw roll"));
			return;
		}
		FPlaytestRig::Get().SetHead(FVector(Values[0], Values[1], Values[2]), FRotator(Values[3], Values[4], Values[5]));
	}

	void CmdHand(const TArray<FString>& Args, UWorld* World)
	{
		float Values[6];
		if (Args.Num() < 7 || !ParseNumberArgs(Args, 1, 6, Values))
		{
			UE_LOG(LogPlaytestRig, Warning, TEXT("Playtest.Hand L|R x y z pitch yaw roll"));
			return;
		}
		FPlaytestRig::Get().SetHand(ParseSide(Args[0]), FVector(Values[0], Values[1], Values[2]), FRotator(Values[3], Values[4], Values[5]));
	}

	void CmdAxis(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(LogPlaytestRig, Warning, TEXT("Playtest.Axis <Key> [value]"));
			return;
		}
		const float Value = (Args.Num() >= 2) ? FCString::Atof(*Args[1]) : 1.0f;
		FPlaytestRig::Get().SetAxis(FName(*Args[0]), Value);
	}

	void CmdKey(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 2)
		{
			UE_LOG(LogPlaytestRig, Warning, TEXT("Playtest.Key <Key> down|up"));
			return;
		}
		FPlaytestRig::Get().SetKey(FName(*Args[0]), Args[1].StartsWith(TEXT("d"), ESearchCase::IgnoreCase));
	}

	void CmdPulse(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(LogPlaytestRig, Warning, TEXT("Playtest.Pulse <Key> [seconds]"));
			return;
		}
		const float Seconds = (Args.Num() >= 2) ? FCString::Atof(*Args[1]) : 0.1f;
		FPlaytestRig::Get().PulseKey(FName(*Args[0]), Seconds);
	}

	void CmdRun(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(LogPlaytestRig, Warning, TEXT("Playtest.Run <Name|path>"));
			return;
		}

		FString Error;
		if (!FPlaytestRig::Get().RunScenario(Args[0], Error))
		{
			UE_LOG(LogPlaytestRig, Error, TEXT("PlaytestRig: не удалось запустить '%s': %s"), *Args[0], *Error);
		}
	}

	void CmdStop(const TArray<FString>& Args, UWorld* World)
	{
		// StopScenario прерывает сценарий и освобождает удержанный синтетический ввод,
		// не сбрасывая позу головы/кистей.
		FPlaytestRig::Get().StopScenario();
	}

	void CmdShot(const TArray<FString>& Args, UWorld* World)
	{
		FPlaytestRig::Get().TakeScreenshot(Args.Num() >= 1 ? Args[0] : FString());
	}

	void CmdExec(const TArray<FString>& Args, UWorld* World)
	{
		const FString Command = FString::Join(Args, TEXT(" "));
		if (!Command.IsEmpty())
		{
			FPlaytestRig::Get().ExecConsoleCommand(Command);
		}
	}

	void CmdHuman(const TArray<FString>& Args, UWorld* World)
	{
		// Playtest.Human 0|1 — тремор и увод позы (физиология живого игрока).
		const bool bEnable = (Args.Num() >= 1) ? (FCString::Atoi(*Args[0]) != 0) : true;
		FPlaytestRig::Get().SetHumanTremor(bEnable);
	}

	void CmdHaptics(const TArray<FString>& Args, UWorld* World)
	{
		// Playtest.Haptics — сводка перехваченной вибрации контроллеров.
		const FPlaytestRigState& State = FPlaytestRig::Get().GetState();
		UE_LOG(LogPlaytestRig, Display,
			TEXT("PlaytestRig: haptics total=%d last_side=%s last_amplitude=%.2f"),
			State.HapticCount, *State.LastHapticSide, State.LastHapticAmplitude);
	}

	void CmdReset(const TArray<FString>& Args, UWorld* World)
	{
		// Один механизм сброса на все точки входа (команда и FPlaytestRig::ResetAll):
		// ResetAll сам останавливает сценарий, освобождает синтетический ввод в
		// PlayerInput (отпускает клавиши/ButtonAxis, оси в ноль) и только потом чистит
		// состояние. Дублировать порядок здесь нельзя — две копии уже расходились.
		FPlaytestRig::Get().ResetAll();
	}

	void CmdSelfTest(const TArray<FString>& Args, UWorld* World)
	{
		// Playtest.SelfTest — самопроверка рига БЕЗ игровых команд.
		//
		// Зачем: плагин переносимый, и в чужом проекте нет ни Sao*, ни известных
		// команд. «Риг не работает» должен диагностироваться самим ригом, а не
		// молчанием. Проверяем только собственные слои: включённость, XR, часы,
		// инжектор, сценарный слой. Каждая строка FAIL — точный диагноз.
		int32 Passed = 0;
		int32 Failed = 0;
		auto Check = [&Passed, &Failed](const TCHAR* Name, bool bOk, const FString& Detail)
		{
			const FString Line = Detail.IsEmpty()
				? FString(Name)
				: FString::Printf(TEXT("%s — %s"), Name, *Detail);
			UE_LOG(LogPlaytestRig, Display, TEXT("[PlaytestRig.SelfTest] %s  %s"),
				bOk ? TEXT("PASS") : TEXT("FAIL"), *Line);
			bOk ? ++Passed : ++Failed;
		};
		// SKIP — не совет и не вердикт: условие проверить нельзя в этом окружении
		// (например, команда вызвана до первого кадра).
		auto Skip = [](const TCHAR* Name, const FString& Reason)
		{
			UE_LOG(LogPlaytestRig, Display, TEXT("[PlaytestRig.SelfTest] SKIP  %s — %s"), Name, *Reason);
		};

		const FPlaytestRig& Rig = FPlaytestRig::Get();
		const FPlaytestRigState& State = Rig.GetState();

		// 1. Плагин включён и тикает.
		Check(TEXT("rig enabled"), Rig.IsEnabled(),
			Rig.IsEnabled() ? FString() : TEXT("ini [PlaytestRig] Enabled или флаг -Playtest"));

		// Первый кадр может не пройти к моменту -ExecCmds (команды выполняются сразу
		// после старта мира), поэтому t=0 — это SKIP, а не FAIL: иначе штатная
		// диагностика объявляла бы поломку там, где просто «ещё не тикали».
		if (State.RigTime > 0.0)
		{
			Check(TEXT("rig ticking"), true,
				FString::Printf(TEXT("t=%.4f с"), State.RigTime));
		}
		else
		{
			Skip(TEXT("rig ticking"), TEXT("RigTime=0: кадра ещё не было (команда вызвана из -ExecCmds)"));
		}

		// 2. XR-слой.
		Check(TEXT("XR enabled"), Rig.IsXREnabled(),
			Rig.IsXREnabled() ? FString() : TEXT("флаг -PlaytestVR или ini [PlaytestRig] XR=True"));

		// 3. Тремор: чистая функция времени (то же t — тот же ответ) и заметная
		//    зависимость от времени (сдвиг на 0.1 с даёт другой рисунок). Вторая
		//    половина важна: без неё проверка «детерминированности» проходит и на
		//    функции-константе, в том числе при выключенном треморе.
		{
			const FVector A = Rig.GetTremorOffset(1.234, State.TremorCm);
			const FVector B = Rig.GetTremorOffset(1.234, State.TremorCm);
			const FVector C = Rig.GetTremorOffset(1.334, State.TremorCm);
			const bool bSame = A.Equals(B, 1e-6f);
			Check(TEXT("tremor deterministic"), bSame,
				FString::Printf(TEXT("offset=(%.3f, %.3f, %.3f)"), A.X, A.Y, A.Z));

			if (State.bHumanTremor && State.TremorCm > 0.0f)
			{
				Check(TEXT("tremor depends on time"), !A.Equals(C, 1e-4f),
					FString::Printf(TEXT("t=1.234 -> (%.3f, %.3f, %.3f), t=1.334 -> (%.3f, %.3f, %.3f)"),
						A.X, A.Y, A.Z, C.X, C.Y, C.Z));
			}
			else
			{
				Skip(TEXT("tremor depends on time"), TEXT("человечность выключена (Playtest.Human 0 / -PlaytestNoTremor)"));
			}
		}

		// 4. Инжектор: PlayerInput достижим, если есть мир.
		if (World != nullptr)
		{
			const APlayerController* PC = World->GetFirstPlayerController();
			Check(TEXT("player controller"), IsValid(PC),
				PC ? TEXT("found") : TEXT("world есть, но контроллера нет (пешка ещё не создана?)"));
			if (IsValid(PC))
			{
				// PlayerInput — TObjectPtr (PlayerController.h:369-370). IsValid()
				// не принимает const TObjectPtr (ошибка C2664), поэтому берём .Get()
				// и проверяем сырой указатель — так же проверяется и невалидность.
				Check(TEXT("player input"), IsValid(PC->PlayerInput.Get()), FString());
			}
		}
		else
		{
			Skip(TEXT("player controller"), TEXT("мира нет"));
		}

		// 5. Сценарный слой: приёмник лога установлен (без него expect-шаги молчат).
		Check(TEXT("log capture installed"), PlaytestRigScenario::IsLogCaptureInstalled(), FString());

		// 6. Сводка.
		UE_LOG(LogPlaytestRig, Display, TEXT("[PlaytestRig.SelfTest] PASS %d, FAIL %d"), Passed, Failed);
	}
}

// Команды регистрируются статически, до старта модуля: так они доступны и в
// раннем PIE, и на выделенном сервере, где модуль может грузиться позже.
static FAutoConsoleCommandWithWorldAndArgs GPlaytestStatusCommand(
	TEXT("Playtest.Status"), TEXT("PlaytestRig: состояние виртуального игрока"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdStatus));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestHeadCommand(
	TEXT("Playtest.Head"), TEXT("PlaytestRig: Playtest.Head x y z pitch yaw roll (см)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdHead));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestHandCommand(
	TEXT("Playtest.Hand"), TEXT("PlaytestRig: Playtest.Hand L|R x y z pitch yaw roll (см)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdHand));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestAxisCommand(
	TEXT("Playtest.Axis"), TEXT("PlaytestRig: Playtest.Axis <Key> [value] — держать ось"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdAxis));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestKeyCommand(
	TEXT("Playtest.Key"), TEXT("PlaytestRig: Playtest.Key <Key> down|up"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdKey));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestPulseCommand(
	TEXT("Playtest.Pulse"), TEXT("PlaytestRig: Playtest.Pulse <Key> [seconds]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdPulse));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestRunCommand(
	TEXT("Playtest.Run"), TEXT("PlaytestRig: Playtest.Run <Name|path>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdRun));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestStopCommand(
	TEXT("Playtest.Stop"), TEXT("PlaytestRig: прервать сценарий и отпустить ввод"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdStop));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestShotCommand(
	TEXT("Playtest.Shot"), TEXT("PlaytestRig: Playtest.Shot [name] — скриншот"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdShot));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestExecCommand(
	TEXT("Playtest.Exec"), TEXT("PlaytestRig: Playtest.Exec <command> — консольная команда игры"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdExec));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestResetCommand(
	TEXT("Playtest.Reset"), TEXT("PlaytestRig: сбросить позы и ввод"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdReset));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestHumanCommand(
	TEXT("Playtest.Human"), TEXT("PlaytestRig: Playtest.Human 0|1 — тремор и увод позы (физиология игрока)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdHuman));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestHapticsCommand(
	TEXT("Playtest.Haptics"), TEXT("PlaytestRig: сводка перехваченной вибрации контроллеров"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdHaptics));

static FAutoConsoleCommandWithWorldAndArgs GPlaytestSelfTestCommand(
	TEXT("Playtest.SelfTest"), TEXT("PlaytestRig: самопроверка рига без игровых команд"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CmdSelfTest));

// ---------------------------------------------------------------------------

class FPlaytestRigModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FPlaytestRigState& State = FPlaytestRig::Get().GetState();

		// Включение: флаг командной строки ИЛИ секция [PlaytestRig] в DefaultEngine.ini.
		bool bIniEnabled = false;
		if (GConfig != nullptr)
		{
			GConfig->GetBool(TEXT("PlaytestRig"), TEXT("Enabled"), bIniEnabled, GEngineIni);
		}
		State.bEnabled = bIniEnabled || FParse::Param(FCommandLine::Get(), TEXT("Playtest"));

		bool bIniXR = false;
		if (GConfig != nullptr)
		{
			GConfig->GetBool(TEXT("PlaytestRig"), TEXT("XR"), bIniXR, GEngineIni);
		}
		State.bXREnabled = bIniXR || FParse::Param(FCommandLine::Get(), TEXT("PlaytestVR"));

		State.ScenarioOnStart.Reset();
		FParse::Value(FCommandLine::Get(), TEXT("PlaytestScenario="), State.ScenarioOnStart);

		float IniTimeScale = 1.0f;
		if (GConfig != nullptr)
		{
			GConfig->GetFloat(TEXT("PlaytestRig"), TEXT("TimeScale"), IniTimeScale, GEngineIni);
		}
		State.TimeScale = FMath::Clamp(IniTimeScale, 0.05f, 10.0f);

		// Человечность (тремор/увод позы) — часть плагина: применяется в XR-слое,
		// поэтому любой сценарий получает «живого» игрока без настройки.
		// Выключить: -PlaytestNoTremor или Playtest.Human 0.
		bool bIniTremor = true;
		if (GConfig != nullptr)
		{
			GConfig->GetBool(TEXT("PlaytestRig"), TEXT("Tremor"), bIniTremor, GEngineIni);
			GConfig->GetFloat(TEXT("PlaytestRig"), TEXT("TremorCm"), State.TremorCm, GEngineIni);
			GConfig->GetFloat(TEXT("PlaytestRig"), TEXT("TremorHz"), State.TremorHz, GEngineIni);
			GConfig->GetFloat(TEXT("PlaytestRig"), TEXT("HeadTremorCm"), State.HeadTremorCm, GEngineIni);
			GConfig->GetFloat(TEXT("PlaytestRig"), TEXT("DriftCmPerSec"), State.DriftCmPerSec, GEngineIni);
			// Зерно тремора: одинаковый seed — одинаковый ряд поз в повторах.
			GConfig->GetInt(TEXT("PlaytestRig"), TEXT("TremorSeed"), State.TremorSeed, GEngineIni);
		}
		State.bHumanTremor = bIniTremor && !FParse::Param(FCommandLine::Get(), TEXT("PlaytestNoTremor"));

		FPlaytestRig::Get().Initialize();

		TickHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda([](float DeltaTime)
			{
				FPlaytestRig::Get().Tick(DeltaTime);
#if PLAYTESTRIG_WITH_PYTHON
				PumpScriptKickoff();
#endif
				return true;
			}));
	}

	virtual void ShutdownModule() override
	{
		if (TickHandle.IsValid())
		{
			// RemoveTicker — статический метод FTSTicker (см. Containers/Ticker.h:66).
			FTSTicker::RemoveTicker(TickHandle);
			TickHandle.Reset();
		}

		FPlaytestRig::Get().Shutdown();
	}

private:
#if PLAYTESTRIG_WITH_PYTHON
	/**
	 * Запуск playtest-скрипта, поставленного из MCP (RunScript).
	 *
	 * Почему через Python-плагин, а не напрямую: скрипт — Python, и он должен
	 * стартовать в игровом потоке, когда мир уже есть. Дальше playtest_runner
	 * уводит его в отдельный поток и гоняет команды по кадрам.
	 */
	static void PumpScriptKickoff()
	{
		FString ScriptPath;
		if (FPlaytestRig::Get().TakeScriptKickoff(ScriptPath))
		{
			IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
			if (Python == nullptr)
			{
				UE_LOG(LogPlaytestRig, Error, TEXT("PlaytestRig: PythonScriptPlugin недоступен — скрипт не запущен"));
				return;
			}

			const FString Command = FString::Printf(
				TEXT("import playtest_runner; playtest_runner.begin(r'%s')"), *ScriptPath);

			Python->ExecPythonCommand(*Command);
			UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: script start sent to python: %s"), *ScriptPath);
			return;
		}

		// Пока скрипт идёт — каждый кадр исполняем его команды. Slate post-tick для
		// этого не годится: в неактивном окне редактора он идёт раз в секунды.
		if (FPlaytestRig::Get().GetState().ScriptStatus == TEXT("running"))
		{
			if (IPythonScriptPlugin* Python = IPythonScriptPlugin::Get())
			{
				Python->ExecPythonCommand(TEXT("import playtest_runner; playtest_runner.pump()"));
			}
		}
	}
#endif // PLAYTESTRIG_WITH_PYTHON
	FTSTicker::FDelegateHandle TickHandle;
};

IMPLEMENT_MODULE(FPlaytestRigModule, PlaytestRig)
