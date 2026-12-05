// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "SaoKillResultTypes.generated.h"

/**
 * Награда за убийство моба, выводимая во всплывающей карточке Result (SAO).
 */
USTRUCT(BlueprintType)
struct SAO_VR_API FSaoMobKillReward
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|KillResult")
	int32 Exp = 352;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|KillResult")
	int32 Col = 180;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|KillResult")
	int32 Items = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|KillResult")
	FString MobName;
};

/**
 * Параметры отображения и анимации мировой карточки Result (секция [SaoVR.KillResult]).
 */
struct SAO_VR_API FSaoKillResultSettings
{
	float DistanceCm = 125.0f;
	float MinDistanceCm = 55.0f;
	float VerticalOffsetCm = -4.0f;
	float LateralOffsetCm = 0.0f;
	float YawTiltDeg = 6.0f;
	float WidgetScale = 0.085f;
	float PanelOpacity = 1.0f;
	float FadeInSeconds = 0.16f;
	float DisplayDurationSeconds = 3.50f;
	float FadeOutSeconds = 0.40f;
	float IdleBobCm = 0.45f;
	float IdleBobPeriodSec = 4.2f;
	float SoundVolume = 0.45f;
	FString SoundPath = TEXT("/Game/Menu/Sounds/SAO_MenuOpen.SAO_MenuOpen");
};
