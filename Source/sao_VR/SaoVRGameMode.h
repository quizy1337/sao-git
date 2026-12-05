// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SaoVRGameMode.generated.h"

/**
 * Игровой режим PCVR-проекта: спавнит AVRPlayerPawn по умолчанию.
 * Назначается в DefaultEngine.ini (GlobalDefaultGameMode), поэтому карте ничего
 * настраивать не нужно.
 */
UCLASS()
class SAO_VR_API ASaoVRGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASaoVRGameMode();
};