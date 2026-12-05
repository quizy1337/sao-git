// Copyright Epic Games, Inc. All Rights Reserved.
//
// Ромб враждебности: чистый C++-виджет без ассетов.
//
// Форма рисуется процедурной текстурой (белый ромб с тёмной обводкой), цвет
// задаётся тинтом UImage. В проектном VR-виджете тонмап/экспозиция сцены
// растягивают тинт (замерено в этом проекте: display ≈ 1.687 * T^0.787),
// поэтому цвет на экране подбирается обратной функцией — иначе зелёный/жёлтый
// выглядят пересвеченными (та же поправка, что в меню SAO).

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Hostility/HostilityTypes.h"
#include "SaoHostilityMarkerWidget.generated.h"

class UImage;
class UCanvasPanel;
class UTexture2D;

UCLASS()
class SAO_VR_API USaoHostilityMarkerWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	USaoHostilityMarkerWidget(const FObjectInitializer& ObjectInitializer);

	/** Сторона квадрата канвы в пикселях (мировая сторона ромба = CanvasSize * масштаб компонента). */
	static constexpr float CanvasSize = 128.0f;

	virtual TSharedRef<SWidget> RebuildWidget() override;

	/** Показать цвет состояния (тинт с поправкой на тонмап). */
	void SetMarkerColor(ESaoHostilityColor NewColor);

	UFUNCTION(BlueprintPure, Category = "Hostility")
	ESaoHostilityColor GetMarkerColor() const { return MarkerColor; }

	/** Цвет, который должен получиться на экране (sRGB 0..1) — по нему сверяется SelfTest. */
	static FLinearColor GetScreenColor(ESaoHostilityColor Color);

	/** Тинт для мир-виджета: обратная функция к измеренному профилю отображения. */
	static FLinearColor GetWidgetTint(ESaoHostilityColor Color);

protected:
	void BuildTree();
	static UTexture2D* MakeDiamondTexture(UObject* Outer, int32 Size);

	UPROPERTY()
	TObjectPtr<UCanvasPanel> RootCanvas = nullptr;

	UPROPERTY()
	TObjectPtr<UImage> DiamondImage = nullptr;

	UPROPERTY()
	TObjectPtr<UTexture2D> DiamondTexture = nullptr;

	ESaoHostilityColor MarkerColor = ESaoHostilityColor::Green;

	bool bTreeBuilt = false;
};