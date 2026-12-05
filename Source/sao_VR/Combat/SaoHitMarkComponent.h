// Copyright Epic Games, Inc. All Rights Reserved.
//
// Полоса попадания по противнику (требование quizy 2026-11-18):
// «рисовать бледно-красную полосу только по тому месту, где меч реально прошёлся».
//
// Источник геометрии — USaoBladeHitComponent::OnBladeHit: он отдаёт реальный путь
// контакта клинка с телом (точки на клинке в мире). Компонент живёт на цели,
// строит ленту по этому пути и плавно гасит её за HitMarkLifeTimeSeconds.
//
// Материал — unlit-шлейф (/Game/Skills/Materials/M_SaoTrail), чтобы не
// плодить новые ассеты; цвет вершины и альфа дают бледно-красный след.

#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"

#include "SaoHitMarkComponent.generated.h"

UCLASS(ClassGroup = (SaoVR), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoHitMarkComponent : public UProceduralMeshComponent
{
	GENERATED_BODY()

public:
	USaoHitMarkComponent(const FObjectInitializer& ObjectInitializer);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Показать полосу по мировому пути контакта. Повторный вызов заменяет старую. */
	void ShowHit(const TArray<FVector>& WorldPath);

	/** Сколько живёт полоса, сек. */
	UPROPERTY(EditAnywhere, Category = "Sao|HitMark")
	float HitMarkLifeTimeSeconds = 0.55f;

	/** Полуширина полосы, см. */
	UPROPERTY(EditAnywhere, Category = "Sao|HitMark")
	float HitMarkHalfWidthCm = 2.2f;

	/** Цвет полосы: бледно-красный, полупрозрачный. */
	UPROPERTY(EditAnywhere, Category = "Sao|HitMark")
	FLinearColor HitMarkColor = FLinearColor(0.85f, 0.22f, 0.20f, 0.55f);

private:
	void RebuildFromPath();

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> MarkMaterial;

	TArray<FVector> LocalPath;
	TArray<FVector> MarkVertices;
	TArray<int32> MarkTriangles;
	float AgeSeconds = 0.0f;
	bool bActive = false;
};