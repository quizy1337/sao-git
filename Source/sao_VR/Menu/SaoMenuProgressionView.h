// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Progression/SaoProgressionTypes.h"
#include "Styling/SlateBrush.h"
#include "SaoMenuProgressionView.generated.h"

class UTexture2D;

/** Процедурная графика окна аватара и меню прокачки (ни одного импортированного битмапа). */
namespace SaoMenuAvatarArt
{
	/**
	 * SAO-карточка аватара как на референсе: рамка, шапка с именем, силуэт с отражением,
	 * 12 узлов на тонких выносах и нижний разделитель под кнопку подтверждения.
	 */
	SAO_VR_API UTexture2D* MakeAvatarCardTexture(UObject* Outer, int32 Width = 560, int32 Height = 560);

	/** Треугольный указатель: bPointRight — остриё вправо (окно слева от рельса). */
	SAO_VR_API UTexture2D* MakePointerTriangleTexture(UObject* Outer, int32 Width = 24, int32 Height = 44, bool bPointRight = true);
}

namespace SaoMenuProgArt
{
	/** Тёмная матовая панель меню прокачки с рамкой и уголками. */
	SAO_VR_API UTexture2D* MakePanelTexture(UObject* Outer, int32 Width = 780, int32 Height = 400);

	/** Белая скруглённая плашка (кнопка UPGRADE), растягивается под нужный размер. */
	SAO_VR_API UTexture2D* MakeRoundedRectTexture(UObject* Outer, int32 Width = 256, int32 Height = 72, float CornerPx = 12.0f);
}

/**
 * Векторный слой графа прокачки.
 *
 * Рисует панель, голографический вьюпорт с орбитальными кольцами, связи узлов
 * (с бегущими импульсами к выбранному узлу), дугу EXP вокруг ядра, сегментные
 * индикаторы рангов и карточку инспектора. Иконки и текст лежат сверху обычными
 * UMG-элементами в родительской канве.
 */
UCLASS()
class SAO_VR_API USaoProgGraphLayerWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	static constexpr float PanelW = 1040.0f;
	static constexpr float PanelH = 800.0f;

	/** Центр области графа в координатах канвы сао-меню (0,0 — центр панели). */
	static constexpr float GraphCenterX = -360.0f;
	static constexpr float GraphCenterY = 20.0f;

	/** Центр карточки инспектора в координатах канвы. */
	static constexpr float InspectorCenterX = 540.0f;
	static constexpr float InspectorCenterY = 20.0f;
	static constexpr float InspectorW = 420.0f;
	static constexpr float InspectorH = 700.0f;

	void SetViewState(
		const FSaoProgressionViewModel& InModel,
		int32 InSelectedNode,
		int32 InPressedNode,
		float InAlpha,
		float InAnimTime,
		float InUpgradeFlash,
		bool bInCanUpgradeSelected);

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	void EnsureBrushes();
	void DrawBox(FSlateWindowElementList& Out, uint32 Layer, const FGeometry& Geometry,
		const FVector2f& TopLeft, const FVector2f& Size, const FLinearColor& Color) const;
	void DrawCircle(FSlateWindowElementList& Out, uint32 Layer, const FGeometry& Geometry,
		const FVector2f& Center, float RadiusPx, const FLinearColor& Color) const;
	void DrawPolyline(FSlateWindowElementList& Out, uint32 Layer, const FGeometry& Geometry,
		const TArray<FVector2f>& Points, const FLinearColor& Color, float Thickness) const;
	void DrawCircleOutline(FSlateWindowElementList& Out, uint32 Layer, const FGeometry& Geometry,
		const FVector2f& Center, float RadiusPx, const FLinearColor& Color, float Thickness) const;
	void DrawArc(FSlateWindowElementList& Out, uint32 Layer, const FGeometry& Geometry,
		const FVector2f& Center, float RadiusPx, float StartDeg, float EndDeg,
		const FLinearColor& Color, float Thickness) const;
	static FLinearColor BranchColor(ESaoProgressionBranch Branch);

	FSaoProgressionViewModel ViewModel;
	int32 SelectedNode = 1;
	int32 PressedNode = INDEX_NONE;
	float PanelAlpha = 0.0f;
	float AnimTime = 0.0f;
	float UpgradeFlash = 0.0f;
	bool bCanUpgradeSelected = false;

	UPROPERTY(Transient) TObjectPtr<UTexture2D> WhiteTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> CircleTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> PanelTexture;
	FSlateBrush WhiteBrush;
	FSlateBrush CircleBrush;
	FSlateBrush PanelBrush;
	bool bBrushesReady = false;
};