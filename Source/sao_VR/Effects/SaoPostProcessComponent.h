// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SaoPostProcessComponent.generated.h"

class UPostProcessComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

/**
 * Пост-процесс для аниме/фантастического стиля:
 *  - Cel Shading (3-тоновая палитра: тень/полутон/свет)
 *  - Anime Outline (Sobel edge detection по Depth/Normal)
 *  - Color Grading LUT для фантезийной палитры
 *  - Bloom настройка для "божественного света"
 */
UCLASS(ClassGroup = (SaoVR), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoPostProcessComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoPostProcessComponent();

	/** Инициализация: создаёт PostProcessComponent и вешает материалы. */
	void Init(class AVRPlayerPawn* InPawn);

	/** Включить/выключить cel shading. */
	void SetCelShadingEnabled(bool bEnabled);

	/** Включить/выключить outline. */
	void SetOutlineEnabled(bool bEnabled);

	/** Установить интенсивность bloom. */
	void SetBloomIntensity(float Intensity);

	/**
	 * Виньетка низкого HP: 0 — выключена, 1 — максимальная (но всё ещё маленькая:
	 * 0.20 интенсивности). Красный — тёмный, чтобы не резать глаза в шлеме.
	 */
	void SetLowHealthVignette(float Alpha);

protected:
	UPROPERTY(Transient)
	TObjectPtr<UPostProcessComponent> PostProcessComponent;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CelShadingMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> OutlineMID;

	// Пути к материалам (мягкие ссылки для кука)
	UPROPERTY(EditAnywhere, Category = "SaoVR|PostProcess")
	TSoftObjectPtr<UMaterialInterface> CelShadingMaterial;

	UPROPERTY(EditAnywhere, Category = "SaoVR|PostProcess")
	TSoftObjectPtr<UMaterialInterface> OutlineMaterial;

	UPROPERTY(EditAnywhere, Category = "SaoVR|PostProcess")
	float BloomIntensity = 1.5f;

	UPROPERTY(EditAnywhere, Category = "SaoVR|PostProcess")
	float OutlineThickness = 0.02f;

	UPROPERTY(EditAnywhere, Category = "SaoVR|PostProcess")
	FLinearColor OutlineColor = FLinearColor(0.05f, 0.05f, 0.08f, 1.0f);

private:
	void CreatePostProcessComponent(class AVRPlayerPawn* InPawn);
	void LoadAndApplyMaterials();
	void ApplyParameters();
};