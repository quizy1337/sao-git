// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UTexture2D;

/** Режим центрированного модального диалога (O / X или уведомление). */
enum class ESaoMenuDialogMode : uint8
{
	None = 0,
	Logout,
	CreateParty,
	PartyCreatedInfo,
	PartyDetails,
	DisbandParty
};

/**
 * Процедурная графика дополнительных окон и плашек SAO-меню
 * (по видео-референсу 4548.mp4: левые карточки, круглая карта Айнкрада,
 *  красная гексагональная плашка «Not implemented», рамки подменю 3–4 уровней,
 *  указатель курсора и поле ввода).
 */
namespace SaoMenuPanelsArt
{
	/** Перевести целевой цвет sRGB (0..1) в тинт/значения с учётом тонмаппинга мировых виджетов UE. */
	SAO_VR_API FLinearColor SrgbToTint(float R, float G, float B);

	/** Белая карточка слева от рельса (Party / Map / QuestList) с рамкой и шапочным разделителем. */
	SAO_VR_API UTexture2D* MakeLeftPanelTexture(UObject* Outer, int32 Width = 560, int32 Height = 560,
		float HeaderY = 72.0f, float FooterY = -1.0f);

	/** Круглая стилизованная карта Town of Beginnings с дорогами, парками, водой и виньеткой. */
	SAO_VR_API UTexture2D* MakeAincradMapTexture(UObject* Outer, int32 Size = 512);

	/** Жёлто-белый треугольник/метка игрока на карте. */
	SAO_VR_API UTexture2D* MakePlayerMarkerTexture(UObject* Outer, int32 Size = 64);

	/** Красная полупрозрачная гексагональная плашка с сотами по краям (Not implemented). */
	SAO_VR_API UTexture2D* MakeAlertHexBannerTexture(UObject* Outer, int32 Width = 960, int32 Height = 320);

	/** Рамка + тонкие горизонтальные разделители для подменю на N строк. */
	SAO_VR_API UTexture2D* MakeSubCardFrameRowsTexture(UObject* Outer, int32 Width, int32 RowHeight, int32 RowCount);

	/** Курсор-треугольник с тёмной обводкой и точкой у острия (смотрит влево). */
	SAO_VR_API UTexture2D* MakeCursorArrowTexture(UObject* Outer, int32 Width = 44, int32 Height = 44);

	/** Тонкое поле ввода текста для Create Party. */
	SAO_VR_API UTexture2D* MakeInputBoxTexture(UObject* Outer, int32 Width = 480, int32 Height = 58);

	/** Иконка-спрайт под кнопку в нижней части карты (Zoom In / Reset / Zoom Out). */
	SAO_VR_API UTexture2D* MakeMapBtnGlyphTexture(UObject* Outer, int32 Size, int32 Mode /*0=+, 1=reset, 2=-*/);

	/** Белый глиф для кнопок действия на строке предмета (Mode: 0=Play ▶, 1=Preview 🔍, 2=Delete ✖). */
	SAO_VR_API UTexture2D* MakeActionGlyphTexture(UObject* Outer, int32 Size, int32 Mode);
}
