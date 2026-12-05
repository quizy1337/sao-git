// Copyright Epic Games, Inc. All Rights Reserved.
//
// SaoNet.Status — сетевая сводка одного кадра: режим мира, роль локальной пешки,
// состояние каждой пешки (локальная/реплицированная, есть ли поза), резолв её
// контроллера и число удалённых аватаров.
//
// Зачем отдельный файл: это read-only диагностика для двухклиентского PIE-теста
// («пешка удалённого игрока — локальная? у неё есть компонент позы? есть аватар?»),
// чтобы не ставить точки останова. Ничего не мутирует и не спавнит.
//
// Почему FAutoConsoleCommand, а не UFUNCTION(Exec): exec-команды пешки видны только
// когда пешка заспавнена и ею владеет контроллер, а зарегистрированная команда
// работает всегда. Тот же приём, что в Boar/SaoBoarConsole.cpp.

#include "HAL/IConsoleManager.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Logging/SaoVRLogCategories.h"
#include "Net/SaoNet.h"
#include "Net/SaoRemoteAvatar.h"
#include "VRPlayerPawn.h"

namespace
{
	/** Имя роли актора. Значения — Engine/EngineTypes.h:3582-3593. */
	const TCHAR* NetRoleName(ENetRole Role)
	{
		switch (Role)
		{
		case ROLE_None:
			return TEXT("None");
		case ROLE_SimulatedProxy:
			return TEXT("SimulatedProxy");
		case ROLE_AutonomousProxy:
			return TEXT("AutonomousProxy");
		case ROLE_Authority:
			return TEXT("Authority");
		default:
			return TEXT("Unknown");
		}
	}

	/**
	 * Sao.Net.PoseSend читается по имени: переменная объявлена static в VRPlayerPawn.cpp,
	 * наружу не экспортируется. -1 — переменная не зарегистрирована.
	 */
	int32 ReadPoseSendCvar()
	{
		const IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("Sao.Net.PoseSend"), /*bTrackFrequentCalls=*/false);
		return Var ? Var->GetInt() : -1;
	}

	void SaoNetStatus(UWorld* World)
	{
		if (!World)
		{
			UE_LOG(LogSaoNetwork, Display, TEXT("[SaoNet.Status] no world"));
			return;
		}

		// ---------------------------------------------------------------- 1. мир
		// FString ToString(ENetMode) — Engine/Classes/Engine/World.h:4783.
		UE_LOG(LogSaoNetwork, Display, TEXT("[SaoNet.Status] world=%s netmode=%s"),
			*World->GetName(), *ToString(World->GetNetMode()));

		APlayerController* LocalPC = SaoNet::GetLocalPlayerController(World);
		if (APawn* LocalPawn = LocalPC ? LocalPC->GetPawn() : nullptr)
		{
			UE_LOG(LogSaoNetwork, Display,
				TEXT("[SaoNet.Status] player0 pawn=%s role=%s authority=%d controller=%s"),
				*LocalPawn->GetName(), NetRoleName(LocalPawn->GetLocalRole()),
				LocalPawn->HasAuthority() ? 1 : 0, *LocalPC->GetName());
		}
		else
		{
			UE_LOG(LogSaoNetwork, Display, TEXT("[SaoNet.Status] player0 pawn=none (no local controller or not possessed)"));
		}

		// ---------------------------------------------------------------- 2-3. пешки
		const int32 PoseSend = ReadPoseSendCvar();
		int32 PawnCount = 0;
		for (TActorIterator<AVRPlayerPawn> It(World); It; ++It)
		{
			AVRPlayerPawn* Pawn = *It;
			if (!Pawn)
			{
				continue;
			}
			++PawnCount;

			const bool bHasPose = Pawn->GetPoseComponent() != nullptr;
			UE_LOG(LogSaoNetwork, Display,
				TEXT("[SaoNet.Status] pawn[%d] %s local=%d localViewer=%d role=%s pose=%d poseSend=%d"),
				PawnCount, *Pawn->GetName(), Pawn->IsLocallyControlled() ? 1 : 0,
				Pawn->IsLocalViewerPawn() ? 1 : 0, NetRoleName(Pawn->GetLocalRole()),
				bHasPose ? 1 : 0, PoseSend);

			APlayerController* OwnerPC = SaoNet::GetOwningPlayerController(Pawn);
			UE_LOG(LogSaoNetwork, Display,
				TEXT("[SaoNet.Status] pawn[%d] owningPC=%s isLocalController=%d"),
				PawnCount, OwnerPC ? *OwnerPC->GetName() : TEXT("none"),
				(OwnerPC && OwnerPC->IsLocalController()) ? 1 : 0);
		}

		if (PawnCount == 0)
		{
			UE_LOG(LogSaoNetwork, Display, TEXT("[SaoNet.Status] pawns=none"));
		}
		else
		{
			UE_LOG(LogSaoNetwork, Display, TEXT("[SaoNet.Status] pawns=%d"), PawnCount);
		}

		// ---------------------------------------------------------------- 4. аватары
		int32 AvatarCount = 0;
		for (TActorIterator<ASaoRemoteAvatar> It(World); It; ++It)
		{
			ASaoRemoteAvatar* Avatar = *It;
			if (!Avatar)
			{
				continue;
			}
			++AvatarCount;
			// HasPoseSource() уже есть (Net/SaoRemoteAvatar.h:58) — новых геттеров не нужно.
			UE_LOG(LogSaoNetwork, Display, TEXT("[SaoNet.Status] avatar[%d] %s poseSource=%d"),
				AvatarCount, *Avatar->GetName(), Avatar->HasPoseSource() ? 1 : 0);
		}

		UE_LOG(LogSaoNetwork, Display, TEXT("[SaoNet.Status] avatars=%d"), AvatarCount);
	}

	FAutoConsoleCommandWithWorld GSaoNetStatusCommand(
		TEXT("SaoNet.Status"),
		TEXT("Сетевая сводка: режим мира, роль локальной пешки, роль/локальность каждой пешки, контроллер, поза, аватары"),
		FConsoleCommandWithWorldDelegate::CreateStatic(&SaoNetStatus));
}