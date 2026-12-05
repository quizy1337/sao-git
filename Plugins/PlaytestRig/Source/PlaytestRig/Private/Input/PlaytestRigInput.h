// Copyright quizy. Все права зарезервированы.

#pragma once

#include "CoreMinimal.h"
#include "PlaytestRigState.h"

// ---------------------------------------------------------------------------
// Ввод: единый инжектор через UPlayerInput::InputKey. Одинаковая дорога для
// VR-клавиш (OculusTouch_*), клавиатуры, мыши и геймпада — потому что в UE5
// все они доходят к игре через PlayerInput::InputKey → Enhanced Input.
// Нет отдельного IInputDeviceModule: это избавляет плагин от device-приоритета.
// ---------------------------------------------------------------------------

namespace PlaytestRigInput
{

/** Применить удерживаемые оси, цифровые клавиши и тики пульсов к игре. */
void Push(FPlaytestRigState& State, float DeltaTime);

/**
 * Освободить ВЕСЬ синтетический ввод: отпустить всё, что реально было зажато
 * (цифровые клавиши и ButtonAxis — Grip/Trigger шлются как Pressed/Released),
 * и вернуть активные аналоговые оси в ноль.
 *
 * Без этого сброс состояния плагина оставлял клавишу или кнопку контроллера
 * в состоянии Pressed в UPlayerInput: следующий сценарий начинался «с зажатой
 * клавишей». KeysSent — единственный источник правды о том, что ушло в игру,
 * поэтому повторный вызов ничего лишнего не отправит.
 *
 * Возвращает число отправленных событий (0, если PlayerInput недоступен).
 */
int32 ReleaseAll(FPlaytestRigState& State);

/** Скриншот в Saved/Playtests/Shots/<Имя>.png. */
void TakeScreenshot(const FString& Name);

/** Строка состояния ввода для Playtest.Status. */
FString Describe(const FPlaytestRigState& State);

/** Источник PlayerInput в игровом/PIE-мире (nullptr, если мира нет). */
class UPlayerInput* ResolvePlayerInput();

/** Игровой/PIE-мир, в котором сейчас работает плагин (nullptr, если мира нет). */
class UWorld* ResolveWorld();

}
