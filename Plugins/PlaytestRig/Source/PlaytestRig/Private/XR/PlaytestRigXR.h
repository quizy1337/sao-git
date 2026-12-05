// Copyright quizy. Все права зарезервированы.

#pragma once

#include "CoreMinimal.h"

// ---------------------------------------------------------------------------
// Виртуальный шлем: IHeadMountedDisplayModule → FHeadMountedDisplayBase →
// IXRTrackingSystem + IMotionController. Позой управляет FPlaytestRigState.
// RegisterFeatures должен вызваться из StartupModule плагина (после
// registration, чтобы PreInitHMDDevice() увидел наш модуль в time).
// ---------------------------------------------------------------------------

namespace PlaytestRigXR
{

/** Зарегистрировать IMotionController и IHeadMountedDisplayModule. */
void RegisterFeatures();

/** Отменить регистрацию (ShutdownModule). */
void UnregisterFeatures();

/** Диагностика: выбран ли наш XR-модуль движком и какие источники контроллеров отдаются. */
FString Describe();

}
