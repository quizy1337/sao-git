// Copyright Epic Games, Inc. All Rights Reserved.
//
// Меню зеркала: та же визуальная грамматика, что у главного VR-меню
// (USaoVRMenuWidget / USaoMenuWidget): белые диски с тонким серым кольцом,
// янтарная подсветка выбранного, никаких текстур-иконок — только код.
//
// Отличие: справа от рельса категорий лежит панель с элементами настройки
// (кружки выбора тела/причёски и квадратные свотчи цвета). Вся геометрия
// задаётся здесь и переиспользуется актором зеркала для попадания пальцем —
// площадь касания не может разъехаться с нарисованным элементом.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Avatar/SaoAvatarTypes.h"
#include "SaoMirrorMenuWidget.generated.h"

class UTexture2D;

/** Прямоугольник элемента в пикселях канвы (1 px == 1 мм на плоскости зеркала). */
struct FSaoMirrorElement
{
	FVector2f Center = FVector2f::ZeroVector;
	FVector2f Size = FVector2f(88.0f, 88.0f);
	bool bRound = true;
};

UCLASS()
class SAO_VR_API USaoMirrorMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Пять категорий: тело, кожа, волосы, глаза, одежда. */
	static constexpr int32 CategoryCount = 5;
	static constexpr float CanvasW = 1024.0f;
	static constexpr float CanvasH = 1024.0f;

	/** Радиус нарисованного диска категории (px). */
	static constexpr float CategoryRadiusPx = 46.0f;

	/** Радиус элемента на панели (px). */
	static constexpr float ElementRadiusPx = 38.0f;

	/** Сторона квадратного свотча (px). */
	static constexpr float SwatchSizePx = 56.0f;

	/** Центр категории Index на рельсе. */
	static FVector2f CategoryCenter(int32 Index);

	/** Элементы страницы категории: геометрия для отрисовки и для попадания пальцем. */
	static void GetElements(int32 Category, TArray<FSaoMirrorElement>& Out);

	/** Сколько цветовых свотчей у категории (0 — нет). */
	static int32 GetSwatchCount(int32 Category);

	/** Центр свотча Index для категории. */
	static FVector2f SwatchCenter(int32 Category, int32 Index);

	/** Палитра свотчей категории (кожа/волосы/глаза) — та же, что применяет актор. */
	static const TArray<FLinearColor>& GetSwatchPalette(int32 Category);

	/** Имя категории для подписи. */
	static const TCHAR* GetCategoryLabel(int32 Index);

	/** Текущее состояние из подсистемы (для янтаря и свотчей). */
	void SetAppearance(const FSaoAvatarAppearance& InAppearance);
	const FSaoAvatarAppearance& GetAppearance() const { return Appearance; }

	void SetActiveCategory(int32 Index);
	int32 GetActiveCategory() const { return ActiveCategory; }

	/** Нажатый элемент: подсветка янтарём (Category/Element, -1 — нет). */
	void SetPressed(int32 Category, int32 Element);

	/** Пульс нажатия (0..1), чтобы подсветка не была статичной. */
	void SetPressStrength(float InStrength);

	/** Открытие/закрытие панели (альфа 0..1). */
	void SetPanelAlpha(float InAlpha);
	float GetPanelAlpha() const { return PanelAlpha; }

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	/** Круглый диск с кольцом, как в главном меню (белый/янтарный). */
	void DrawDisc(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Center, float RadiusPx, const FLinearColor& Tint, float GlowAlpha) const;

	/** Квадратный свотч цвета. */
	void DrawSwatch(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Center, float SizePx, const FLinearColor& Color, bool bSelected) const;

	void DrawLabel(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		const FVector2f& Center, const FString& Text, float Scale, const FLinearColor& Color) const;

	void EnsureBrushes();

	FSaoAvatarAppearance Appearance;
	int32 ActiveCategory = 0;
	int32 PressedCategory = INDEX_NONE;
	int32 PressedElement = INDEX_NONE;
	float PressStrength = 0.0f;
	float PanelAlpha = 0.0f;

	FSlateBrush DiscBrush;
	FSlateBrush RingBrush;
	FSlateBrush GlowBrush;
	FSlateBrush PanelBrush;
	bool bBrushesReady = false;
};