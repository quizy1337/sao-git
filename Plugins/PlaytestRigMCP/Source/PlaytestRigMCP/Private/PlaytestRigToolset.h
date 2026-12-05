// Copyright quizy. Все права зарезервированы.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "PlaytestRigToolset.generated.h"

/**
 * Набор инструментов Unreal MCP для плагина PlaytestRig: виртуальный игрок
 * (поддельный шлем/контроллеры + синтетический ввод), сценарии, отчёты.
 *
 * Все функции статические: UToolsetRegistry вызывает их на CDO, а состояние
 * живёт в синглтоне FPlaytestRig, поэтому объект-экземпляр не нужен.
 */
UCLASS(BlueprintType, MinimalAPI)
class UPlaytestRigToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Состояние виртуального игрока: включён ли риг, идёт ли сценарий, позы головы
	 * и кистей, удерживаемые оси/клавиши, путь к последнему отчёту.
	 * @return Человекочитаемая сводка (многострочная).
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString GetStatus();

	/**
	 * Задать позу головы (HMD) в сантиметрах, tracking space: X вперёд, Y вправо,
	 * Z вверх, начало — пол. Для стоящего игрока типично (0, 0, 160).
	 * @param X Позиция X, см.
	 * @param Y Позиция Y, см.
	 * @param Z Позиция Z, см (высота глаз).
	 * @param Pitch Наклон, градусы.
	 * @param Yaw Поворот, градусы.
	 * @param Roll Крен, градусы.
	 * @return Статус выполнения.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString SetHead(float X, float Y, float Z, float Pitch, float Yaw, float Roll);

	/**
	 * Задать позу кисти в сантиметрах, tracking space (X вперёд, Y вправо, Z вверх,
	 * начало — пол). Для стоящего игрока кисть примерно (±18, 28, 115).
	 * @param Side Рука: "L" ("Left") или "R" ("Right").
	 * @param X Позиция X, см.
	 * @param Y Позиция Y, см.
	 * @param Z Позиция Z, см.
	 * @param Pitch Наклон, градусы.
	 * @param Yaw Поворот, градусы.
	 * @param Roll Крен, градусы.
	 * @return Статус выполнения.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString SetHand(const FString& Side, float X, float Y, float Z, float Pitch, float Yaw, float Roll);

	/**
	 * Считать ли кисть трекаемой. false — контроллер «пропал» (MotionController
	 * перестаёт вести кисть), true — вернуть.
	 * @param Side Рука: "L" или "R".
	 * @param bTracked true — трекается, false — нет.
	 * @return Статус выполнения.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString SetHandTracked(const FString& Side, bool bTracked);

	/**
	 * Держать ось/клавишу с аналоговым значением; значение переотправляется каждый
	 * кадр, как настоящий стик. Имена — как в движке: "OculusTouch_Right_Grip_Axis",
	 * "OculusTouch_Left_Trigger_Axis", "Gamepad_LeftX", "MouseX", "W".
	 * @param Key Имя клавиши движка.
	 * @param Value Значение оси (0..1 для триггеров/грипа, -1..1 для стиков).
	 * @return Статус выполнения.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString SetAxis(const FString& Key, float Value);

	/**
	 * Отпустить ось (значение 0 и прекратить переотправку).
	 * @param Key Имя клавиши движка.
	 * @return Статус выполнения.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString ClearAxis(const FString& Key);

	/**
	 * Нажать цифровую клавишу (удерживать, пока не будет ReleaseKey).
	 * @param Key Имя клавиши движка, например "W", "Space", "OculusTouch_Right_A_Click".
	 * @return Статус выполнения.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString PressKey(const FString& Key);

	/**
	 * Отпустить цифровую клавишу.
	 * @param Key Имя клавиши движка.
	 * @return Статус выполнения.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString ReleaseKey(const FString& Key);

	/**
	 * Нажать и отпустить клавишу через заданное число секунд игрового времени.
	 * @param Key Имя клавиши движка.
	 * @param Seconds Длительность нажатия, с.
	 * @return Статус выполнения.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString PulseKey(const FString& Key, float Seconds);

	/**
	 * Запустить сценарий: имя (Saved/Playtests/<Имя>.json) или полный путь к файлу.
	 * Сценарии — JSON-таймлайн (head/hand/handto/axis/key/exec/expect/shot), отчёт
	 * пишется в Saved/Playtests/<Имя>_report_<дата>.json.
	 * @param NameOrPath Имя сценария или путь к JSON.
	 * @return Статус или текст ошибки.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString RunScenario(const FString& NameOrPath);

	/**
	 * Прервать текущий сценарий (отчёт по выполненным шагам всё равно пишется).
	 * @return Статус выполнения.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString StopScenario();

	/**
	 * Запустить playtest-скрипт на Python прямо из MCP — без внешнего лаунчера.
	 * Скрипт играет за игрока в текущем PIE: двигает голову и кисти, жмёт кнопки,
	 * читает мир, делает проверки. Итог забирать через GetScriptResult.
	 * @param Path Абсолютный путь к .py (например C:/projects/games/sao_VR/Tools/playtest/examples/menu_swipe.py).
	 * @return Статус: запущен или почему нет.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString RunScript(const FString& Path);

	/**
	 * Состояние и итог playtest-скрипта: idle / starting / running / passed / failed
	 * плюс список PASS/FAIL по каждой проверке.
	 * @return Человекочитаемый отчёт.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString GetScriptResult();

	/** Прервать playtest-скрипт. */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString StopScript();

	/**
	 * Снять скриншот игрового вида в Saved/Playtests/Shots/<Имя>.png.
	 * @param Name Имя файла без расширения (пусто — по времени).
	 * @return Путь к файлу.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString TakeScreenshot(const FString& Name);

	/**
	 * Выполнить консольную команду игры (включая UFUNCTION(Exec) на пешке:
	 * SaoMenuStatus, SaoTarget.Status и т.п.).
	 * @param Command Текст команды без ведущего пробела.
	 * @return Статус выполнения.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString Exec(const FString& Command);

	/**
	 * Сбросить позы и весь синтетический ввод (оси, клавиши, импульсы) и прервать
	 * сценарий. Используется перед новым прогоном.
	 * @return Статус выполнения.
	 */
	UFUNCTION(meta = (AICallable), Category = "PlaytestRig")
	static FString Reset();
};
