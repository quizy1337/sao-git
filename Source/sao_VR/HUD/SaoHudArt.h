// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UTexture2D;

/**
 * Процедурная графика HUD'а здоровья.
 *
 * Ни одного импортированного битмапа: все маски рисуются в коде, как art меню
 * (SaoMenuArt). Текстуры — белые маски с альфой, поэтому цвет задаётся тинтом
 * UImage и один и тот же бар перекрашивается в зелёный/жёлтый/красный без
 * пересоздания ассетов.
 *
 * Форма полосы повторяет референс: сверху сплошная кромка, слева толстая часть,
 * справа — тонкий хвост со срезом-скосом. Ступенька начинается на StepRatio
 * длины; всё вместе читается как одна HP-полоса.
 */
namespace SaoHudArt
{
	/** Размер текстуры полосы; на экране она растягивается до BarWidth x BarHeight. */
	static constexpr int32 BarTextureWidth = 1024;
	static constexpr int32 BarTextureHeight = 96;

	/** Белая маска силуэта полосы (альфа = форма). */
	SAO_VR_API UTexture2D* MakeBarShapeTexture(UObject* Outer);

	/** Та же форма, но альфа темнеет к верху — мягкий градиент заливки. */
	SAO_VR_API UTexture2D* MakeBarShadeTexture(UObject* Outer);

	/** Тёмная внутренняя канавка между светлой кромкой и заливкой полосы. */
	SAO_VR_API UTexture2D* MakeBarFrameTexture(UObject* Outer);

	/** Светлая внешняя кромка по периметру полосы (как в SAO HUD). */
	SAO_VR_API UTexture2D* MakeBarRimTexture(UObject* Outer);

	/** Сплошная белая подложка (для вспомогательных элементов). */
	SAO_VR_API UTexture2D* MakePanelTexture(UObject* Outer);

	/** Белая подложка с горизонтальным затуханием альфы к правому краю. */
	SAO_VR_API UTexture2D* MakePanelGradientTexture(UObject* Outer, int32 Width = 512, int32 Height = 128);

	/**
	 * Отдельная левая плашка HUD с выемкой по левой кромке (под белый «+»-бейдж).
	 * Отделена от основной панели прозрачным зазором.
	 */
	SAO_VR_API UTexture2D* MakeLeftCapTexture(UObject* Outer, int32 Width = 184, int32 Height = 392);

	/**
	 * Основная панель HUD: L-образный силуэт с вырезом снизу-справа под ячейки
	 * HP/LV и плавным горизонтальным затуханием альфы от 1.0 слева до 0.0 справа.
	 */
	SAO_VR_API UTexture2D* MakeMainPanelTexture(UObject* Outer, int32 Width = 1500, int32 Height = 196);

	/**
	 * Скруглённая ячейка (под числа HP или LV) с тем же горизонтальным затуханием
	 * альфы на участке [FadeStartT .. FadeEndT] общей ширины панели.
	 */
	SAO_VR_API UTexture2D* MakeFadedRoundedBoxTexture(UObject* Outer, int32 Width, int32 Height,
		float CornerRadiusPx, float FadeStartT, float FadeEndT);

	/** Белый скруглённый квадрат под иконку «+». */
	SAO_VR_API UTexture2D* MakeRoundedSquareTexture(UObject* Outer, int32 Size = 128, float CornerRatio = 0.24f);

	/** Тонкий контур того же квадрата (отдельный тинт, чтобы не красить заливку). */
	SAO_VR_API UTexture2D* MakeRoundedSquareOutlineTexture(UObject* Outer, int32 Size = 128, float CornerRatio = 0.24f, float Thickness = 2.0f);

	/** Белая маска плюса. */
	SAO_VR_API UTexture2D* MakePlusTexture(UObject* Outer, int32 Size = 96);

	/** Мягкая тень под иконкой. */
	SAO_VR_API UTexture2D* MakeSoftShadowTexture(UObject* Outer, int32 Size = 128, float CornerRatio = 0.24f);

	/**
	 * Компенсация двойной гаммы мирового виджета (WidgetComponent в мире UE
	 * кодирует тинт дважды). На вход — желаемый sRGB-цвет, на выход — линейный
	 * тинт, который после двойного кодирования даёт ровно этот sRGB.
	 * Эмпирически проверено на меню (янтарь 230/132/0 совпадает на захвате).
	 */
	SAO_VR_API FLinearColor WorldWidgetColor(const FLinearColor& SrgbColor);
}