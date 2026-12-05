// Copyright Epic Games, Inc. All Rights Reserved.

#include "Net/SaoNet.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/Object.h"

APlayerController* SaoNet::GetOwningPlayerController(const AActor* Actor)
{
	if (!IsValid(Actor))
	{
		return nullptr;
	}

	// Пешка отвечает на вопрос «мой ли это игрок» напрямую.
	if (const APawn* Pawn = Cast<APawn>(Actor))
	{
		if (APlayerController* Controller = Cast<APlayerController>(Pawn->GetController()))
		{
			return Controller;
		}
	}

	// Иначе поднимаемся по цепочке Owner до самого внешнего актора: у оружия,
	// руки и подобных подобъектов владелец — пешка игрока.
	const AActor* Outermost = Actor;
	for (int32 Depth = 0; Depth < 32; ++Depth)
	{
		const AActor* Next = Outermost->GetOwner();
		if (!Next)
		{
			break;
		}
		Outermost = Next;
	}

	if (APlayerController* Controller = Cast<APlayerController>(Outermost->GetInstigatorController()))
	{
		return Controller;
	}

	if (APlayerController* Controller = Cast<APlayerController>(Outermost->GetOwner()))
	{
		return Controller;
	}

	// Фолбэк — только локальный игрок: чужой PC из сети здесь подставлять нельзя.
	return GetLocalPlayerController(Actor);
}

APlayerController* SaoNet::GetLocalPlayerController(const UObject* WorldContext)
{
	if (!IsValid(WorldContext))
	{
		return nullptr;
	}

	return UGameplayStatics::GetPlayerController(WorldContext, 0);
}

bool SaoNet::IsAuthority(const UObject* WorldContext)
{
	if (!IsValid(WorldContext))
	{
		return false;
	}

	const UWorld* World = WorldContext->GetWorld();
	if (!World)
	{
		return false;
	}

	// Любой режим, кроме клиента, — сервер (NM_Standalone, NM_ListenServer,
	// NM_DedicatedServer); отдельная проверка standalone оставлена для читаемости.
	return World->IsNetMode(NM_Standalone) || World->GetNetMode() != NM_Client;
}