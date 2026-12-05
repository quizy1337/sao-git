// Copyright quizy. Все права зарезервированы.

#pragma once

#include "CoreMinimal.h"
#include "PlaytestRigState.h"

// ---------------------------------------------------------------------------
// Сценарий: JSON-файлы в Saved/Playtests/, таймлайн, ожидания по логу,
// скриншоты и JSON-отчёт.
// ---------------------------------------------------------------------------

namespace PlaytestRigScenario
{

/** Подключить capture лога (FOutputDevice на GLog) и записать все записанные строки в State.LogLines. */
void InstallLogCapture(FPlaytestRigState& State);
/** Отключить capture. */
void RemoveLogCapture();
/** Жив ли приёмник лога (для Playtest.SelfTest). */
bool IsLogCaptureInstalled();

/**
	* Загрузить сценарий (имя → Saved/Playtests/<Имя>.json или полный путь).
	* При успехе заполнит State.Run и вернет true.
	*/
bool LoadRun(FPlaytestRigState& State, const FString& NameOrPath, FString& OutError);

/** Продвинуть прогон на DeltaTime игрового времени. */
void Tick(FPlaytestRigState& State, float DeltaTime);

/** Прервать прогон: оставшиеся шаги проходят как "aborted". */
void Stop(FPlaytestRigState& State);

/** Построить и записать JSON-отчёт, вернуть его путь. */
FString BuildReport(const FPlaytestRigState& State, const FString& OutDir);

}
