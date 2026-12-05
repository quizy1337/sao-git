// Copyright Epic Games, Inc. All Rights Reserved.

#include "Effects/SaoPostProcessComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/PostProcessComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "SaoVRLog.h"
#include "VRPlayerPawn.h"

USaoPostProcessComponent::USaoPostProcessComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	// Дефолтные пути к материалам (будут переопределены в ini/BP при желании)
	CelShadingMaterial = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Game/SaoAssets/Materials/PostProcess/MI_PP_CelShading.MI_PP_CelShading")));

	OutlineMaterial = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Game/SaoAssets/Materials/PostProcess/MI_PP_AnimeOutline.MI_PP_AnimeOutline")));
}

void USaoPostProcessComponent::Init(AVRPlayerPawn* InPawn)
{
	if (!InPawn)
	{
		return;
	}

	CreatePostProcessComponent(InPawn);
	LoadAndApplyMaterials();
}

void USaoPostProcessComponent::CreatePostProcessComponent(AVRPlayerPawn* InPawn)
{
	if (PostProcessComponent)
	{
		return;
	}

	// Создаём PostProcessComponent на камере — он будет влиять на оба глаза в VR
	if (UCameraComponent* Camera = InPawn->GetVRCamera())
	{
		PostProcessComponent = NewObject<UPostProcessComponent>(Camera, TEXT("SaoPostProcessComponent"));
		PostProcessComponent->SetupAttachment(Camera);
		PostProcessComponent->RegisterComponent();

		// Настройки пост-процесса для VR
		PostProcessComponent->Settings.bOverride_BloomIntensity = true;
		PostProcessComponent->Settings.BloomIntensity = BloomIntensity;
		PostProcessComponent->Settings.bOverride_AutoExposureMinBrightness = true;
		PostProcessComponent->Settings.AutoExposureMinBrightness = 0.03f;
		PostProcessComponent->Settings.bOverride_AutoExposureMaxBrightness = true;
		PostProcessComponent->Settings.AutoExposureMaxBrightness = 2.0f;
		PostProcessComponent->Priority = 100; // Высокий приоритет, чтобы перекрывать другие volumes
	}
}

void USaoPostProcessComponent::LoadAndApplyMaterials()
{
	if (!PostProcessComponent)
	{
		return;
	}

	// Cel Shading
	if (CelShadingMaterial.IsValid())
	{
		UMaterialInterface* LoadedCel = CelShadingMaterial.LoadSynchronous();
		if (LoadedCel)
		{
			CelShadingMID = UMaterialInstanceDynamic::Create(LoadedCel, this);
			PostProcessComponent->AddOrUpdateBlendable(CelShadingMID, 1.0f);
			UE_LOG(LogSaoVR, Log, TEXT("SaoPostProcess: Cel Shading material loaded"));
		}
	}

	// Outline
	if (OutlineMaterial.IsValid())
	{
		UMaterialInterface* LoadedOutline = OutlineMaterial.LoadSynchronous();
		if (LoadedOutline)
		{
			OutlineMID = UMaterialInstanceDynamic::Create(LoadedOutline, this);
			PostProcessComponent->AddOrUpdateBlendable(OutlineMID, 1.0f);
			UE_LOG(LogSaoVR, Log, TEXT("SaoPostProcess: Outline material loaded"));
		}
	}

	ApplyParameters();
}

void USaoPostProcessComponent::ApplyParameters()
{
	if (CelShadingMID)
	{
		// Параметры cel shading будут настроены в материале
	}

	if (OutlineMID)
	{
		OutlineMID->SetScalarParameterValue(TEXT("OutlineThickness"), OutlineThickness);
		OutlineMID->SetVectorParameterValue(TEXT("OutlineColor"), OutlineColor);
	}

	if (PostProcessComponent)
	{
		PostProcessComponent->Settings.BloomIntensity = BloomIntensity;
	}
}

void USaoPostProcessComponent::SetCelShadingEnabled(bool bEnabled)
{
	if (CelShadingMID)
	{
		CelShadingMID->SetScalarParameterValue(TEXT("Enabled"), bEnabled ? 1.0f : 0.0f);
	}
}

void USaoPostProcessComponent::SetOutlineEnabled(bool bEnabled)
{
	if (OutlineMID)
	{
		OutlineMID->SetScalarParameterValue(TEXT("Enabled"), bEnabled ? 1.0f : 0.0f);
	}
}

void USaoPostProcessComponent::SetBloomIntensity(float Intensity)
{
	BloomIntensity = Intensity;
	if (PostProcessComponent)
	{
		PostProcessComponent->Settings.BloomIntensity = BloomIntensity;
	}
}

void USaoPostProcessComponent::SetLowHealthVignette(float Alpha)
{
	if (!PostProcessComponent)
	{
		return;
	}

	FPostProcessSettings& S = PostProcessComponent->Settings;
	const float A = FMath::Clamp(Alpha, 0.0f, 1.0f);
	if (A <= KINDA_SMALL_NUMBER)
	{
		S.bOverride_VignetteIntensity = false;
		S.bOverride_VignetteColor = false;
		return;
	}

	// «Очень маленькая»: 0.20 на полной интенсивности — края лишь слегка сжимаются.
	// Цвет тёмно-красный, а не алый: в шлеме яркая заливка по краям укачивает.
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = 0.20f * A;
	S.bOverride_VignetteColor = true;
	S.VignetteColor = FLinearColor(0.28f, 0.0f, 0.0f, 1.0f);
}