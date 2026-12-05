// Copyright quizy. Все права зарезервированы.

#pragma once

#include "CoreMinimal.h"

/**
 * Playtest Rig — виртуальный игрок для автотестов.
 *
 * Зачем: чтобы механику можно было проверять без человека в шлеме и без ручного ввода.
 * Плагин даёт два канала, которые можно смешивать в одном сценарии:
 *   - VR: поддельные шлем и контроллеры (движок считает, что HMD подключён, — пешка,
 *     камера, руки и жест-свайп идут своим обычным кодом, без веток «для тестов»);
 *   - flat: синтетические клавиши/оси/мышь в те же PlayerInput-действия, что и у живого игрока.
 *
 * Позы задаются в сантиметрах, в tracking space: X вперёд, Y вправо, Z вверх, начало — пол.
 * Для VR-позы лучший ориентир — стоящий игрок: голова (0, 0, 160), кисти примерно (±18, 28, 115).
 */
enum class EPlaytestRigSide : uint8
{
	Left = 0,
	Right = 1,
};

struct FPlaytestRigState;

/** Категория лога плагина (определена в PlaytestRig.cpp) — нужна и модулю хаптики. */
PLAYTESTRIG_API DECLARE_LOG_CATEGORY_EXTERN(LogPlaytestRig, Log, All);

class PLAYTESTRIG_API FPlaytestRig
{
public:
	static FPlaytestRig& Get();

	// --------------------------------------------------------------- состояние

	/** Плагин включён (ini [PlaytestRig] Enabled или флаг -Playtest). */
	bool IsEnabled() const;

	/** Виртуальный шлем включён (ini [PlaytestRig] XR или флаг -PlaytestVR). */
	bool IsXREnabled() const;

	/** Человекочитаемая сводка: режим, позы, удерживаемые оси, состояние прогона. */
	FString Status() const;

	// --------------------------------------------------------------- позы (VR)

	/** Поза головы в tracking space (см). */
	void SetHead(const FVector& Location, const FRotator& Rotation);

	/** Поза кисти в tracking space (см). */
	void SetHand(EPlaytestRigSide Side, const FVector& Location, const FRotator& Rotation);

	/** Считать ли кисть трекаемой: если false — MotionController-компонент перестаёт её вести. */
	void SetHandTracked(EPlaytestRigSide Side, bool bTracked);

	void GetHead(FVector& OutLocation, FRotator& OutRotation) const;
	bool GetHand(EPlaytestRigSide Side, FVector& OutLocation, FRotator& OutRotation) const;
	bool IsHandTracked(EPlaytestRigSide Side) const;

	// --------------------------------------------------------------- ввод (VR и flat)

	/**
	 * Ось держится и переотправляется каждый кадр — так же ведёт себя настоящий стик/грип.
	 * Имя клавиши — как в движке: "OculusTouch_Right_Grip_Axis", "Gamepad_LeftX", "MouseX", "W".
	 */
	void SetAxis(FName Key, float Value);

	/** Отпустить ось (значение 0 и больше не переотправляется). */
	void ClearAxis(FName Key);

	/** Цифровая клавиша: нажать/отпустить. */
	void SetKey(FName Key, bool bDown);

	/** Нажать и отпустить через Duration секунд игрового времени. */
	void PulseKey(FName Key, float Duration);

	// --------------------------------------------------------------- сценарии

	/**
	 * Запустить сценарий: имя (Saved/Playtests/<Имя>.json) или полный путь к файлу.
	 * Возвращает false и текст ошибки, если файл не найден или не разобран.
	 */
	bool RunScenario(const FString& NameOrPath, FString& OutError);

	/** Прервать прогон (отчёт по уже выполненным шагам всё равно будет записан). */
	void StopScenario();

	bool IsScenarioRunning() const;

	/** Путь к отчёту последнего прогона (пустая строка, если прогонов не было). */
	FString GetLastReportPath() const;

	// --------------------------------------------------------------- утилиты

	/** Скриншот в Saved/Playtests/Shots/<Имя>.png. */
	void TakeScreenshot(const FString& Name);

	/** Сбросить позы и весь синтетический ввод (оси, клавиши, импульсы), прервать сценарий. */
	void ResetAll();

	/**
	 * Человечность: тремор и медленный увод позы — как у живого игрока.
	 * Живёт в XR-слое: поза из GetCurrentPose()/IMotionController уже «дрожит»,
	 * поэтому любой сценарий и скрипт получает реалистичный ввод, ничего не настраивая.
	 */
	void SetHumanTremor(bool bEnabled);

	bool IsHumanTremorEnabled() const;

	/** Смещение тремора для времени Time и амплитуды AmplitudeCm (см). */
	FVector GetTremorOffset(double Time, float AmplitudeCm) const;

	/**
	 * Записать перехваченную вибрацию контроллера (вызывает модуль PlaytestRigHaptics).
	 * Живёт здесь, а не в модуле устройств: состояние рига — приватное, а скрипт
	 * потом читает сводку через Playtest.Haptics.
	 */
	void RecordHaptic(const FString& Side, float Amplitude);

	// ------------------------------------------------------------------ скрипты

	/**
	 * Поставить playtest-скрипт на запуск. Вызывается из MCP (RunScript):
	 * сам запуск делает тикер, потому что Python и мир нужны в игровом потоке.
	 */
	void StartScript(const FString& Path);

	/** Прервать текущий скрипт. */
	void StopScript();

	/** Записать итог скрипта (вызывает Python-раннер через библиотеку). */
	void SetScriptResult(bool bPassed, const FString& Report);

	/** Идёт ли скрипт и что с ним — одна строка для MCP. */
	FString GetScriptStatusLine() const;

	/** Забрать отложенный запуск скрипта (тикер модуля). */
	bool TakeScriptKickoff(FString& OutPath);

	/** Состояние для записи из Python (MarkScriptRunning). */
	FPlaytestRigState* GetMutableState();

	/** Выполнить консольную команду в игровом мире (для шагов "exec"). */
	bool ExecConsoleCommand(const FString& Command);

	// --------------------------------------------------------------- внутреннее (модуль плагина)

	void Initialize();
	void Shutdown();
	void Tick(float DeltaTime);

	FPlaytestRigState& GetState();
	const FPlaytestRigState& GetState() const;

private:
	FPlaytestRig();
	~FPlaytestRig();

	FPlaytestRig(const FPlaytestRig&) = delete;
	FPlaytestRig& operator=(const FPlaytestRig&) = delete;

	TUniquePtr<FPlaytestRigState> StatePtr;
};
