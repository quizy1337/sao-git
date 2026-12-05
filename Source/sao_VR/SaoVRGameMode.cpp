// Copyright Epic Games, Inc. All Rights Reserved.

#include "SaoVRGameMode.h"

#include "VRPlayerPawn.h"

ASaoVRGameMode::ASaoVRGameMode()
{
	DefaultPawnClass = AVRPlayerPawn::StaticClass();
}