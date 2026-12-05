// Copyright Epic Games, Inc. All Rights Reserved.
//
// Консольные команды эффектов. Отдельный файл, а не UFUNCTION(Exec) на пешке:
// exec-команды пешки видны только когда пешка заспавнена и завладела контроллером
// (в лобби/меню их нет), а FAutoConsoleCommand регистрируется на старте модуля.
// Тот же приём, что в Combat/SaoCombatConsole.cpp.

#include "CoreMinimal.h"

#include "Effects/SaoWindEffectComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Net/SaoNet.h"
#include "VRPlayerPawn.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoEffectsConsole, Log, All);

namespace
{
	/** Игрок: сначала через контроллер (в игре он есть всегда), потом — поиск по миру. */
	AVRPlayerPawn* FindSaoPlayerPawn(UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}

		if (APlayerController* PlayerController = SaoNet::GetLocalPlayerController(World))
		{
			if (AVRPlayerPawn* Pawn = Cast<AVRPlayerPawn>(PlayerController->GetPawn()))
			{
				return Pawn;
			}
		}

		for (TActorIterator<AVRPlayerPawn> It(World); It; ++It)
		{
			return *It;
		}

		return nullptr;
	}

	/**
	 * SaoEffects.Status — одна строка строго в формате
	 * [SaoEffects.Status] intensity=... streaks=... dead=...
	 * intensity — текущая (сглаженная) интенсивность ветра, streaks — сколько полос
	 * нарисовано в последнем кадре, dead — презентация смерти игрока (осколки + ввод).
	 */
	void SaoEffectsStatus(const TArray<FString>& /*Args*/, UWorld* World)
	{
		AVRPlayerPawn* Pawn = FindSaoPlayerPawn(World);
		const USaoWindEffectComponent* Wind = Pawn ? Pawn->GetWindEffect() : nullptr;

		const float Intensity = Wind ? Wind->GetWindIntensity() : 0.0f;
		const int32 Streaks = Wind ? Wind->GetActiveStreakCount() : 0;
		const int32 DeadFlag = (Pawn && Pawn->IsPlayerDead()) ? 1 : 0;

		UE_LOG(LogSaoEffectsConsole, Display,
			TEXT("[SaoEffects.Status] intensity=%.3f streaks=%d dead=%d"),
			Intensity, Streaks, DeadFlag);
	}

	FAutoConsoleCommandWithWorldAndArgs GSaoEffectsStatusCommand(
		TEXT("SaoEffects.Status"),
		TEXT("Эффекты: интенсивность ветра 0..1, число активных полос, флаг смерти игрока"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoEffectsStatus));
}