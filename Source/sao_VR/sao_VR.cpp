// Copyright Epic Games, Inc. All Rights Reserved.

#include "sao_VR.h"
#include "Logging/SaoLogManager.h"
#include "Modules/ModuleManager.h"
#include "SaoVRLog.h"

// Категория лога проекта определена здесь (см. SaoVRLog.h): код пешки разнесён
// по компонентам, а строки должны оставаться в одной категории LogSaoVR.
DEFINE_LOG_CATEGORY(LogSaoVR);

/**
 * Модуль игры.
 *
 * Система логов поднимается здесь, а не в GameInstance: нужен перехват GLog
 * с 0-го кадра — в -game, PIE, редакторе и командлетах, ещё до создания мира.
 * Останавливается на ShutdownModule, чтобы последние строки дошли до архива.
 */
class FSaoVRGameModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		FDefaultGameModuleImpl::StartupModule();
		FSaoLogSystem::Get().Initialize();
	}

	virtual void ShutdownModule() override
	{
		FSaoLogSystem::Get().Shutdown();
		FDefaultGameModuleImpl::ShutdownModule();
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE(FSaoVRGameModule, sao_VR, "sao_VR");
