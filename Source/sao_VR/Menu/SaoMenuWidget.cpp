// Copyright Epic Games, Inc. All Rights Reserved.

#include "Menu/SaoMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Menu/SaoMenuPanelsView.h"
#include "Menu/SaoMenuProgressionView.h"
#include "Misc/DateTime.h"
#include "Progression/SaoProgressionSubsystem.h"
#include "Styling/CoreStyle.h"

namespace
{
	// Тайминги из Unity-реализации (VRMenuController): slide = 0.38/3, шаг = 0.2/3.
	constexpr float kSlideTime = 0.38f / 3.0f;
	constexpr float kStagger = 0.2f / 3.0f;
	// spawnY = +140 в Unity: там ось Y холста смотрит ВВЕРХ, поэтому кружок стартует
	// ВЫШЕ своей точки. В UMG ось Y смотрит вниз — тот же подъём требует минуса,
	// иначе кружки выезжают снизу и меню собирается снизу вверх.
	constexpr float kSpawnOffsetY = -140.0f;
	constexpr float kGroupFade = 0.04f;
	constexpr float kPressFade = 0.07f;          // pressFade из Unity
	// Скорость переезда выбранного кружка на верхнюю позицию (FInterpTo).
	constexpr float kSelectSpeed = 14.0f;

	// Цвета — из спрайтов Unity-проекта (Assets/UI/Icons/*.png), пересчитанные из sRGB
	// в линейное пространство, в котором UMG умножает тинт на текстуру:
	//   покой:     диск sRGB (245,245,247) белый, иконка sRGB  ~(140,143,153) серая;
	//   нажатие:   диск sRGB (230,132,0) — тот самый янтарь из референса,
	//              иконка светлее диска, sRGB (231,160,70), как в спрайте profile.png.
	//
	// ВАЖНО: мир-виджет в UE проходит через экспозицию и тонмап сцены, поэтому тинт
	// linear T показывается примерно как display_linear = 1.687 * T^0.787 (снято
	// замерами по кадрам PIE). Функция подбирает тинт так, чтобы НА ЭКРАНЕ получился
	// ровно цвет спрайта Unity. Без этой поправки янтарь выходил пересвеченным
	// жёлтым (250,195,16) с блумом — кнопка "светилась" вместо смены цвета.
	FLinearColor SrgbToWidgetTint(float R, float G, float B)
	{
		auto Solve = [](float C)
		{
			// display sRGB -> linear, затем обратная подгонка к тинту
			const float Lin = C <= 0.04045f ? C / 12.92f : FMath::Pow((C + 0.055f) / 1.055f, 2.4f);
			return Lin <= 0.0f ? 0.0f : FMath::Pow(Lin / 1.687f, 1.0f / 0.787f);
		};
		return FLinearColor(Solve(R), Solve(G), Solve(B), 1.0f);
	}

	const FLinearColor kDiscIdle(0.9126f, 0.9126f, 0.9301f, 1.0f);
	const FLinearColor kIconIdle(0.2582f, 0.2705f, 0.3185f, 1.0f);
	const FLinearColor kSubGlassIdle = kDiscIdle;
	// Тёмно-серый бейдж и чистая белая иконка в покое; мягкий белый бейдж без блума при выборе.
	const FLinearColor kSubBadgeIdleDisc = SrgbToWidgetTint(68.0f / 255.0f, 70.0f / 255.0f, 76.0f / 255.0f);
	const FLinearColor kSubBadgeSelectedDisc(0.82f, 0.82f, 0.84f, 1.0f);
	constexpr float kSubSlideTime = 0.14f;
	constexpr float kSubStagger = 0.045f;
	constexpr float kSubSlideOffsetX = -32.0f;
	// Невыбранные кружки рельса остаются рабочими, но заметно притухают (quizy).
	constexpr float kUnselectedAlpha = 0.35f;
}

USaoMenuWidget::USaoMenuWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ButtonDiscs.SetNum(ButtonCount);
	ButtonIcons.SetNum(ButtonCount);
	ButtonSlots.SetNum(ButtonCount);
	IconTextures.SetNum(ButtonCount);
	SubItemPanels.SetNum(SubItemCount);
	SubItemSlots.SetNum(SubItemCount);
	SubBadgeDiscs.SetNum(SubItemCount);
	SubBadgeDiscSlots.SetNum(SubItemCount);
	SubBadgeIcons.SetNum(SubItemCount);
	SubBadgeIconSlots.SetNum(SubItemCount);
	SubItemLabels.SetNum(SubItemCount);
	SubItemLabelSlots.SetNum(SubItemCount);
	SubBadgeIconTextures.SetNum(ButtonCount * SubItemCount);

	MapBtnGlyphTextures.SetNum(MapButtonCount);
	MapBtnBgImages.SetNum(MapButtonCount);
	MapBtnBgSlots.SetNum(MapButtonCount);
	MapBtnIcons.SetNum(MapButtonCount);
	MapBtnIconSlots.SetNum(MapButtonCount);
	MapBtnLabels.SetNum(MapButtonCount);
	MapBtnLabelSlots.SetNum(MapButtonCount);

	Sub3FrameTextures.SetNum(Sub3MaxCount + 1);
	Sub3Panels.SetNum(Sub3MaxCount);
	Sub3Slots.SetNum(Sub3MaxCount);
	Sub3BadgeDiscs.SetNum(Sub3MaxCount);
	Sub3BadgeDiscSlots.SetNum(Sub3MaxCount);
	Sub3BadgeIcons.SetNum(Sub3MaxCount);
	Sub3BadgeIconSlots.SetNum(Sub3MaxCount);
	Sub3Labels.SetNum(Sub3MaxCount);
	Sub3LabelSlots.SetNum(Sub3MaxCount);
	Sub3ActionBgs.SetNum(Sub3ActionCount);
	Sub3ActionBgSlots.SetNum(Sub3ActionCount);
	Sub3ActionIcons.SetNum(Sub3ActionCount);
	Sub3ActionIconSlots.SetNum(Sub3ActionCount);

	Sub4FrameTextures.SetNum(Sub4MaxCount + 1);
	Sub4Panels.SetNum(Sub4MaxCount);
	Sub4Slots.SetNum(Sub4MaxCount);
	Sub4BadgeDiscs.SetNum(Sub4MaxCount);
	Sub4BadgeDiscSlots.SetNum(Sub4MaxCount);
	Sub4BadgeIcons.SetNum(Sub4MaxCount);
	Sub4BadgeIconSlots.SetNum(Sub4MaxCount);
	Sub4Labels.SetNum(Sub4MaxCount);
	Sub4LabelSlots.SetNum(Sub4MaxCount);
}

TSharedRef<SWidget> USaoMenuWidget::RebuildWidget()
{
	if (!bTreeBuilt)
	{
		BuildTree();
		bTreeBuilt = true;
	}
	return Super::RebuildWidget();
}

UTexture2D* USaoMenuWidget::MakeDiscTexture(int32 Size)
{
	UTexture2D* Texture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = true;
	Texture->Filter = TF_Bilinear;

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	const float Center = (Size - 1) * 0.5f;
	// Клетка текстуры покрывает кольцо целиком: 2 * RingOuterPx пикселей канвы (130 px).
	// Внутри: диск 108 px (радиус 54), зазор 8 мм, кольцо 3 мм (радиусы 62 и 65 px).
	const float TexPerCanvas = Size / (RingOuterPx * 2.0f);
	const float DiscR = DiscRadiusPx * TexPerCanvas;
	const float RingIn = RingInnerPx * TexPerCanvas;
	const float RingOut = RingOuterPx * TexPerCanvas;
	// Кольцо в текстуре серое: цвет кнопки (белый/янтарь) приходит тинтом, кольцо
	// просто темнее, иначе на светлом фоне его не видно.
	constexpr float kRingGrey = 0.72f;

	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const float Dist = FMath::Sqrt(FMath::Square(X - Center) + FMath::Square(Y - Center));
			const bool bInRingBand = Dist > DiscR;

			float Value;
			float Alpha;
			if (bInRingBand)
			{
				// Кольцо: оба края сглажены в один тексель. Между соседними кольцами
				// теперь есть зазор, поэтому жёсткая внешняя кромка не нужна.
				Value = kRingGrey;
				Alpha = FMath::Clamp((RingOut - Dist) / 1.0f, 0.0f, 1.0f) *
					FMath::Clamp((Dist - RingIn) / 1.0f, 0.0f, 1.0f);
			}
			else
			{
				Alpha = FMath::Clamp((DiscR - Dist) / 1.5f, 0.0f, 1.0f);
				// мягкое затемнение к краю диска и тонкая обводка, как в спрайте Unity
				const float Norm = Dist / FMath::Max(DiscR, 1.0f);
				const float Rim = FMath::Clamp((0.94f - Norm) / 0.05f, 0.0f, 1.0f);
				Value = 1.0f - 0.06f * Norm - 0.05f * (1.0f - Rim);
			}

			const int32 Index = (Y * Size + X) * 4;
			Data[Index + 0] = static_cast<uint8>(Value * 255.0f);
			Data[Index + 1] = static_cast<uint8>(Value * 255.0f);
			Data[Index + 2] = static_cast<uint8>(Value * 255.0f);
			Data[Index + 3] = static_cast<uint8>(255.0f * Alpha);
		}
	}
	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* USaoMenuWidget::MakeSubItemTexture(int32 Width, int32 Height)
{
	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = true;
	Texture->Filter = TF_Bilinear;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	if (!Data)
	{
		Mip.BulkData.Unlock();
		return nullptr;
	}

	const float HalfW = Width * 0.5f;
	const float HalfH = Height * 0.5f;
	constexpr float Margin = 0.5f;

	for (int32 Y = 0; Y < Height; ++Y)
	{
		const float V = static_cast<float>(Y) / FMath::Max(Height - 1, 1);
		const float EdgeY = FMath::Clamp((HalfH - Margin - FMath::Abs((Y + 0.5f) - HalfH)) / 1.0f, 0.0f, 1.0f);
		for (int32 X = 0; X < Width; ++X)
		{
			const float EdgeX = FMath::Clamp((HalfW - Margin - FMath::Abs((X + 0.5f) - HalfW)) / 1.0f, 0.0f, 1.0f);
			// Строгий прямоугольник для стык-в-стык карточки без щелей.
			const float EdgeAlpha = FMath::Min(EdgeX, EdgeY);
			const float TopSheen = FMath::Pow(1.0f - V, 2.0f) * 0.03f;
			const float Alpha = EdgeAlpha;
			const float Brightness = FMath::Clamp(0.95f + TopSheen, 0.0f, 1.0f);

			const int32 Index = (Y * Width + X) * 4;
			const uint8 C = static_cast<uint8>(Brightness * 255.0f + 0.5f);
			Data[Index + 0] = C;
			Data[Index + 1] = C;
			Data[Index + 2] = C;
			Data[Index + 3] = static_cast<uint8>(Alpha * 255.0f + 0.5f);
		}
	}

	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* USaoMenuWidget::MakeSubCardFrameTexture(int32 Width, int32 Height)
{
	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = true;
	Texture->Filter = TF_Bilinear;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	if (!Data)
	{
		Mip.BulkData.Unlock();
		return nullptr;
	}

	const float Div1Y = Height / 3.0f;
	const float Div2Y = (Height * 2.0f) / 3.0f;
	constexpr float BorderPx = 2.0f;
	constexpr float DividerHalfPx = 1.0f;

	for (int32 Y = 0; Y < Height; ++Y)
	{
		const float Py = Y + 0.5f;
		const bool bBorderY = (Py <= BorderPx) || (Py >= Height - BorderPx);
		const bool bDivider = (FMath::Abs(Py - Div1Y) <= DividerHalfPx) || (FMath::Abs(Py - Div2Y) <= DividerHalfPx);
		for (int32 X = 0; X < Width; ++X)
		{
			const float Px = X + 0.5f;
			const bool bBorderX = (Px <= BorderPx) || (Px >= Width - BorderPx);
			const float Alpha = (bBorderX || bBorderY || bDivider) ? 0.85f : 0.0f;

			const int32 Index = (Y * Width + X) * 4;
			Data[Index + 0] = 155;
			Data[Index + 1] = 150;
			Data[Index + 2] = 145;
			Data[Index + 3] = static_cast<uint8>(Alpha * 255.0f);
		}
	}

	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* USaoMenuWidget::MakePointerTriangleTexture(int32 Width, int32 Height)
{
	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = true;
	Texture->Filter = TF_Bilinear;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	if (!Data)
	{
		Mip.BulkData.Unlock();
		return nullptr;
	}

	const float HalfH = Height * 0.5f;
	for (int32 Y = 0; Y < Height; ++Y)
	{
		const float Py = FMath::Abs((Y + 0.5f) - HalfH) / FMath::Max(HalfH - 1.0f, 1.0f);
		for (int32 X = 0; X < Width; ++X)
		{
			// Остриё влево (X = 0 -> половина высоты 0, X = Width -> полная высота).
			const float U = (X + 0.5f) / static_cast<float>(Width);
			const float Dist = (U - Py) * Width;
			const float Alpha = FMath::Clamp(Dist / 1.5f, 0.0f, 1.0f);
			const int32 Index = (Y * Width + X) * 4;
			Data[Index + 0] = 248;
			Data[Index + 1] = 248;
			Data[Index + 2] = 248;
			Data[Index + 3] = static_cast<uint8>(Alpha * 255.0f + 0.5f);
		}
	}

	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* USaoMenuWidget::MakeSolidCircleTexture(int32 Size)
{
	UTexture2D* Texture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = true;
	Texture->Filter = TF_Bilinear;

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	if (!Data)
	{
		Mip.BulkData.Unlock();
		return nullptr;
	}

	const float Center = (Size - 1) * 0.5f;
	const float Radius = Center - 1.5f;
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const float Dist = FMath::Sqrt(FMath::Square(X - Center) + FMath::Square(Y - Center));
			const float Alpha = FMath::Clamp((Radius - Dist) / 1.5f, 0.0f, 1.0f);
			const int32 Index = (Y * Size + X) * 4;
			Data[Index + 0] = 255;
			Data[Index + 1] = 255;
			Data[Index + 2] = 255;
			Data[Index + 3] = static_cast<uint8>(Alpha * 255.0f + 0.5f);
		}
	}

	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* USaoMenuWidget::LoadSubBadgeIconTexture(int32 ButtonIndex, int32 SubIndex)
{
	// Набор 5x3 под каждый раздел главного рельса (Settings = tools, question, logout — как на референсе).
	static const TCHAR* Paths[ButtonCount][SubItemCount] = {
		{ TEXT("/Game/Menu/Textures/T_Pack_knife.T_Pack_knife"),
		  TEXT("/Game/Menu/Textures/T_Pack_bag.T_Pack_bag"),
		  TEXT("/Game/Menu/Textures/T_Pack_person.T_Pack_person") },
		{ TEXT("/Game/Menu/Textures/T_Pack_users.T_Pack_users"),
		  TEXT("/Game/Menu/Textures/T_Pack_user-add.T_Pack_user-add"),
		  TEXT("/Game/Menu/Textures/T_Pack_flag.T_Pack_flag") },
		{ TEXT("/Game/Menu/Textures/T_Pack_chat.T_Pack_chat"),
		  TEXT("/Game/Menu/Textures/T_Pack_messages.T_Pack_messages"),
		  TEXT("/Game/Menu/Textures/T_Pack_pencil.T_Pack_pencil") },
		{ TEXT("/Game/Menu/Textures/T_Pack_file-edit.T_Pack_file-edit"),
		  TEXT("/Game/Menu/Textures/T_Pack_map.T_Pack_map"),
		  TEXT("/Game/Menu/Textures/T_Pack_radar.T_Pack_radar") },
		{ TEXT("/Game/Menu/Textures/T_Pack_tools.T_Pack_tools"),
		  TEXT("/Game/Menu/Textures/T_Pack_question.T_Pack_question"),
		  TEXT("/Game/Menu/Textures/T_Pack_logout.T_Pack_logout") },
	};
	if (ButtonIndex < 0 || ButtonIndex >= ButtonCount || SubIndex < 0 || SubIndex >= SubItemCount)
	{
		return nullptr;
	}
	return LoadObject<UTexture2D>(nullptr, Paths[ButtonIndex][SubIndex]);
}

UTexture2D* USaoMenuWidget::MakeConfirmDialogBgTexture(int32 Width, int32 Height)
{
	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = true;
	Texture->Filter = TF_Bilinear;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	if (!Data)
	{
		Mip.BulkData.Unlock();
		return nullptr;
	}

	// Доли зон: 26 % белая шапка, 37 % серая полупрозрачная середина, 37 % белый низ.
	const float HeaderEnd = Height * 0.26f;
	const float MidEnd = Height * 0.63f;
	constexpr float BorderPx = 2.0f;
	constexpr float DividerHalfPx = 1.0f;

	for (int32 Y = 0; Y < Height; ++Y)
	{
		const float Py = Y + 0.5f;
		const bool bBorderY = (Py <= BorderPx) || (Py >= Height - BorderPx);
		const bool bDivider = (FMath::Abs(Py - HeaderEnd) <= DividerHalfPx) || (FMath::Abs(Py - MidEnd) <= DividerHalfPx);
		const bool bInMid = (Py > HeaderEnd) && (Py < MidEnd);

		for (int32 X = 0; X < Width; ++X)
		{
			const float Px = X + 0.5f;
			const bool bBorderX = (Px <= BorderPx) || (Px >= Width - BorderPx);

			uint8 R = 242;
			uint8 G = 243;
			uint8 B = 245;
			uint8 A = 250;

			if (bBorderX || bBorderY || bDivider)
			{
				R = 165;
				G = 168;
				B = 172;
				A = 225;
			}
			else if (bInMid)
			{
				// Полупрозрачная серая полоса в основном окне (как на референсе Invite).
				R = 165;
				G = 168;
				B = 172;
				A = 165;
			}

			const int32 Index = (Y * Width + X) * 4;
			Data[Index + 0] = B;
			Data[Index + 1] = G;
			Data[Index + 2] = R;
			Data[Index + 3] = A;
		}
	}

	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* USaoMenuWidget::MakeConfirmCircleButtonTexture(int32 Size, bool bCross)
{
	UTexture2D* Texture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = true;
	Texture->Filter = TF_Bilinear;

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	if (!Data)
	{
		Mip.BulkData.Unlock();
		return nullptr;
	}

	const float Center = (Size - 1) * 0.5f;
	const float OuterR = Center - 2.0f;
	const float RingInR = OuterR - 4.5f;
	const float InnerR = RingInR - 3.5f;

	for (int32 Y = 0; Y < Size; ++Y)
	{
		const float Dy = Y - Center;
		for (int32 X = 0; X < Size; ++X)
		{
			const float Dx = X - Center;
			const float Dist = FMath::Sqrt(Dx * Dx + Dy * Dy);

			const float RingAlpha = FMath::Clamp((OuterR - Dist) / 1.5f, 0.0f, 1.0f) *
				FMath::Clamp((Dist - RingInR) / 1.5f, 0.0f, 1.0f);
			const float DiscAlpha = FMath::Clamp((InnerR - Dist) / 1.5f, 0.0f, 1.0f);
			const float ShapeAlpha = FMath::Max(RingAlpha, DiscAlpha);

			// Вырезаем O / X до белого фона диалога (при тонировании основы в синий/красный).
			float GlyphMask = 0.0f;
			if (bCross)
			{
				const float ArmLen = InnerR * 0.45f;
				const float Stroke = InnerR * 0.14f;
				const float U = (Dx + Dy) * 0.70710678f;
				const float V = (Dx - Dy) * 0.70710678f;
				const float D1 = FMath::Max(FMath::Abs(U) - ArmLen, FMath::Abs(V) - Stroke);
				const float D2 = FMath::Max(FMath::Abs(V) - ArmLen, FMath::Abs(U) - Stroke);
				const float CrossDist = FMath::Min(D1, D2);
				GlyphMask = FMath::Clamp((-CrossDist) / 1.4f, 0.0f, 1.0f);
			}
			else
			{
				const float OMid = InnerR * 0.42f;
				const float OHalfStroke = InnerR * 0.14f;
				const float ODist = FMath::Abs(Dist - OMid) - OHalfStroke;
				GlyphMask = FMath::Clamp((-ODist) / 1.4f, 0.0f, 1.0f);
			}

			const float FinalAlpha = ShapeAlpha * (1.0f - GlyphMask * 0.96f);

			const int32 Index = (Y * Size + X) * 4;
			Data[Index + 0] = 255;
			Data[Index + 1] = 255;
			Data[Index + 2] = 255;
			Data[Index + 3] = static_cast<uint8>(FinalAlpha * 255.0f + 0.5f);
		}
	}

	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

FText USaoMenuWidget::GetSubItemLabelText(int32 ButtonIndex, int32 SubIndex)
{
	static const TCHAR* Labels[ButtonCount][SubItemCount] = {
		{ TEXT("Equipment"), TEXT("Items"), TEXT("Skills") },
		{ TEXT("Party"), TEXT("Friends"), TEXT("Guild") },
		{ TEXT("Chat"), TEXT("Messages"), TEXT("Note") },
		{ TEXT("Quests"), TEXT("Field Map"), TEXT("Dungeon Map") },
		{ TEXT("Options"), TEXT("Help"), TEXT("Log Out (Save)") },
	};
	if (ButtonIndex < 0 || ButtonIndex >= ButtonCount || SubIndex < 0 || SubIndex >= SubItemCount)
	{
		return FText::GetEmpty();
	}
	return FText::FromString(Labels[ButtonIndex][SubIndex]);
}

void USaoMenuWidget::ApplySubMenuContentForButton(int32 ButtonIndex)
{
	if (ButtonIndex < 0 || ButtonIndex >= ButtonCount)
	{
		return;
	}
	for (int32 j = 0; j < SubItemCount; ++j)
	{
		const int32 FlatIndex = ButtonIndex * SubItemCount + j;
		if (SubBadgeIcons.IsValidIndex(j) && SubBadgeIcons[j] &&
			SubBadgeIconTextures.IsValidIndex(FlatIndex) && SubBadgeIconTextures[FlatIndex])
		{
			SubBadgeIcons[j]->SetBrushFromTexture(SubBadgeIconTextures[FlatIndex], false);
		}
		if (SubItemLabels.IsValidIndex(j) && SubItemLabels[j])
		{
			SubItemLabels[j]->SetText(GetSubItemLabelText(ButtonIndex, j));
		}
	}
}

UTexture2D* USaoMenuWidget::LoadIconTexture(int32 ButtonIndex)
{
	// Порядок как в Unity-билдере: profile, party, chat, map, settings.
	static const TCHAR* Paths[ButtonCount] = {
		TEXT("/Game/Menu/Textures/T_Icon_avatar.T_Icon_avatar"),
		TEXT("/Game/Menu/Textures/T_Icon_friends.T_Icon_friends"),
		TEXT("/Game/Menu/Textures/T_Icon_chat.T_Icon_chat"),
		TEXT("/Game/Menu/Textures/T_Icon_pin.T_Icon_pin"),
		TEXT("/Game/Menu/Textures/T_Icon_gear.T_Icon_gear"),
	};
	return Paths[ButtonIndex] ? LoadObject<UTexture2D>(nullptr, Paths[ButtonIndex]) : nullptr;
}

void USaoMenuWidget::BuildTree()
{
	DiscIdleTexture = MakeDiscTexture(256);
	for (int32 i = 0; i < ButtonCount; ++i)
	{
		IconTextures[i] = LoadIconTexture(i);
	}
	SubItemGlassTexture = MakeSubItemTexture(512, 128);
	SubCardFrameTexture = MakeSubCardFrameTexture(290, 204);
	SubPointerTexture = MakePointerTriangleTexture(32, 48);
	SubBadgeCircleTexture = MakeSolidCircleTexture(96);
	for (int32 i = 0; i < ButtonCount; ++i)
	{
		for (int32 j = 0; j < SubItemCount; ++j)
		{
			SubBadgeIconTextures[i * SubItemCount + j] = LoadSubBadgeIconTexture(i, j);
		}
	}
	ConfirmDialogBgTexture = MakeConfirmDialogBgTexture(700, 460);
	ConfirmAcceptTexture = MakeConfirmCircleButtonTexture(160, false);
	ConfirmCancelTexture = MakeConfirmCircleButtonTexture(160, true);

	RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
	WidgetTree->RootWidget = RootCanvas;

	// Тёмной подложки-рельса нет: остаются только белые кружки.

	// У всех слотов анкер (0.5, 0.5), значит Position — это СМЕЩЕНИЕ от центра холста,
	// а не абсолютная координата. Раньше сюда писали CenterX/CenterY и весь рельс уезжал
	// ровно на полкадра вправо, обрезаясь о край виджета.
	for (int32 i = 0; i < ButtonCount; ++i)
	{
		// Кольцо нарисовано в самой текстуре кнопки (см. MakeDiscTexture), поэтому
		// отдельных элементов на кольцо нет: клетка 130 px, диск 108 px, кольцо 62..65 px.
		UImage* Disc = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(),
			*FString::Printf(TEXT("Disc%d"), i));
		if (DiscIdleTexture)
		{
			Disc->SetBrushFromTexture(DiscIdleTexture, false);
		}
		Disc->SetColorAndOpacity(kDiscIdle);
		Disc->SetVisibility(ESlateVisibility::HitTestInvisible);

		UCanvasPanelSlot* DiscSlot = RootCanvas->AddChildToCanvas(Disc);
		const float OffsetY = (i - 2) * ButtonPitch;
		if (DiscSlot)
		{
			DiscSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			DiscSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			DiscSlot->SetSize(FVector2D(RingOuterPx * 2.0f, RingOuterPx * 2.0f));
			DiscSlot->SetPosition(FVector2D(ButtonOffsetX, OffsetY));
			DiscSlot->SetAutoSize(false);
		}

		UImage* Icon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(),
			*FString::Printf(TEXT("Icon%d"), i));
		if (IconTextures.IsValidIndex(i) && IconTextures[i])
		{
			Icon->SetBrushFromTexture(IconTextures[i], false);
		}
		Icon->SetColorAndOpacity(kIconIdle);
		Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
		UCanvasPanelSlot* IconSlot = RootCanvas->AddChildToCanvas(Icon);
		if (IconSlot)
		{
			IconSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			IconSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			IconSlot->SetSize(FVector2D(ButtonSize * 0.52f, ButtonSize * 0.52f));
			IconSlot->SetPosition(FVector2D(ButtonOffsetX, OffsetY));
			IconSlot->SetAutoSize(false);
		}

		ButtonDiscs[i] = Disc;
		ButtonIcons[i] = Icon;
		ButtonSlots[i] = DiscSlot;
	}

	for (int32 j = 0; j < SubItemCount; ++j)
	{
		UImage* Panel = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(),
			*FString::Printf(TEXT("SubItemPanel%d"), j));
		if (SubItemGlassTexture)
		{
			Panel->SetBrushFromTexture(SubItemGlassTexture, false);
		}
		Panel->SetColorAndOpacity(kSubGlassIdle);
		Panel->SetRenderOpacity(0.0f);
		Panel->SetVisibility(ESlateVisibility::HitTestInvisible);

		UCanvasPanelSlot* PanelSlot = RootCanvas->AddChildToCanvas(Panel);
		const FVector2D Center = SubItemCenterCanvas(j);
		if (PanelSlot)
		{
			PanelSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			PanelSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			PanelSlot->SetSize(FVector2D(SubItemWidth, SubItemHeight));
			PanelSlot->SetPosition(Center);
			PanelSlot->SetAutoSize(false);
		}

		SubItemPanels[j] = Panel;
		SubItemSlots[j] = PanelSlot;

		// Серый кружок и белая иконка слева внутри каждой строки (при выборе — белый кружок + янтарная иконка).
		const FVector2D BadgePos(
			(SubItemOffsetX - SubItemWidth * 0.5f) + SubBadgeOffsetFromLeft,
			Center.Y);
		UImage* BadgeDisc = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(),
			*FString::Printf(TEXT("SubBadgeDisc%d"), j));
		if (SubBadgeCircleTexture)
		{
			BadgeDisc->SetBrushFromTexture(SubBadgeCircleTexture, false);
		}
		BadgeDisc->SetColorAndOpacity(kSubBadgeIdleDisc);
		BadgeDisc->SetRenderOpacity(0.0f);
		BadgeDisc->SetVisibility(ESlateVisibility::HitTestInvisible);
		UCanvasPanelSlot* BadgeSlot = RootCanvas->AddChildToCanvas(BadgeDisc);
		if (BadgeSlot)
		{
			BadgeSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			BadgeSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			BadgeSlot->SetSize(FVector2D(SubBadgeDiameter, SubBadgeDiameter));
			BadgeSlot->SetPosition(BadgePos);
			BadgeSlot->SetAutoSize(false);
		}
		SubBadgeDiscs[j] = BadgeDisc;
		SubBadgeDiscSlots[j] = BadgeSlot;

		UImage* BadgeIcon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(),
			*FString::Printf(TEXT("SubBadgeIcon%d"), j));
		if (SubBadgeIconTextures.IsValidIndex(j) && SubBadgeIconTextures[j])
		{
			BadgeIcon->SetBrushFromTexture(SubBadgeIconTextures[j], false);
		}
		BadgeIcon->SetColorAndOpacity(FLinearColor::White);
		BadgeIcon->SetRenderOpacity(0.0f);
		BadgeIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
		UCanvasPanelSlot* BadgeIconSlot = RootCanvas->AddChildToCanvas(BadgeIcon);
		if (BadgeIconSlot)
		{
			BadgeIconSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			BadgeIconSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			BadgeIconSlot->SetSize(FVector2D(SubBadgeDiameter * 0.68f, SubBadgeDiameter * 0.68f));
			BadgeIconSlot->SetPosition(BadgePos);
			BadgeIconSlot->SetAutoSize(false);
		}
		SubBadgeIcons[j] = BadgeIcon;
		SubBadgeIconSlots[j] = BadgeIconSlot;

		// Текст пункта справа от бейджа.
		const FSlateFontInfo SubFont = FCoreStyle::GetDefaultFontStyle(FName(TEXT("Bold")), 24.0f);
		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(),
			*FString::Printf(TEXT("SubItemLabel%d"), j));
		Label->SetText(GetSubItemLabelText(0, j));
		Label->SetFont(SubFont);
		Label->SetColorAndOpacity(FSlateColor(kSubBadgeIdleDisc));
		Label->SetAutoWrapText(false);
		Label->SetRenderOpacity(0.0f);
		Label->SetVisibility(ESlateVisibility::HitTestInvisible);
		UCanvasPanelSlot* LabelSlot = RootCanvas->AddChildToCanvas(Label);
		const FVector2D LabelPos(
			(SubItemOffsetX - SubItemWidth * 0.5f) + SubBadgeOffsetFromLeft + SubBadgeDiameter * 0.5f + 16.0f,
			Center.Y);
		if (LabelSlot)
		{
			LabelSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			LabelSlot->SetAlignment(FVector2D(0.0f, 0.5f));
			LabelSlot->SetAutoSize(true);
			LabelSlot->SetPosition(LabelPos);
		}
		SubItemLabels[j] = Label;
		SubItemLabelSlots[j] = LabelSlot;
	}

	// Внешняя рамка и тонкие разделители поверх 3 строк.
	SubCardFrameImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("SubCardFrame"));
	if (SubCardFrameTexture)
	{
		SubCardFrameImage->SetBrushFromTexture(SubCardFrameTexture, false);
	}
	SubCardFrameImage->SetColorAndOpacity(FLinearColor::White);
	SubCardFrameImage->SetRenderOpacity(0.0f);
	SubCardFrameImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	SubCardFrameSlot = RootCanvas->AddChildToCanvas(SubCardFrameImage);
	if (SubCardFrameSlot)
	{
		SubCardFrameSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		SubCardFrameSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		SubCardFrameSlot->SetSize(FVector2D(SubItemWidth, SubItemHeight * SubItemCount));
		SubCardFrameSlot->SetPosition(FVector2D(SubItemOffsetX, SubItemTopY + SubItemPitch));
		SubCardFrameSlot->SetAutoSize(false);
	}

	// Белый треугольный указатель слева по центру карточки (на уровне 2-й строки).
	SubPointerImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("SubPointer"));
	if (SubPointerTexture)
	{
		SubPointerImage->SetBrushFromTexture(SubPointerTexture, false);
	}
	SubPointerImage->SetColorAndOpacity(kDiscIdle);
	SubPointerImage->SetRenderOpacity(0.0f);
	SubPointerImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	SubPointerSlot = RootCanvas->AddChildToCanvas(SubPointerImage);
	if (SubPointerSlot)
	{
		SubPointerSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		SubPointerSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		SubPointerSlot->SetSize(FVector2D(SubPointerWidth, SubPointerHeight));
		SubPointerSlot->SetPosition(FVector2D((SubItemOffsetX - SubItemWidth * 0.5f) - SubPointerWidth * 0.5f + 1.0f, SubItemTopY + SubItemPitch));
		SubPointerSlot->SetAutoSize(false);
	}

	// Янтарный треугольный «хвостик» на левой кромке выбранной/наведённой строки подменю (реф Image 0 / 1).
	SubTailImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("SubTail"));
	if (SubPointerTexture)
	{
		SubTailImage->SetBrushFromTexture(SubPointerTexture, false);
	}
	SubTailImage->SetColorAndOpacity(SrgbToWidgetTint(230.0f / 255.0f, 132.0f / 255.0f, 0.0f));
	SubTailImage->SetRenderOpacity(0.0f);
	SubTailImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	SubTailSlot = RootCanvas->AddChildToCanvas(SubTailImage);
	if (SubTailSlot)
	{
		SubTailSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		SubTailSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		SubTailSlot->SetSize(FVector2D(18.0f, 30.0f));
		SubTailSlot->SetAutoSize(false);
	}

	// Белый курсор-указатель с тёмной точкой на правой стороне подсвеченной строки (реф Image 0 / 1).
	SubCursorTexture = SaoMenuPanelsArt::MakeCursorArrowTexture(this, 44, 44);
	SubCursorImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("SubCursor"));
	if (SubCursorTexture)
	{
		SubCursorImage->SetBrushFromTexture(SubCursorTexture, false);
	}
	SubCursorImage->SetColorAndOpacity(FLinearColor::White);
	SubCursorImage->SetRenderOpacity(0.0f);
	SubCursorImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	SubCursorSlot = RootCanvas->AddChildToCanvas(SubCursorImage);
	if (SubCursorSlot)
	{
		SubCursorSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		SubCursorSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		SubCursorSlot->SetSize(FVector2D(34.0f, 34.0f));
		SubCursorSlot->SetAutoSize(false);
	}

	BuildCascadeSubMenus();
	BuildAvatarCard();
	BuildLeftPartyAndMapCards();

	// --- Модальные диалоги (Logout / Create Party / Party Details / Disband) ---
	ConfirmDialogBgImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ConfirmDialogBg"));
	if (ConfirmDialogBgTexture)
	{
		ConfirmDialogBgImage->SetBrushFromTexture(ConfirmDialogBgTexture, false);
	}
	ConfirmDialogBgImage->SetColorAndOpacity(FLinearColor::White);
	ConfirmDialogBgImage->SetRenderOpacity(0.0f);
	ConfirmDialogBgImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	ConfirmDialogBgSlot = RootCanvas->AddChildToCanvas(ConfirmDialogBgImage);
	if (ConfirmDialogBgSlot)
	{
		ConfirmDialogBgSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		ConfirmDialogBgSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		ConfirmDialogBgSlot->SetSize(FVector2D(DialogWidth, DialogHeight));
		ConfirmDialogBgSlot->SetPosition(FVector2D(DialogOffsetX, DialogOffsetY));
		ConfirmDialogBgSlot->SetAutoSize(false);
	}

	const FSlateFontInfo DialogTitleFont = FCoreStyle::GetDefaultFontStyle(FName(TEXT("Bold")), 36.0f);
	ConfirmTitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ConfirmTitle"));
	ConfirmTitleText->SetText(FText::FromString(TEXT("Logout")));
	ConfirmTitleText->SetFont(DialogTitleFont);
	ConfirmTitleText->SetColorAndOpacity(FSlateColor(kSubBadgeIdleDisc));
	ConfirmTitleText->SetAutoWrapText(false);
	ConfirmTitleText->SetRenderOpacity(0.0f);
	ConfirmTitleText->SetVisibility(ESlateVisibility::HitTestInvisible);
	ConfirmTitleSlot = RootCanvas->AddChildToCanvas(ConfirmTitleText);
	if (ConfirmTitleSlot)
	{
		ConfirmTitleSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		ConfirmTitleSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		ConfirmTitleSlot->SetAutoSize(true);
		ConfirmTitleSlot->SetPosition(FVector2D(DialogOffsetX, DialogOffsetY - DialogHeight * 0.37f));
	}

	const FSlateFontInfo DialogBodyFont = FCoreStyle::GetDefaultFontStyle(FName(TEXT("Regular")), 28.0f);
	ConfirmBodyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ConfirmBody"));
	ConfirmBodyText->SetText(FText::FromString(TEXT("Are you sure you want to log out?")));
	ConfirmBodyText->SetFont(DialogBodyFont);
	ConfirmBodyText->SetColorAndOpacity(FSlateColor(kSubBadgeIdleDisc));
	ConfirmBodyText->SetAutoWrapText(false);
	ConfirmBodyText->SetRenderOpacity(0.0f);
	ConfirmBodyText->SetVisibility(ESlateVisibility::HitTestInvisible);
	ConfirmBodySlot = RootCanvas->AddChildToCanvas(ConfirmBodyText);
	if (ConfirmBodySlot)
	{
		ConfirmBodySlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		ConfirmBodySlot->SetAlignment(FVector2D(0.5f, 0.5f));
		ConfirmBodySlot->SetAutoSize(true);
		ConfirmBodySlot->SetPosition(FVector2D(DialogOffsetX, DialogOffsetY - DialogHeight * 0.055f));
	}

	const FLinearColor BlueConfirmTint = SrgbToWidgetTint(59.0f / 255.0f, 130.0f / 255.0f, 196.0f / 255.0f);
	const FLinearColor RedCancelTint = SrgbToWidgetTint(224.0f / 255.0f, 74.0f / 255.0f, 101.0f / 255.0f);

	ConfirmAcceptImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ConfirmAcceptBtn"));
	if (ConfirmAcceptTexture)
	{
		ConfirmAcceptImage->SetBrushFromTexture(ConfirmAcceptTexture, false);
	}
	ConfirmAcceptImage->SetColorAndOpacity(BlueConfirmTint);
	ConfirmAcceptImage->SetRenderOpacity(0.0f);
	ConfirmAcceptImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	ConfirmAcceptSlot = RootCanvas->AddChildToCanvas(ConfirmAcceptImage);
	if (ConfirmAcceptSlot)
	{
		ConfirmAcceptSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		ConfirmAcceptSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		ConfirmAcceptSlot->SetSize(FVector2D(DialogButtonSize, DialogButtonSize));
		ConfirmAcceptSlot->SetPosition(ConfirmButtonCenterCanvas(0));
		ConfirmAcceptSlot->SetAutoSize(false);
	}

	ConfirmCancelImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ConfirmCancelBtn"));
	if (ConfirmCancelTexture)
	{
		ConfirmCancelImage->SetBrushFromTexture(ConfirmCancelTexture, false);
	}
	ConfirmCancelImage->SetColorAndOpacity(RedCancelTint);
	ConfirmCancelImage->SetRenderOpacity(0.0f);
	ConfirmCancelImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	ConfirmCancelSlot = RootCanvas->AddChildToCanvas(ConfirmCancelImage);
	if (ConfirmCancelSlot)
	{
		ConfirmCancelSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		ConfirmCancelSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		ConfirmCancelSlot->SetSize(FVector2D(DialogButtonSize, DialogButtonSize));
		ConfirmCancelSlot->SetPosition(ConfirmButtonCenterCanvas(1));
		ConfirmCancelSlot->SetAutoSize(false);
	}

	DialogInputBoxTexture = SaoMenuPanelsArt::MakeInputBoxTexture(this, 480, 56);
	DialogInputBoxImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("DialogInputBox"));
	if (DialogInputBoxTexture)
	{
		DialogInputBoxImage->SetBrushFromTexture(DialogInputBoxTexture, false);
	}
	DialogInputBoxImage->SetColorAndOpacity(FLinearColor::White);
	DialogInputBoxImage->SetRenderOpacity(0.0f);
	DialogInputBoxImage->SetVisibility(ESlateVisibility::Collapsed);
	DialogInputBoxSlot = RootCanvas->AddChildToCanvas(DialogInputBoxImage);
	if (DialogInputBoxSlot)
	{
		DialogInputBoxSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		DialogInputBoxSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		DialogInputBoxSlot->SetSize(FVector2D(480.0f, 54.0f));
		DialogInputBoxSlot->SetPosition(FVector2D(DialogOffsetX, DialogOffsetY + 26.0f));
		DialogInputBoxSlot->SetAutoSize(false);
	}

	DialogInputText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DialogInputText"));
	DialogInputText->SetText(FText::FromString(TEXT("Aincrad Party")));
	DialogInputText->SetFont(FCoreStyle::GetDefaultFontStyle(FName(TEXT("Regular")), 24.0f));
	DialogInputText->SetColorAndOpacity(FSlateColor(SrgbToWidgetTint(0.28f, 0.30f, 0.34f)));
	DialogInputText->SetAutoWrapText(false);
	DialogInputText->SetRenderOpacity(0.0f);
	DialogInputText->SetVisibility(ESlateVisibility::Collapsed);
	DialogInputSlot = RootCanvas->AddChildToCanvas(DialogInputText);
	if (DialogInputSlot)
	{
		DialogInputSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		DialogInputSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		DialogInputSlot->SetAutoSize(true);
		DialogInputSlot->SetPosition(FVector2D(DialogOffsetX, DialogOffsetY + 26.0f));
	}

	BuildProgressionPanel();
	BuildAppraisalPanel();
	BuildAlertBanner();
}

namespace
{
	bool CanUpgradeNodeInModel(const FSaoProgressionViewModel& Model, int32 NodeId, FString* OutReason = nullptr)
	{
		const TArray<FSaoProgressionNodeDef>& Defs = USaoProgressionSubsystem::GetNodeDefs();
		if (!Defs.IsValidIndex(NodeId) || NodeId == 0)
		{
			if (OutReason) { *OutReason = TEXT("CORE LINK"); }
			return false;
		}
		const FSaoProgressionNodeDef& Def = Defs[NodeId];
		const bool bUnlocked =
			(Def.PrereqA != INDEX_NONE && Model.Ranks[Def.PrereqA] > 0) ||
			(Def.PrereqB != INDEX_NONE && Model.Ranks[Def.PrereqB] > 0);
		if (!bUnlocked)
		{
			if (OutReason) { *OutReason = TEXT("LOCKED"); }
			return false;
		}
		if (Model.Ranks[NodeId] >= Def.MaxRank)
		{
			if (OutReason) { *OutReason = TEXT("MASTERED"); }
			return false;
		}
		if (Model.SkillPoints < Def.CostSP)
		{
			if (OutReason) { *OutReason = FString::Printf(TEXT("NEED %d SP"), Def.CostSP); }
			return false;
		}
		if (OutReason) { *OutReason = TEXT("UPGRADE"); }
		return true;
	}
}

FVector2D USaoMenuWidget::ProgNodeCenterCanvas(int32 NodeId)
{
	const TArray<FSaoProgressionNodeDef>& Defs = USaoProgressionSubsystem::GetNodeDefs();
	if (!Defs.IsValidIndex(NodeId))
	{
		return FVector2D(ProgGraphCenterX, ProgGraphCenterY);
	}
	return FVector2D(
		ProgGraphCenterX + Defs[NodeId].GraphOffset.X * ProgGraphScaleX,
		ProgGraphCenterY + Defs[NodeId].GraphOffset.Y * ProgGraphScaleY);
}

void USaoMenuWidget::BuildAvatarCard()
{
	if (!WidgetTree || !RootCanvas)
	{
		return;
	}

	AvatarCardTexture = SaoMenuPanelsArt::MakeLeftPanelTexture(this, static_cast<int32>(AvatarCardW), static_cast<int32>(AvatarCardH), 74.0f, -1.0f);
	AvatarPointerTexture = SaoMenuAvatarArt::MakePointerTriangleTexture(this, 24, 44, true);

	AvatarCardImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AvatarCard"));
	if (AvatarCardTexture)
	{
		AvatarCardImage->SetBrushFromTexture(AvatarCardTexture, false);
	}
	AvatarCardImage->SetColorAndOpacity(FLinearColor::White);
	AvatarCardImage->SetRenderOpacity(0.0f);
	AvatarCardImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	AvatarCardSlot = RootCanvas->AddChildToCanvas(AvatarCardImage);
	if (AvatarCardSlot)
	{
		AvatarCardSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		AvatarCardSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		AvatarCardSlot->SetSize(FVector2D(AvatarCardW, AvatarCardH));
		AvatarCardSlot->SetPosition(FVector2D(AvatarCardCenterX, AvatarCardCenterY));
		AvatarCardSlot->SetAutoSize(false);
	}

	AvatarPointerImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AvatarPointer"));
	if (AvatarPointerTexture)
	{
		AvatarPointerImage->SetBrushFromTexture(AvatarPointerTexture, false);
	}
	AvatarPointerImage->SetColorAndOpacity(FLinearColor::White);
	AvatarPointerImage->SetRenderOpacity(0.0f);
	AvatarPointerImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	AvatarPointerSlot = RootCanvas->AddChildToCanvas(AvatarPointerImage);
	if (AvatarPointerSlot)
	{
		AvatarPointerSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		AvatarPointerSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		AvatarPointerSlot->SetSize(FVector2D(24.0f, 44.0f));
		AvatarPointerSlot->SetPosition(FVector2D(AvatarCardCenterX + AvatarCardW * 0.5f + 10.0f, -300.0f));
		AvatarPointerSlot->SetAutoSize(false);
	}

	const FLinearColor CardInk = SrgbToWidgetTint(0.20f, 0.21f, 0.24f);
	const FSlateFontInfo NameFont = FCoreStyle::GetDefaultFontStyle(FName(TEXT("Bold")), 32.0f);
	AvatarNameText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("AvatarName"));
	AvatarNameText->SetText(FText::FromString(AvatarDisplayName));
	AvatarNameText->SetFont(NameFont);
	AvatarNameText->SetColorAndOpacity(FSlateColor(CardInk));
	AvatarNameText->SetJustification(ETextJustify::Center);
	AvatarNameText->SetAutoWrapText(false);
	AvatarNameText->SetRenderOpacity(0.0f);
	AvatarNameText->SetVisibility(ESlateVisibility::HitTestInvisible);
	AvatarNameSlot = RootCanvas->AddChildToCanvas(AvatarNameText);
	if (AvatarNameSlot)
	{
		AvatarNameSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		AvatarNameSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		AvatarNameSlot->SetAutoSize(true);
		AvatarNameSlot->SetPosition(FVector2D(AvatarCardCenterX, AvatarCardCenterY - AvatarCardH * 0.5f + 37.0f));
	}

	// 7 строк статов как на референсе 4548.mp4 + Current Time под Playtime.
	static const TCHAR* StatNames[AvatarStatRowCount] = {
		TEXT("Level"),
		TEXT("Experience"),
		TEXT("Experience to next level"),
		TEXT("Health"),
		TEXT("Col"),
		TEXT("Playtime"),
		TEXT("Current Time")
	};
	const FSlateFontInfo StatFont = FCoreStyle::GetDefaultFontStyle(FName(TEXT("Regular")), 23.0f);
	const float LeftColX = AvatarCardCenterX - AvatarCardW * 0.5f + 38.0f;
	const float RightColX = AvatarCardCenterX + AvatarCardW * 0.5f - 38.0f;
	const float RowStartY = AvatarCardCenterY - AvatarCardH * 0.5f + 106.0f;
	constexpr float RowPitchY = 42.0f;

	AvatarStatLabels.SetNum(AvatarStatRowCount);
	AvatarStatValues.SetNum(AvatarStatRowCount);
	for (int32 r = 0; r < AvatarStatRowCount; ++r)
	{
		const float RowY = RowStartY + r * RowPitchY;

		UTextBlock* Lbl = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("AvatarStatLbl%d"), r));
		Lbl->SetText(FText::FromString(StatNames[r]));
		Lbl->SetFont(StatFont);
		Lbl->SetColorAndOpacity(FSlateColor(CardInk));
		Lbl->SetJustification(ETextJustify::Left);
		Lbl->SetAutoWrapText(false);
		Lbl->SetRenderOpacity(0.0f);
		Lbl->SetVisibility(ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* S = RootCanvas->AddChildToCanvas(Lbl))
		{
			S->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			S->SetAlignment(FVector2D(0.0f, 0.5f));
			S->SetAutoSize(true);
			S->SetPosition(FVector2D(LeftColX, RowY));
		}
		AvatarStatLabels[r] = Lbl;

		UTextBlock* Val = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("AvatarStatVal%d"), r));
		Val->SetText(FText::FromString(TEXT("0")));
		Val->SetFont(StatFont);
		Val->SetColorAndOpacity(FSlateColor(CardInk));
		Val->SetJustification(ETextJustify::Right);
		Val->SetAutoWrapText(false);
		Val->SetRenderOpacity(0.0f);
		Val->SetVisibility(ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* S = RootCanvas->AddChildToCanvas(Val))
		{
			S->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			S->SetAlignment(FVector2D(1.0f, 0.5f));
			S->SetAutoSize(true);
			S->SetPosition(FVector2D(RightColX, RowY));
		}
		AvatarStatValues[r] = Val;
	}

	// Нижняя плашка «Player Attributes» внутри карточки (открывает меню прокачки).
	AvatarConfirmBarTexture = SaoMenuPanelsArt::MakeLeftPanelTexture(this, static_cast<int32>(AvatarConfirmBarW), static_cast<int32>(AvatarConfirmBarH), -1.0f, -1.0f);
	AvatarConfirmBarImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AvatarConfirmBar"));
	if (AvatarConfirmBarTexture)
	{
		AvatarConfirmBarImage->SetBrushFromTexture(AvatarConfirmBarTexture, false);
	}
	AvatarConfirmBarImage->SetColorAndOpacity(SrgbToWidgetTint(0.84f, 0.85f, 0.88f));
	AvatarConfirmBarImage->SetRenderOpacity(0.0f);
	AvatarConfirmBarImage->SetVisibility(ESlateVisibility::Collapsed);
	AvatarConfirmBarSlot = RootCanvas->AddChildToCanvas(AvatarConfirmBarImage);
	if (AvatarConfirmBarSlot)
	{
		AvatarConfirmBarSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		AvatarConfirmBarSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		AvatarConfirmBarSlot->SetSize(FVector2D(AvatarConfirmBarW, AvatarConfirmBarH));
		AvatarConfirmBarSlot->SetPosition(FVector2D(AvatarConfirmCenterX, AvatarConfirmCenterY));
		AvatarConfirmBarSlot->SetAutoSize(false);
	}

	const float BadgeX = AvatarConfirmCenterX - AvatarConfirmBarW * 0.5f + 44.0f;
	AvatarConfirmDisc = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AvatarConfirmDisc"));
	if (DiscIdleTexture)
	{
		AvatarConfirmDisc->SetBrushFromTexture(DiscIdleTexture, false);
	}
	AvatarConfirmDisc->SetColorAndOpacity(SrgbToWidgetTint(0.62f, 0.64f, 0.68f));
	AvatarConfirmDisc->SetRenderOpacity(0.0f);
	AvatarConfirmDisc->SetVisibility(ESlateVisibility::HitTestInvisible);
	AvatarConfirmDiscSlot = RootCanvas->AddChildToCanvas(AvatarConfirmDisc);
	if (AvatarConfirmDiscSlot)
	{
		AvatarConfirmDiscSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		AvatarConfirmDiscSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		AvatarConfirmDiscSlot->SetSize(FVector2D(AvatarConfirmDiameter, AvatarConfirmDiameter));
		AvatarConfirmDiscSlot->SetPosition(FVector2D(BadgeX, AvatarConfirmCenterY));
		AvatarConfirmDiscSlot->SetAutoSize(false);
	}

	AvatarConfirmIcon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AvatarConfirmIcon"));
	if (UTexture2D* IconTex = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Menu/Textures/T_Pack_person.T_Pack_person")))
	{
		AvatarConfirmIcon->SetBrushFromTexture(IconTex, false);
	}
	AvatarConfirmIcon->SetColorAndOpacity(FLinearColor::White);
	AvatarConfirmIcon->SetRenderOpacity(0.0f);
	AvatarConfirmIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
	AvatarConfirmIconSlot = RootCanvas->AddChildToCanvas(AvatarConfirmIcon);
	if (AvatarConfirmIconSlot)
	{
		AvatarConfirmIconSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		AvatarConfirmIconSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		AvatarConfirmIconSlot->SetSize(FVector2D(32.0f, 32.0f));
		AvatarConfirmIconSlot->SetPosition(FVector2D(BadgeX, AvatarConfirmCenterY));
		AvatarConfirmIconSlot->SetAutoSize(false);
	}

	const FSlateFontInfo ConfirmFont = FCoreStyle::GetDefaultFontStyle(FName(TEXT("Bold")), 22.0f);
	AvatarConfirmLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("AvatarConfirmLabel"));
	AvatarConfirmLabel->SetText(FText::FromString(TEXT("Player Attributes")));
	AvatarConfirmLabel->SetFont(ConfirmFont);
	AvatarConfirmLabel->SetColorAndOpacity(FSlateColor(CardInk));
	AvatarConfirmLabel->SetJustification(ETextJustify::Left);
	AvatarConfirmLabel->SetAutoWrapText(false);
	AvatarConfirmLabel->SetRenderOpacity(0.0f);
	AvatarConfirmLabel->SetVisibility(ESlateVisibility::HitTestInvisible);
	AvatarConfirmLabelSlot = RootCanvas->AddChildToCanvas(AvatarConfirmLabel);
	if (AvatarConfirmLabelSlot)
	{
		AvatarConfirmLabelSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		AvatarConfirmLabelSlot->SetAlignment(FVector2D(0.0f, 0.5f));
		AvatarConfirmLabelSlot->SetAutoSize(true);
		AvatarConfirmLabelSlot->SetPosition(FVector2D(BadgeX + 54.0f, AvatarConfirmCenterY));
	}
	RefreshAvatarTexts();
}

void USaoMenuWidget::BuildLeftPartyAndMapCards()
{
	if (!WidgetTree || !RootCanvas)
	{
		return;
	}

	// --- Левая карточка Party -------------------------------------------------
	PartyCardTexture = SaoMenuPanelsArt::MakeLeftPanelTexture(this, 560, 440, 72.0f, -1.0f);
	PartyCardImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("PartyCard"));
	if (PartyCardTexture)
	{
		PartyCardImage->SetBrushFromTexture(PartyCardTexture, false);
	}
	PartyCardImage->SetColorAndOpacity(FLinearColor::White);
	PartyCardImage->SetRenderOpacity(0.0f);
	PartyCardImage->SetVisibility(ESlateVisibility::Collapsed);
	PartyCardSlot = RootCanvas->AddChildToCanvas(PartyCardImage);
	if (PartyCardSlot)
	{
		PartyCardSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		PartyCardSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		PartyCardSlot->SetSize(FVector2D(560.0f, 440.0f));
		PartyCardSlot->SetPosition(FVector2D(AvatarCardCenterX, -205.0f));
		PartyCardSlot->SetAutoSize(false);
	}

	PartyPointerImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("PartyPointer"));
	if (AvatarPointerTexture)
	{
		PartyPointerImage->SetBrushFromTexture(AvatarPointerTexture, false);
	}
	PartyPointerImage->SetColorAndOpacity(FLinearColor::White);
	PartyPointerImage->SetRenderOpacity(0.0f);
	PartyPointerImage->SetVisibility(ESlateVisibility::Collapsed);
	PartyPointerSlot = RootCanvas->AddChildToCanvas(PartyPointerImage);
	if (PartyPointerSlot)
	{
		PartyPointerSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		PartyPointerSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		PartyPointerSlot->SetSize(FVector2D(24.0f, 44.0f));
		PartyPointerSlot->SetPosition(FVector2D(AvatarCardCenterX + 280.0f + 10.0f, -300.0f));
		PartyPointerSlot->SetAutoSize(false);
	}

	PartyTitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PartyTitle"));
	PartyTitleText->SetText(FText::FromString(TEXT("Party")));
	PartyTitleText->SetFont(FCoreStyle::GetDefaultFontStyle(FName(TEXT("Bold")), 34.0f));
	PartyTitleText->SetColorAndOpacity(FSlateColor(kSubBadgeIdleDisc));
	PartyTitleText->SetJustification(ETextJustify::Center);
	PartyTitleText->SetAutoWrapText(false);
	PartyTitleText->SetRenderOpacity(0.0f);
	PartyTitleText->SetVisibility(ESlateVisibility::Collapsed);
	PartyTitleSlot = RootCanvas->AddChildToCanvas(PartyTitleText);
	if (PartyTitleSlot)
	{
		PartyTitleSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		PartyTitleSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		PartyTitleSlot->SetAutoSize(true);
		PartyTitleSlot->SetPosition(FVector2D(AvatarCardCenterX, -388.0f));
	}

	PartyBodyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PartyBody"));
	PartyBodyText->SetText(FText::FromString(TEXT("You are currently not in a party")));
	PartyBodyText->SetFont(FCoreStyle::GetDefaultFontStyle(FName(TEXT("Regular")), 24.0f));
	PartyBodyText->SetColorAndOpacity(FSlateColor(kSubBadgeIdleDisc));
	PartyBodyText->SetJustification(ETextJustify::Center);
	PartyBodyText->SetAutoWrapText(true);
	PartyBodyText->SetRenderOpacity(0.0f);
	PartyBodyText->SetVisibility(ESlateVisibility::Collapsed);
	PartyBodySlot = RootCanvas->AddChildToCanvas(PartyBodyText);
	if (PartyBodySlot)
	{
		PartyBodySlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		PartyBodySlot->SetAlignment(FVector2D(0.5f, 0.5f));
		PartyBodySlot->SetAutoSize(false);
		PartyBodySlot->SetSize(FVector2D(500.0f, 300.0f));
		PartyBodySlot->SetPosition(FVector2D(AvatarCardCenterX, -180.0f));
	}

	// --- Левая карточка Map / Quest List --------------------------------------
	MapCardTexture = SaoMenuPanelsArt::MakeLeftPanelTexture(this, static_cast<int32>(MapCardW), static_cast<int32>(MapCardH), 72.0f, -1.0f);
	MapRadarTexture = SaoMenuPanelsArt::MakeAincradMapTexture(this, 512);
	MapMarkerTexture = SaoMenuPanelsArt::MakePlayerMarkerTexture(this, 64);

	MapCardImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("MapCard"));
	if (MapCardTexture)
	{
		MapCardImage->SetBrushFromTexture(MapCardTexture, false);
	}
	MapCardImage->SetColorAndOpacity(FLinearColor::White);
	MapCardImage->SetRenderOpacity(0.0f);
	MapCardImage->SetVisibility(ESlateVisibility::Collapsed);
	MapCardSlot = RootCanvas->AddChildToCanvas(MapCardImage);
	if (MapCardSlot)
	{
		MapCardSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		MapCardSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		MapCardSlot->SetSize(FVector2D(MapCardW, MapCardH));
		MapCardSlot->SetPosition(FVector2D(MapCardCenterX, MapCardCenterY));
		MapCardSlot->SetAutoSize(false);
	}

	MapPointerImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("MapPointer"));
	if (AvatarPointerTexture)
	{
		MapPointerImage->SetBrushFromTexture(AvatarPointerTexture, false);
	}
	MapPointerImage->SetColorAndOpacity(FLinearColor::White);
	MapPointerImage->SetRenderOpacity(0.0f);
	MapPointerImage->SetVisibility(ESlateVisibility::Collapsed);
	MapPointerSlot = RootCanvas->AddChildToCanvas(MapPointerImage);
	if (MapPointerSlot)
	{
		MapPointerSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		MapPointerSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		MapPointerSlot->SetSize(FVector2D(24.0f, 44.0f));
		MapPointerSlot->SetPosition(FVector2D(MapCardCenterX + MapCardW * 0.5f + 10.0f, -300.0f));
		MapPointerSlot->SetAutoSize(false);
	}

	MapTitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("MapTitle"));
	MapTitleText->SetText(FText::FromString(TEXT("Map")));
	MapTitleText->SetFont(FCoreStyle::GetDefaultFontStyle(FName(TEXT("Bold")), 34.0f));
	MapTitleText->SetColorAndOpacity(FSlateColor(kSubBadgeIdleDisc));
	MapTitleText->SetJustification(ETextJustify::Center);
	MapTitleText->SetAutoWrapText(false);
	MapTitleText->SetRenderOpacity(0.0f);
	MapTitleText->SetVisibility(ESlateVisibility::Collapsed);
	MapTitleSlot = RootCanvas->AddChildToCanvas(MapTitleText);
	if (MapTitleSlot)
	{
		MapTitleSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		MapTitleSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		MapTitleSlot->SetAutoSize(true);
		MapTitleSlot->SetPosition(FVector2D(MapCardCenterX, MapCardCenterY - MapCardH * 0.5f + 38.0f));
	}

	MapClipCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("MapClipCanvas"));
	MapClipCanvas->SetClipping(EWidgetClipping::ClipToBounds);
	MapClipCanvas->SetRenderOpacity(0.0f);
	MapClipCanvas->SetVisibility(ESlateVisibility::Collapsed);
	MapClipSlot = RootCanvas->AddChildToCanvas(MapClipCanvas);
	if (MapClipSlot)
	{
		MapClipSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		MapClipSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		MapClipSlot->SetSize(FVector2D(400.0f, 400.0f));
		MapClipSlot->SetPosition(FVector2D(MapCardCenterX, -135.0f));
		MapClipSlot->SetAutoSize(false);
	}

	MapRadarImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("MapRadar"));
	if (MapRadarTexture)
	{
		MapRadarImage->SetBrushFromTexture(MapRadarTexture, false);
	}
	MapRadarImage->SetColorAndOpacity(FLinearColor::White);
	MapRadarSlot = MapClipCanvas->AddChildToCanvas(MapRadarImage);
	if (MapRadarSlot)
	{
		MapRadarSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		MapRadarSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		MapRadarSlot->SetSize(FVector2D(400.0f, 400.0f));
		MapRadarSlot->SetPosition(FVector2D(0.0f, 0.0f));
		MapRadarSlot->SetAutoSize(false);
	}

	MapMarkerImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("MapMarker"));
	if (MapMarkerTexture)
	{
		MapMarkerImage->SetBrushFromTexture(MapMarkerTexture, false);
	}
	MapMarkerImage->SetColorAndOpacity(SrgbToWidgetTint(0.96f, 0.66f, 0.12f));
	MapMarkerSlot = MapClipCanvas->AddChildToCanvas(MapMarkerImage);
	if (MapMarkerSlot)
	{
		MapMarkerSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		MapMarkerSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		MapMarkerSlot->SetSize(FVector2D(28.0f, 28.0f));
		MapMarkerSlot->SetPosition(FVector2D(0.0f, 0.0f));
		MapMarkerSlot->SetAutoSize(false);
	}

	const TCHAR* MapBtnNames[MapButtonCount] = { TEXT("Zoom In"), TEXT("Reset Map"), TEXT("Zoom Out") };
	for (int32 b = 0; b < MapButtonCount; ++b)
	{
		MapBtnGlyphTextures[b] = SaoMenuPanelsArt::MakeMapBtnGlyphTexture(this, 64, b);
		const FVector2D BtnPos = MapButtonCenterCanvas(b);

		UImage* Bg = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *FString::Printf(TEXT("MapBtnBg%d"), b));
		if (SubItemGlassTexture)
		{
			Bg->SetBrushFromTexture(SubItemGlassTexture, false);
		}
		Bg->SetColorAndOpacity(kDiscIdle);
		Bg->SetRenderOpacity(0.0f);
		Bg->SetVisibility(ESlateVisibility::Collapsed);
		UCanvasPanelSlot* BgSlot = RootCanvas->AddChildToCanvas(Bg);
		if (BgSlot)
		{
			BgSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			BgSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			BgSlot->SetSize(FVector2D(MapButtonW, MapButtonH));
			BgSlot->SetPosition(BtnPos);
			BgSlot->SetAutoSize(false);
		}
		MapBtnBgImages[b] = Bg;
		MapBtnBgSlots[b] = BgSlot;

		UImage* Glyph = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *FString::Printf(TEXT("MapBtnIcon%d"), b));
		if (MapBtnGlyphTextures[b])
		{
			Glyph->SetBrushFromTexture(MapBtnGlyphTextures[b], false);
		}
		Glyph->SetColorAndOpacity(kSubBadgeIdleDisc);
		Glyph->SetRenderOpacity(0.0f);
		Glyph->SetVisibility(ESlateVisibility::Collapsed);
		UCanvasPanelSlot* GlyphSlot = RootCanvas->AddChildToCanvas(Glyph);
		if (GlyphSlot)
		{
			GlyphSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			GlyphSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			GlyphSlot->SetSize(FVector2D(28.0f, 28.0f));
			GlyphSlot->SetPosition(FVector2D(BtnPos.X - 54.0f, BtnPos.Y));
			GlyphSlot->SetAutoSize(false);
		}
		MapBtnIcons[b] = Glyph;
		MapBtnIconSlots[b] = GlyphSlot;

		UTextBlock* Lbl = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("MapBtnLabel%d"), b));
		Lbl->SetText(FText::FromString(MapBtnNames[b]));
		Lbl->SetFont(FCoreStyle::GetDefaultFontStyle(FName(TEXT("Bold")), 18.0f));
		Lbl->SetColorAndOpacity(FSlateColor(kSubBadgeIdleDisc));
		Lbl->SetAutoWrapText(false);
		Lbl->SetRenderOpacity(0.0f);
		Lbl->SetVisibility(ESlateVisibility::Collapsed);
		UCanvasPanelSlot* LblSlot = RootCanvas->AddChildToCanvas(Lbl);
		if (LblSlot)
		{
			LblSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			LblSlot->SetAlignment(FVector2D(0.0f, 0.5f));
			LblSlot->SetAutoSize(true);
			LblSlot->SetPosition(FVector2D(BtnPos.X - 34.0f, BtnPos.Y));
		}
		MapBtnLabels[b] = Lbl;
		MapBtnLabelSlots[b] = LblSlot;
	}

	QuestHeadersText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("QuestHeaders"));
	QuestHeadersText->SetText(FText::FromString(TEXT("Type          Name                 Status")));
	QuestHeadersText->SetFont(FCoreStyle::GetDefaultFontStyle(FName(TEXT("Bold")), 20.0f));
	QuestHeadersText->SetColorAndOpacity(FSlateColor(kSubBadgeIdleDisc));
	QuestHeadersText->SetAutoWrapText(false);
	QuestHeadersText->SetRenderOpacity(0.0f);
	QuestHeadersText->SetVisibility(ESlateVisibility::Collapsed);
	QuestHeadersSlot = RootCanvas->AddChildToCanvas(QuestHeadersText);
	if (QuestHeadersSlot)
	{
		QuestHeadersSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		QuestHeadersSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		QuestHeadersSlot->SetAutoSize(true);
		QuestHeadersSlot->SetPosition(FVector2D(MapCardCenterX, -335.0f));
	}

	QuestEmptyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("QuestEmpty"));
	QuestEmptyText->SetText(FText::FromString(TEXT("- No active quests -")));
	QuestEmptyText->SetFont(FCoreStyle::GetDefaultFontStyle(FName(TEXT("Regular")), 24.0f));
	QuestEmptyText->SetColorAndOpacity(FSlateColor(SrgbToWidgetTint(0.45f, 0.45f, 0.48f)));
	QuestEmptyText->SetAutoWrapText(false);
	QuestEmptyText->SetRenderOpacity(0.0f);
	QuestEmptyText->SetVisibility(ESlateVisibility::Collapsed);
	QuestEmptySlot = RootCanvas->AddChildToCanvas(QuestEmptyText);
	if (QuestEmptySlot)
	{
		QuestEmptySlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		QuestEmptySlot->SetAlignment(FVector2D(0.5f, 0.5f));
		QuestEmptySlot->SetAutoSize(true);
		QuestEmptySlot->SetPosition(FVector2D(MapCardCenterX, -135.0f));
	}
}

void USaoMenuWidget::BuildCascadeSubMenus()
{
	if (!WidgetTree || !RootCanvas)
	{
		return;
	}

	auto BuildLayer = [this](
		const TCHAR* Prefix,
		int32 MaxRows,
		float Width,
		float OffsetX,
		TArray<TObjectPtr<UTexture2D>>& OutFrames,
		TArray<TObjectPtr<UImage>>& OutPanels,
		TArray<TObjectPtr<UCanvasPanelSlot>>& OutSlots,
		TArray<TObjectPtr<UImage>>& OutDiscs,
		TArray<TObjectPtr<UCanvasPanelSlot>>& OutDiscSlots,
		TArray<TObjectPtr<UImage>>& OutIcons,
		TArray<TObjectPtr<UCanvasPanelSlot>>& OutIconSlots,
		TArray<TObjectPtr<UTextBlock>>& OutLabels,
		TArray<TObjectPtr<UCanvasPanelSlot>>& OutLabelSlots,
		TObjectPtr<UImage>& OutFrameImg,
		TObjectPtr<UCanvasPanelSlot>& OutFrameSlot,
		TObjectPtr<UImage>& OutPtrImg,
		TObjectPtr<UCanvasPanelSlot>& OutPtrSlot)
	{
		for (int32 r = 1; r <= MaxRows; ++r)
		{
			OutFrames[r] = SaoMenuPanelsArt::MakeSubCardFrameRowsTexture(this, static_cast<int32>(Width), static_cast<int32>(SubItemHeight), r);
		}
		for (int32 j = 0; j < MaxRows; ++j)
		{
			UImage* Panel = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *FString::Printf(TEXT("%sPanel%d"), Prefix, j));
			if (SubItemGlassTexture)
			{
				Panel->SetBrushFromTexture(SubItemGlassTexture, false);
			}
			Panel->SetColorAndOpacity(kSubGlassIdle);
			Panel->SetRenderOpacity(0.0f);
			Panel->SetVisibility(ESlateVisibility::Collapsed);
			UCanvasPanelSlot* PanelSlot = RootCanvas->AddChildToCanvas(Panel);
			if (PanelSlot)
			{
				PanelSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
				PanelSlot->SetAlignment(FVector2D(0.5f, 0.5f));
				PanelSlot->SetSize(FVector2D(Width, SubItemHeight));
				PanelSlot->SetPosition(FVector2D(OffsetX, 0.0f));
				PanelSlot->SetAutoSize(false);
			}
			OutPanels[j] = Panel;
			OutSlots[j] = PanelSlot;

			UImage* Disc = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *FString::Printf(TEXT("%sDisc%d"), Prefix, j));
			if (SubBadgeCircleTexture)
			{
				Disc->SetBrushFromTexture(SubBadgeCircleTexture, false);
			}
			Disc->SetColorAndOpacity(kSubBadgeIdleDisc);
			Disc->SetRenderOpacity(0.0f);
			Disc->SetVisibility(ESlateVisibility::Collapsed);
			UCanvasPanelSlot* DiscSlot = RootCanvas->AddChildToCanvas(Disc);
			if (DiscSlot)
			{
				DiscSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
				DiscSlot->SetAlignment(FVector2D(0.5f, 0.5f));
				DiscSlot->SetSize(FVector2D(SubBadgeDiameter, SubBadgeDiameter));
				DiscSlot->SetAutoSize(false);
			}
			OutDiscs[j] = Disc;
			OutDiscSlots[j] = DiscSlot;

			UImage* Icon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *FString::Printf(TEXT("%sIcon%d"), Prefix, j));
			Icon->SetColorAndOpacity(FLinearColor::White);
			Icon->SetRenderOpacity(0.0f);
			Icon->SetVisibility(ESlateVisibility::Collapsed);
			UCanvasPanelSlot* IconSlot = RootCanvas->AddChildToCanvas(Icon);
			if (IconSlot)
			{
				IconSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
				IconSlot->SetAlignment(FVector2D(0.5f, 0.5f));
				IconSlot->SetSize(FVector2D(SubBadgeDiameter * 0.68f, SubBadgeDiameter * 0.68f));
				IconSlot->SetAutoSize(false);
			}
			OutIcons[j] = Icon;
			OutIconSlots[j] = IconSlot;

			UTextBlock* Lbl = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("%sLabel%d"), Prefix, j));
			const float FontPt = (Width >= 380.0f) ? 18.5f : 20.0f;
			Lbl->SetFont(FCoreStyle::GetDefaultFontStyle(FName(TEXT("Bold")), FontPt));
			Lbl->SetColorAndOpacity(FSlateColor(kSubBadgeIdleDisc));
			Lbl->SetAutoWrapText(false);
			Lbl->SetRenderOpacity(0.0f);
			Lbl->SetVisibility(ESlateVisibility::Collapsed);
			UCanvasPanelSlot* LblSlot = RootCanvas->AddChildToCanvas(Lbl);
			if (LblSlot)
			{
				LblSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
				LblSlot->SetAlignment(FVector2D(0.0f, 0.5f));
				LblSlot->SetAutoSize(true);
			}
			OutLabels[j] = Lbl;
			OutLabelSlots[j] = LblSlot;
		}

		OutFrameImg = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *FString::Printf(TEXT("%sFrame"), Prefix));
		OutFrameImg->SetColorAndOpacity(FLinearColor::White);
		OutFrameImg->SetRenderOpacity(0.0f);
		OutFrameImg->SetVisibility(ESlateVisibility::Collapsed);
		OutFrameSlot = RootCanvas->AddChildToCanvas(OutFrameImg);
		if (OutFrameSlot)
		{
			OutFrameSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			OutFrameSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			OutFrameSlot->SetAutoSize(false);
		}

		OutPtrImg = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *FString::Printf(TEXT("%sPtr"), Prefix));
		if (SubPointerTexture)
		{
			OutPtrImg->SetBrushFromTexture(SubPointerTexture, false);
		}
		OutPtrImg->SetColorAndOpacity(kDiscIdle);
		OutPtrImg->SetRenderOpacity(0.0f);
		OutPtrImg->SetVisibility(ESlateVisibility::Collapsed);
		OutPtrSlot = RootCanvas->AddChildToCanvas(OutPtrImg);
		if (OutPtrSlot)
		{
			OutPtrSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			OutPtrSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			OutPtrSlot->SetSize(FVector2D(SubPointerWidth, SubPointerHeight));
			OutPtrSlot->SetAutoSize(false);
		}
	};

	BuildLayer(TEXT("Sub3"), Sub3MaxCount, Sub3Width, Sub3OffsetX,
		Sub3FrameTextures, Sub3Panels, Sub3Slots, Sub3BadgeDiscs, Sub3BadgeDiscSlots,
		Sub3BadgeIcons, Sub3BadgeIconSlots, Sub3Labels, Sub3LabelSlots,
		Sub3FrameImage, Sub3FrameSlot, Sub3PointerImage, Sub3PointerSlot);

	BuildLayer(TEXT("Sub4"), Sub4MaxCount, Sub4Width, Sub4OffsetX,
		Sub4FrameTextures, Sub4Panels, Sub4Slots, Sub4BadgeDiscs, Sub4BadgeDiscSlots,
		Sub4BadgeIcons, Sub4BadgeIconSlots, Sub4Labels, Sub4LabelSlots,
		Sub4FrameImage, Sub4FrameSlot, Sub4PointerImage, Sub4PointerSlot);

	// 3 круглые кнопки действия на выбранной строке 3-го уровня (Play ▶ / Preview 🔍 / Delete ✖).
	Sub3ActionPlayTexture = SaoMenuPanelsArt::MakeActionGlyphTexture(this, 64, 0);
	Sub3ActionPreviewTexture = SaoMenuPanelsArt::MakeActionGlyphTexture(this, 64, 1);
	Sub3ActionDeleteTexture = SaoMenuPanelsArt::MakeActionGlyphTexture(this, 64, 2);
	UTexture2D* ActionTexs[Sub3ActionCount] = { Sub3ActionPlayTexture, Sub3ActionPreviewTexture, Sub3ActionDeleteTexture };
	for (int32 a = 0; a < Sub3ActionCount; ++a)
	{
		UImage* Bg = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *FString::Printf(TEXT("Sub3ActionBg%d"), a));
		if (SubBadgeCircleTexture)
		{
			Bg->SetBrushFromTexture(SubBadgeCircleTexture, false);
		}
		Bg->SetColorAndOpacity(SrgbToWidgetTint(0.18f, 0.19f, 0.22f));
		Bg->SetRenderOpacity(0.0f);
		Bg->SetVisibility(ESlateVisibility::Collapsed);
		UCanvasPanelSlot* BgSlot = RootCanvas->AddChildToCanvas(Bg);
		if (BgSlot)
		{
			BgSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			BgSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			BgSlot->SetSize(FVector2D(Sub3ActionButtonDiameter, Sub3ActionButtonDiameter));
			BgSlot->SetAutoSize(false);
		}
		Sub3ActionBgs[a] = Bg;
		Sub3ActionBgSlots[a] = BgSlot;

		UImage* Icon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *FString::Printf(TEXT("Sub3ActionIcon%d"), a));
		if (ActionTexs[a])
		{
			Icon->SetBrushFromTexture(ActionTexs[a], false);
		}
		Icon->SetColorAndOpacity(FLinearColor::White);
		Icon->SetRenderOpacity(0.0f);
		Icon->SetVisibility(ESlateVisibility::Collapsed);
		UCanvasPanelSlot* IconSlot = RootCanvas->AddChildToCanvas(Icon);
		if (IconSlot)
		{
			IconSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			IconSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			IconSlot->SetSize(FVector2D(26.0f, 26.0f));
			IconSlot->SetAutoSize(false);
		}
		Sub3ActionIcons[a] = Icon;
		Sub3ActionIconSlots[a] = IconSlot;
	}
}

void USaoMenuWidget::BuildAlertBanner()
{
	if (!WidgetTree || !RootCanvas)
	{
		return;
	}

	AlertBannerTexture = SaoMenuPanelsArt::MakeAlertHexBannerTexture(this, 720, 240);
	AlertBannerImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AlertHexBanner"));
	if (AlertBannerTexture)
	{
		AlertBannerImage->SetBrushFromTexture(AlertBannerTexture, false);
	}
	AlertBannerImage->SetColorAndOpacity(FLinearColor::White);
	AlertBannerImage->SetRenderOpacity(0.0f);
	AlertBannerImage->SetVisibility(ESlateVisibility::Collapsed);
	AlertBannerSlot = RootCanvas->AddChildToCanvas(AlertBannerImage);
	if (AlertBannerSlot)
	{
		AlertBannerSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		AlertBannerSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		AlertBannerSlot->SetSize(FVector2D(AlertBannerW, AlertBannerH));
		AlertBannerSlot->SetPosition(FVector2D(0.0f, -20.0f));
		AlertBannerSlot->SetAutoSize(false);
	}

	AlertBannerText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("AlertHexText"));
	AlertBannerText->SetText(FText::FromString(TEXT("This feature is currently\nnot implemented")));
	AlertBannerText->SetFont(FCoreStyle::GetDefaultFontStyle(FName(TEXT("Bold")), 34.0f));
	AlertBannerText->SetColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.96f, 0.98f, 1.0f)));
	AlertBannerText->SetJustification(ETextJustify::Center);
	AlertBannerText->SetAutoWrapText(false);
	AlertBannerText->SetRenderOpacity(0.0f);
	AlertBannerText->SetVisibility(ESlateVisibility::Collapsed);
	AlertBannerTextSlot = RootCanvas->AddChildToCanvas(AlertBannerText);
	if (AlertBannerTextSlot)
	{
		AlertBannerTextSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		AlertBannerTextSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		AlertBannerTextSlot->SetAutoSize(true);
		AlertBannerTextSlot->SetPosition(FVector2D(0.0f, -20.0f));
	}
}

void USaoMenuWidget::BuildProgressionPanel()
{
	if (!WidgetTree || !RootCanvas)
	{
		return;
	}

	// Белая панель Player Growth с шапочным разделителем (как на референсе).
	ProgPanelTexture = SaoMenuPanelsArt::MakeLeftPanelTexture(this,
		static_cast<int32>(ProgPanelW), static_cast<int32>(ProgPanelH), 76.0f);
	ProgPanelImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ProgPanel"));
	if (ProgPanelTexture)
	{
		ProgPanelImage->SetBrushFromTexture(ProgPanelTexture, false);
	}
	ProgPanelImage->SetColorAndOpacity(FLinearColor::White);
	ProgPanelImage->SetRenderOpacity(0.0f);
	ProgPanelImage->SetVisibility(ESlateVisibility::Collapsed);
	ProgPanelSlot = RootCanvas->AddChildToCanvas(ProgPanelImage);
	if (ProgPanelSlot)
	{
		ProgPanelSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		ProgPanelSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		ProgPanelSlot->SetSize(FVector2D(ProgPanelW, ProgPanelH));
		ProgPanelSlot->SetPosition(FVector2D(0.0f, 0.0f));
		ProgPanelSlot->SetAutoSize(false);
	}

	ProgGraphLayer = WidgetTree->ConstructWidget<USaoProgGraphLayerWidget>(USaoProgGraphLayerWidget::StaticClass(), TEXT("ProgGraphLayer"));
	ProgGraphLayer->SetVisibility(ESlateVisibility::Collapsed);
	ProgGraphLayer->SetRenderOpacity(0.0f);
	ProgGraphSlot = RootCanvas->AddChildToCanvas(ProgGraphLayer);
	if (ProgGraphSlot)
	{
		ProgGraphSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		ProgGraphSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		ProgGraphSlot->SetSize(FVector2D(ProgPanelW, ProgPanelH));
		ProgGraphSlot->SetPosition(FVector2D(0.0f, 0.0f));
		ProgGraphSlot->SetAutoSize(false);
	}

	auto MakeText = [this](const TCHAR* Name, const FString& InitialText, float Size,
		const FLinearColor& Color, ETextJustify::Type Justify, bool bWrap = false) -> UTextBlock*
	{
		UTextBlock* Block = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		Block->SetText(FText::FromString(InitialText));
		Block->SetFont(FCoreStyle::GetDefaultFontStyle(FName(TEXT("Bold")), Size));
		Block->SetColorAndOpacity(FSlateColor(Color));
		Block->SetJustification(Justify);
		Block->SetAutoWrapText(bWrap);
		Block->SetRenderOpacity(0.0f);
		Block->SetVisibility(ESlateVisibility::Collapsed);
		return Block;
	};

	auto PlaceText = [this](UTextBlock* Block, float X, float Y, const FVector2D& Alignment,
		bool bAutoSize, float Width = 0.0f, float Height = 0.0f) -> UCanvasPanelSlot*
	{
		UCanvasPanelSlot* Slot = RootCanvas->AddChildToCanvas(Block);
		Slot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		Slot->SetAlignment(Alignment);
		Slot->SetPosition(FVector2D(X, Y));
		if (bAutoSize)
		{
			Slot->SetAutoSize(true);
		}
		else
		{
			Slot->SetAutoSize(false);
			Slot->SetSize(FVector2D(Width, Height));
		}
		return Slot;
	};

	auto PlaceImage = [this](UImage* Image, float X, float Y, float W, float H) -> UCanvasPanelSlot*
	{
		UCanvasPanelSlot* Slot = RootCanvas->AddChildToCanvas(Image);
		Slot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		Slot->SetAlignment(FVector2D(0.5f, 0.5f));
		Slot->SetPosition(FVector2D(X, Y));
		Slot->SetSize(FVector2D(W, H));
		Slot->SetAutoSize(false);
		return Slot;
	};

	const FLinearColor TextDark = SrgbToWidgetTint(0.16f, 0.17f, 0.19f);
	const FLinearColor TextGrey = SrgbToWidgetTint(0.42f, 0.44f, 0.47f);
	const FLinearColor TextSoft = SrgbToWidgetTint(0.58f, 0.60f, 0.63f);

	ProgTitleText = MakeText(TEXT("ProgTitle"), TEXT("Player Growth"), 34.0f, TextDark, ETextJustify::Center);
	ProgTitleSlot = PlaceText(ProgTitleText, 0.0f, -360.0f, FVector2D(0.5f, 0.5f), true);

	ProgStrengthText = MakeText(TEXT("ProgStrength"), TEXT("Strength level: 0"), 20.0f, TextDark, ETextJustify::Left);
	ProgStrengthSlot = PlaceText(ProgStrengthText, -470.0f, -288.0f, FVector2D(0.0f, 0.5f), true);

	ProgMatrixText = MakeText(TEXT("ProgMatrix"), TEXT("Attribute Matrix"), 20.0f, TextDark, ETextJustify::Center);
	ProgMatrixSlot = PlaceText(ProgMatrixText, 0.0f, -288.0f, FVector2D(0.5f, 0.5f), true);

	ProgAgilityText = MakeText(TEXT("ProgAgility"), TEXT("Agility level: 0"), 20.0f, TextDark, ETextJustify::Right);
	ProgAgilitySlot = PlaceText(ProgAgilityText, 470.0f, -288.0f, FVector2D(1.0f, 0.5f), true);

	// Красный крестик закрытия (низ слева).
	ProgCloseImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ProgClose"));
	if (ConfirmCancelTexture)
	{
		ProgCloseImage->SetBrushFromTexture(ConfirmCancelTexture, false);
	}
	ProgCloseImage->SetColorAndOpacity(SrgbToWidgetTint(224.0f / 255.0f, 74.0f / 255.0f, 101.0f / 255.0f));
	ProgCloseImage->SetRenderOpacity(0.0f);
	ProgCloseImage->SetVisibility(ESlateVisibility::Collapsed);
	ProgCloseSlot = PlaceImage(ProgCloseImage, ProgCloseCenterX, ProgCloseCenterY, ProgCloseDiameter, ProgCloseDiameter);

	// Плашка Upgrade STR.
	ProgUpgradeTexture = SaoMenuProgArt::MakeRoundedRectTexture(this, static_cast<int32>(ProgUpgradeW), static_cast<int32>(ProgUpgradeH), 14.0f);
	ProgUpgradeImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ProgUpgradeStr"));
	if (ProgUpgradeTexture)
	{
		ProgUpgradeImage->SetBrushFromTexture(ProgUpgradeTexture, false);
	}
	ProgUpgradeImage->SetColorAndOpacity(SrgbToWidgetTint(0.78f, 0.80f, 0.83f));
	ProgUpgradeImage->SetRenderOpacity(0.0f);
	ProgUpgradeImage->SetVisibility(ESlateVisibility::Collapsed);
	ProgUpgradeSlot = PlaceImage(ProgUpgradeImage, ProgUpgradeCenterX, ProgUpgradeCenterY, ProgUpgradeW, ProgUpgradeH);

	ProgUpgradeLabel = MakeText(TEXT("ProgUpgradeLabel"), TEXT("Upgrade STR"), 22.0f, TextDark, ETextJustify::Center);
	ProgUpgradeLabelSlot = PlaceText(ProgUpgradeLabel, ProgUpgradeCenterX, ProgUpgradeCenterY, FVector2D(0.5f, 0.5f), true);

	// Плашка Upgrade AGI.
	ProgUpgradeAgiImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ProgUpgradeAgi"));
	if (ProgUpgradeTexture)
	{
		ProgUpgradeAgiImage->SetBrushFromTexture(ProgUpgradeTexture, false);
	}
	ProgUpgradeAgiImage->SetColorAndOpacity(SrgbToWidgetTint(0.78f, 0.80f, 0.83f));
	ProgUpgradeAgiImage->SetRenderOpacity(0.0f);
	ProgUpgradeAgiImage->SetVisibility(ESlateVisibility::Collapsed);
	ProgUpgradeAgiSlot = PlaceImage(ProgUpgradeAgiImage, ProgUpgradeAgiCenterX, ProgUpgradeAgiCenterY, ProgUpgradeW, ProgUpgradeH);

	ProgUpgradeAgiLabel = MakeText(TEXT("ProgUpgradeAgiLabel"), TEXT("Upgrade AGI"), 22.0f, TextDark, ETextJustify::Center);
	ProgUpgradeAgiLabelSlot = PlaceText(ProgUpgradeAgiLabel, ProgUpgradeAgiCenterX, ProgUpgradeAgiCenterY, FVector2D(0.5f, 0.5f), true);

	// Белый кружок с числом очков навыков.
	ProgSpBadgeImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ProgSpBadge"));
	if (UTexture2D* Circle = MakeSolidCircleTexture(static_cast<int32>(ProgSpDiameter)))
	{
		ProgSpBadgeImage->SetBrushFromTexture(Circle, false);
	}
	ProgSpBadgeImage->SetColorAndOpacity(FLinearColor::White);
	ProgSpBadgeImage->SetRenderOpacity(0.0f);
	ProgSpBadgeImage->SetVisibility(ESlateVisibility::Collapsed);
	ProgSpBadgeSlot = PlaceImage(ProgSpBadgeImage, ProgSpCenterX, ProgSpCenterY, ProgSpDiameter, ProgSpDiameter);

	ProgSpText = MakeText(TEXT("ProgSp"), TEXT("3"), 40.0f, TextDark, ETextJustify::Center);
	ProgSpSlot = PlaceText(ProgSpText, ProgSpCenterX, ProgSpCenterY, FVector2D(0.5f, 0.5f), true);

	// --- левая карточка статов ---
	ProgCardTexture = SaoMenuPanelsArt::MakeLeftPanelTexture(this,
		static_cast<int32>(ProgCardW), static_cast<int32>(ProgCardH), 60.0f);
	ProgCardImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ProgCard"));
	if (ProgCardTexture)
	{
		ProgCardImage->SetBrushFromTexture(ProgCardTexture, false);
	}
	ProgCardImage->SetColorAndOpacity(FLinearColor::White);
	ProgCardImage->SetRenderOpacity(0.0f);
	ProgCardImage->SetVisibility(ESlateVisibility::Collapsed);
	ProgCardSlot = PlaceImage(ProgCardImage, ProgCardCenterX, ProgCardCenterY, ProgCardW, ProgCardH);

	ProgCardNameText = MakeText(TEXT("ProgCardName"), TEXT("Dorten1337 a034"), 26.0f, TextDark, ETextJustify::Center);
	ProgCardNameSlot = PlaceText(ProgCardNameText, ProgCardCenterX, ProgCardCenterY - ProgCardH * 0.5f + 30.0f, FVector2D(0.5f, 0.5f), true);

	static const TCHAR* StatLabels[ProgStatRowCount] = {
		TEXT("Health"), TEXT("Health regen"), TEXT("Strength"), TEXT("Dexterity"), TEXT("Defense"), TEXT("Agility"), TEXT("Carry")
	};
	ProgStatLabels.SetNum(ProgStatRowCount);
	ProgStatLabelSlots.SetNum(ProgStatRowCount);
	ProgStatValues.SetNum(ProgStatRowCount);
	ProgStatValueSlots.SetNum(ProgStatRowCount);
	const float StatStartY = ProgCardCenterY - ProgCardH * 0.5f + 90.0f;
	for (int32 Row = 0; Row < ProgStatRowCount; ++Row)
	{
		const float RowY = StatStartY + Row * ProgCardStatPitch;
		UTextBlock* Label = MakeText(*FString::Printf(TEXT("ProgStatLabel%d"), Row), StatLabels[Row], 18.0f, TextGrey, ETextJustify::Left);
		ProgStatLabels[Row] = Label;
		ProgStatLabelSlots[Row] = PlaceText(Label, ProgCardCenterX - ProgCardW * 0.5f + 20.0f, RowY, FVector2D(0.0f, 0.5f), true);

		UTextBlock* Value = MakeText(*FString::Printf(TEXT("ProgStatValue%d"), Row), TEXT("0"), 18.0f, TextDark, ETextJustify::Right);
		ProgStatValues[Row] = Value;
		ProgStatValueSlots[Row] = PlaceText(Value, ProgCardCenterX + ProgCardW * 0.5f - 20.0f, RowY, FVector2D(1.0f, 0.5f), true);
	}

	// Серая плашка Return to menu со стрелкой.
	ProgReturnTexture = SaoMenuProgArt::MakeRoundedRectTexture(this, 340, 46, 12.0f);
	ProgReturnImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ProgReturn"));
	if (ProgReturnTexture)
	{
		ProgReturnImage->SetBrushFromTexture(ProgReturnTexture, false);
	}
	ProgReturnImage->SetColorAndOpacity(SrgbToWidgetTint(0.80f, 0.81f, 0.83f));
	ProgReturnImage->SetRenderOpacity(0.0f);
	ProgReturnImage->SetVisibility(ESlateVisibility::Collapsed);
	ProgReturnSlot = PlaceImage(ProgReturnImage, ProgCardCenterX, ProgReturnCenterY, 340.0f, 46.0f);

	ProgReturnLabel = MakeText(TEXT("ProgReturnLabel"), TEXT("Return to menu"), 18.0f, TextGrey, ETextJustify::Left);
	ProgReturnLabelSlot = PlaceText(ProgReturnLabel, ProgCardCenterX - 130.0f, ProgReturnCenterY, FVector2D(0.0f, 0.5f), true);

	// Чёрный кружок с «?» и подсказкой под карточкой.
	ProgNoPointTexture = MakeSolidCircleTexture(static_cast<int32>(86.0f));
	ProgNoPointImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ProgNoPoint"));
	if (ProgNoPointTexture)
	{
		ProgNoPointImage->SetBrushFromTexture(ProgNoPointTexture, false);
	}
	ProgNoPointImage->SetColorAndOpacity(SrgbToWidgetTint(0.08f, 0.09f, 0.10f));
	ProgNoPointImage->SetRenderOpacity(0.0f);
	ProgNoPointImage->SetVisibility(ESlateVisibility::Collapsed);
	ProgNoPointSlot = PlaceImage(ProgNoPointImage, ProgCardCenterX, 330.0f, 86.0f, 86.0f);

	ProgNoPointMark = MakeText(TEXT("ProgNoPointMark"), TEXT("?"), 46.0f, FLinearColor::White, ETextJustify::Center);
	ProgNoPointMarkSlot = PlaceText(ProgNoPointMark, ProgCardCenterX, 330.0f, FVector2D(0.5f, 0.5f), true);

	ProgHintTitleText = MakeText(TEXT("ProgHintTitle"), TEXT("No point selected"), 22.0f, FLinearColor::White, ETextJustify::Center);
	ProgHintTitleSlot = PlaceText(ProgHintTitleText, ProgCardCenterX, 392.0f, FVector2D(0.5f, 0.5f), true);

	ProgHintBodyText = MakeText(TEXT("ProgHintBody"), TEXT("Select a node to see details"), 14.0f, SrgbToWidgetTint(0.86f, 0.87f, 0.89f), ETextJustify::Center);
	ProgHintBodySlot = PlaceText(ProgHintBodyText, ProgCardCenterX, 416.0f, FVector2D(0.5f, 0.5f), true);

	// Иконки узлов (белые глифы поверх тёмных дисков, рисуемых слоем графа).
	const TArray<FSaoProgressionNodeDef>& Defs = USaoProgressionSubsystem::GetNodeDefs();
	ProgNodeIcons.SetNum(Defs.Num());
	ProgNodeIconSlots.SetNum(Defs.Num());
	for (int32 Id = 0; Id < Defs.Num(); ++Id)
	{
		const FSaoProgressionNodeDef& Def = Defs[Id];
		const FVector2D Center = ProgNodeCenterCanvas(Id);

		UImage* Icon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(),
			*FString::Printf(TEXT("ProgNodeIcon%d"), Id));
		if (UTexture2D* IconTex = LoadObject<UTexture2D>(nullptr, Def.IconPath))
		{
			Icon->SetBrushFromTexture(IconTex, false);
		}
		Icon->SetColorAndOpacity(FLinearColor::White);
		Icon->SetRenderOpacity(0.0f);
		Icon->SetVisibility(ESlateVisibility::Collapsed);
		const float IconSize = Def.RadiusPx * 1.10f;
		ProgNodeIcons[Id] = Icon;
		ProgNodeIconSlots[Id] = PlaceImage(Icon, Center.X, Center.Y, IconSize, IconSize);
	}

	RefreshProgressionTexts();
}

void USaoMenuWidget::RefreshProgressionTexts()
{
	const TArray<FSaoProgressionNodeDef>& Defs = USaoProgressionSubsystem::GetNodeDefs();

	const int32 StrengthLevel = (Defs.Num() > 2 ? ProgModel.Ranks[2] : 0) + (Defs.Num() > 7 ? ProgModel.Ranks[7] : 0);
	const int32 AgilityLevel = (Defs.Num() > 4 ? ProgModel.Ranks[4] : 0) + (Defs.Num() > 6 ? ProgModel.Ranks[6] : 0);

	if (ProgStrengthText)
	{
		ProgStrengthText->SetText(FText::FromString(FString::Printf(TEXT("Strength level: %d"), StrengthLevel)));
	}
	if (ProgAgilityText)
	{
		ProgAgilityText->SetText(FText::FromString(FString::Printf(TEXT("Agility level: %d"), AgilityLevel)));
	}
	if (ProgSpText)
	{
		ProgSpText->SetText(FText::FromString(FString::Printf(TEXT("%d"), ProgModel.SkillPoints)));
	}

	const int32 Health = FMath::RoundToInt(250.0f + ProgModel.Bonuses.BonusMaxHealth);
	const FString StatValues[ProgStatRowCount] = {
		FString::Printf(TEXT("%d"), Health),
		TEXT("0"),
		FString::Printf(TEXT("%d"), StrengthLevel),
		TEXT("1"),
		TEXT("0"),
		FString::Printf(TEXT("%d"), AgilityLevel),
		TEXT("100")
	};
	for (int32 Row = 0; Row < ProgStatRowCount && Row < ProgStatValues.Num(); ++Row)
	{
		if (ProgStatValues[Row])
		{
			ProgStatValues[Row]->SetText(FText::FromString(StatValues[Row]));
		}
	}

	const bool bHasSelection = Defs.IsValidIndex(ProgSelectedNode);
	if (ProgHintTitleText)
	{
		ProgHintTitleText->SetText(FText::FromString(bHasSelection ? Defs[ProgSelectedNode].Title : TEXT("No point selected")));
	}
	if (ProgHintBodyText)
	{
		ProgHintBodyText->SetText(FText::FromString(bHasSelection ? Defs[ProgSelectedNode].Description : TEXT("Select a node to see details")));
	}
	if (ProgNoPointMark)
	{
		ProgNoPointMark->SetText(FText::FromString(bHasSelection ? TEXT("") : TEXT("?")));
	}

	// Иконки узлов: у выбранного узла диск оранжевый — глиф прячем, как на референсе.
	for (int32 Id = 0; Id < Defs.Num() && Id < ProgNodeIcons.Num(); ++Id)
	{
		if (ProgNodeIcons[Id])
		{
			const bool bSelected = (Id == ProgSelectedNode);
			ProgNodeIcons[Id]->SetColorAndOpacity((bSelected || Id == 0)
				? FLinearColor(1.0f, 1.0f, 1.0f, 0.0f)
				: FLinearColor::White);
		}
	}
}

void USaoMenuWidget::SetProgressionModel(const FSaoProgressionViewModel& InModel)
{
	ProgModel = InModel;
	RefreshProgressionTexts();
	RefreshAvatarTexts();
}

void USaoMenuWidget::SetProgressionSelectedNode(int32 NodeId)
{
	ProgSelectedNode = (NodeId == INDEX_NONE) ? INDEX_NONE : FMath::Clamp(NodeId, 0, ProgNodeCount - 1);
	RefreshProgressionTexts();
}

void USaoMenuWidget::BuildAppraisalPanel()
{
	if (!WidgetTree || !RootCanvas)
	{
		return;
	}

	AppraisalPanelTexture = SaoMenuPanelsArt::MakeLeftPanelTexture(this,
		static_cast<int32>(AppraisalPanelW), static_cast<int32>(AppraisalPanelH), 76.0f);
	AppraisalPanelImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AppraisalPanel"));
	if (AppraisalPanelTexture)
	{
		AppraisalPanelImage->SetBrushFromTexture(AppraisalPanelTexture, false);
	}
	AppraisalPanelImage->SetColorAndOpacity(FLinearColor::White);
	AppraisalPanelImage->SetRenderOpacity(0.0f);
	AppraisalPanelImage->SetVisibility(ESlateVisibility::Collapsed);
	AppraisalPanelSlot = RootCanvas->AddChildToCanvas(AppraisalPanelImage);
	if (AppraisalPanelSlot)
	{
		AppraisalPanelSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		AppraisalPanelSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		AppraisalPanelSlot->SetSize(FVector2D(AppraisalPanelW, AppraisalPanelH));
		AppraisalPanelSlot->SetPosition(FVector2D(0.0f, 0.0f));
		AppraisalPanelSlot->SetAutoSize(false);
	}

	auto MakeText = [this](const TCHAR* Name, const FString& InitialText, float Size,
		const FLinearColor& Color, ETextJustify::Type Justify, bool bWrap = false) -> UTextBlock*
	{
		UTextBlock* Block = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		Block->SetText(FText::FromString(InitialText));
		Block->SetFont(FCoreStyle::GetDefaultFontStyle(FName(TEXT("Bold")), Size));
		Block->SetColorAndOpacity(FSlateColor(Color));
		Block->SetJustification(Justify);
		Block->SetAutoWrapText(bWrap);
		Block->SetRenderOpacity(0.0f);
		Block->SetVisibility(ESlateVisibility::Collapsed);
		return Block;
	};

	auto PlaceText = [this](UTextBlock* Block, float X, float Y, const FVector2D& Alignment,
		bool bAutoSize, float Width = 0.0f, float Height = 0.0f) -> UCanvasPanelSlot*
	{
		UCanvasPanelSlot* Slot = RootCanvas->AddChildToCanvas(Block);
		Slot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		Slot->SetAlignment(Alignment);
		Slot->SetPosition(FVector2D(X, Y));
		if (bAutoSize)
		{
			Slot->SetAutoSize(true);
		}
		else
		{
			Slot->SetAutoSize(false);
			Slot->SetSize(FVector2D(Width, Height));
		}
		return Slot;
	};

	auto PlaceImage = [this](UImage* Image, float X, float Y, float W, float H) -> UCanvasPanelSlot*
	{
		UCanvasPanelSlot* Slot = RootCanvas->AddChildToCanvas(Image);
		Slot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		Slot->SetAlignment(FVector2D(0.5f, 0.5f));
		Slot->SetPosition(FVector2D(X, Y));
		Slot->SetSize(FVector2D(W, H));
		Slot->SetAutoSize(false);
		return Slot;
	};

	const FLinearColor TextDark = SrgbToWidgetTint(0.16f, 0.17f, 0.19f);
	const FLinearColor TextGrey = SrgbToWidgetTint(0.38f, 0.40f, 0.43f);

	// Тонкие разделители шапки и строки имени — как на референсе Appraisal.
	AppraisalDividerTexture = MakeSolidCircleTexture(32);
	const FLinearColor DividerTint = SrgbToWidgetTint(0.60f, 0.61f, 0.64f);
	AppraisalHeaderDivider = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AppraisalHeaderDivider"));
	if (AppraisalDividerTexture)
	{
		AppraisalHeaderDivider->SetBrushFromTexture(AppraisalDividerTexture, false);
	}
	AppraisalHeaderDivider->SetColorAndOpacity(DividerTint);
	AppraisalHeaderDivider->SetRenderOpacity(0.0f);
	AppraisalHeaderDivider->SetVisibility(ESlateVisibility::Collapsed);
	AppraisalHeaderDividerSlot = PlaceImage(AppraisalHeaderDivider, 0.0f, -314.0f, 940.0f, 4.0f);

	AppraisalNameDivider = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AppraisalNameDivider"));
	if (AppraisalDividerTexture)
	{
		AppraisalNameDivider->SetBrushFromTexture(AppraisalDividerTexture, false);
	}
	AppraisalNameDivider->SetColorAndOpacity(DividerTint);
	AppraisalNameDivider->SetRenderOpacity(0.0f);
	AppraisalNameDivider->SetVisibility(ESlateVisibility::Collapsed);
	AppraisalNameDividerSlot = PlaceImage(AppraisalNameDivider, 0.0f, -214.0f, 940.0f, 4.0f);

	AppraisalTitleText = MakeText(TEXT("AppraisalTitle"), TEXT("Appraisal"), 34.0f, TextDark, ETextJustify::Center);
	AppraisalTitleSlot = PlaceText(AppraisalTitleText, 0.0f, -360.0f, FVector2D(0.5f, 0.5f), true);

	// Иконка предмета в тёмном кружке (как на референсе).
	AppraisalIconDisc = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AppraisalIconDisc"));
	if (UTexture2D* Circle = MakeSolidCircleTexture(64))
	{
		AppraisalIconDisc->SetBrushFromTexture(Circle, false);
	}
	AppraisalIconDisc->SetColorAndOpacity(SrgbToWidgetTint(0.34f, 0.35f, 0.37f));
	AppraisalIconDisc->SetRenderOpacity(0.0f);
	AppraisalIconDisc->SetVisibility(ESlateVisibility::Collapsed);
	AppraisalIconDiscSlot = PlaceImage(AppraisalIconDisc, -400.0f, -250.0f, 64.0f, 64.0f);

	AppraisalIconImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AppraisalIcon"));
	AppraisalIconImage->SetColorAndOpacity(FLinearColor::White);
	AppraisalIconImage->SetRenderOpacity(0.0f);
	AppraisalIconImage->SetVisibility(ESlateVisibility::Collapsed);
	AppraisalIconSlot = PlaceImage(AppraisalIconImage, -400.0f, -250.0f, 36.0f, 36.0f);

	AppraisalNameText = MakeText(TEXT("AppraisalName"), TEXT("Bronze Sword +0"), 24.0f, TextDark, ETextJustify::Left);
	AppraisalNameSlot = PlaceText(AppraisalNameText, -350.0f, -272.0f, FVector2D(0.0f, 0.5f), true);

	AppraisalSubtitleText = MakeText(TEXT("AppraisalSubtitle"), TEXT("One Handed / Short Sword"), 15.0f, TextGrey, ETextJustify::Left);
	AppraisalSubtitleSlot = PlaceText(AppraisalSubtitleText, -350.0f, -240.0f, FVector2D(0.0f, 0.5f), true);

	AppraisalCol1Texts.SetNum(5);
	AppraisalCol1Slots.SetNum(5);
	AppraisalCol2Texts.SetNum(5);
	AppraisalCol2Slots.SetNum(5);
	for (int32 Row = 0; Row < 5; ++Row)
	{
		const float RowY = -190.0f + Row * 34.0f;
		UTextBlock* L1 = MakeText(*FString::Printf(TEXT("AppraisalCol1_%d"), Row), TEXT(""), 16.0f, TextDark, ETextJustify::Left);
		AppraisalCol1Texts[Row] = L1;
		AppraisalCol1Slots[Row] = PlaceText(L1, -440.0f, RowY, FVector2D(0.0f, 0.5f), true);

		UTextBlock* L2 = MakeText(*FString::Printf(TEXT("AppraisalCol2_%d"), Row), TEXT(""), 16.0f, TextDark, ETextJustify::Left);
		AppraisalCol2Texts[Row] = L2;
		AppraisalCol2Slots[Row] = PlaceText(L2, -120.0f, RowY, FVector2D(0.0f, 0.5f), true);
	}

	AppraisalDescText = MakeText(TEXT("AppraisalDesc"), TEXT(""), 16.0f, TextDark, ETextJustify::Left, true);
	AppraisalDescSlot = PlaceText(AppraisalDescText, -440.0f, -20.0f, FVector2D(0.0f, 0.0f), false, 470.0f, 120.0f);

	AppraisalSellText = MakeText(TEXT("AppraisalSell"), TEXT("Sell Value: 210"), 16.0f, TextDark, ETextJustify::Left);
	AppraisalSellSlot = PlaceText(AppraisalSellText, -120.0f, 110.0f, FVector2D(0.0f, 0.5f), true);

	AppraisalSkinText = MakeText(TEXT("AppraisalSkin"), TEXT("Skin: Normal"), 16.0f, TextDark, ETextJustify::Left);
	AppraisalSkinSlot = PlaceText(AppraisalSkinText, -120.0f, 144.0f, FVector2D(0.0f, 0.5f), true);

	// 3D-модель предмета (рендер-таргет SceneCapture).
	AppraisalModelImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AppraisalModel"));
	AppraisalModelImage->SetColorAndOpacity(FLinearColor::White);
	AppraisalModelImage->SetRenderOpacity(0.0f);
	AppraisalModelImage->SetVisibility(ESlateVisibility::Collapsed);
	AppraisalModelSlot = PlaceImage(AppraisalModelImage, 290.0f, 0.0f, 380.0f, 440.0f);

	// Синяя кнопка подтверждения (круг с кольцом).
	AppraisalConfirmTexture = ConfirmAcceptTexture;
	AppraisalConfirmImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AppraisalConfirm"));
	if (AppraisalConfirmTexture)
	{
		AppraisalConfirmImage->SetBrushFromTexture(AppraisalConfirmTexture, false);
	}
	AppraisalConfirmImage->SetColorAndOpacity(SrgbToWidgetTint(0.23f, 0.51f, 0.77f));
	AppraisalConfirmImage->SetRenderOpacity(0.0f);
	AppraisalConfirmImage->SetVisibility(ESlateVisibility::Collapsed);
	AppraisalConfirmSlot = PlaceImage(AppraisalConfirmImage, AppraisalConfirmCenterX, AppraisalConfirmCenterY,
		AppraisalConfirmDiameter, AppraisalConfirmDiameter);
}

void USaoMenuWidget::SetAppraisalOpen(bool bOpen)
{
	if (bAppraisalOpen != bOpen)
	{
		bAppraisalOpen = bOpen;
	}
}

void USaoMenuWidget::SetAppraisalView(const FSaoAppraisalView& InView)
{
	AppraisalView = InView;
	if (AppraisalNameText)
	{
		AppraisalNameText->SetText(FText::FromString(AppraisalView.Name));
	}
	if (AppraisalSubtitleText)
	{
		AppraisalSubtitleText->SetText(FText::FromString(AppraisalView.Subtitle));
	}
	for (int32 Row = 0; Row < 5; ++Row)
	{
		if (AppraisalCol1Texts.IsValidIndex(Row) && AppraisalCol1Texts[Row])
		{
			AppraisalCol1Texts[Row]->SetText(FText::FromString(AppraisalView.Col1[Row]));
		}
		if (AppraisalCol2Texts.IsValidIndex(Row) && AppraisalCol2Texts[Row])
		{
			AppraisalCol2Texts[Row]->SetText(FText::FromString(AppraisalView.Col2[Row]));
		}
	}
	if (AppraisalDescText)
	{
		AppraisalDescText->SetText(FText::FromString(AppraisalView.Description));
	}
	if (AppraisalSellText)
	{
		AppraisalSellText->SetText(FText::FromString(AppraisalView.SellValue));
	}
	if (AppraisalSkinText)
	{
		AppraisalSkinText->SetText(FText::FromString(AppraisalView.Skin));
	}
}

void USaoMenuWidget::SetAppraisalModelTexture(UTexture* InTexture)
{
	AppraisalModelTexture = InTexture;
	if (AppraisalModelImage)
	{
		if (InTexture)
		{
			FSlateBrush Brush;
			Brush.DrawAs = ESlateBrushDrawType::Image;
			Brush.TintColor = FSlateColor(FLinearColor::White);
			Brush.SetResourceObject(InTexture);
			Brush.ImageSize = FVector2f(380.0f, 440.0f);
			AppraisalModelImage->SetBrush(Brush);
		}
		AppraisalModelImage->SetVisibility(InTexture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void USaoMenuWidget::SetAppraisalIconTexture(UTexture2D* InTexture)
{
	if (AppraisalIconImage && InTexture)
	{
		AppraisalIconImage->SetBrushFromTexture(InTexture, false);
	}
}

void USaoMenuWidget::SetProgressionPressedNode(int32 NodeId, bool bPressedNow)
{
	ProgPressedNode = bPressedNow ? FMath::Clamp(NodeId, 0, ProgNodeCount - 1) : INDEX_NONE;
}

void USaoMenuWidget::SetProgressionOpen(bool bOpen)
{
	if (bProgressionOpen != bOpen)
	{
		bProgressionOpen = bOpen;
		ProgTime = 0.0f;
		if (!bOpen)
		{
			ProgPressedNode = INDEX_NONE;
		}
	}
}

void USaoMenuWidget::TriggerProgressionUpgradeFlash()
{
	ProgUpgradeFlash = 1.0f;
}

void USaoMenuWidget::SetAvatarDisplayName(const FString& InName)
{
	AvatarDisplayName = InName.IsEmpty() ? FString(TEXT("quizy")) : InName;
	if (AvatarNameText)
	{
		AvatarNameText->SetText(FText::FromString(AvatarDisplayName));
	}
	RefreshAvatarTexts();
	RefreshPartyTexts();
}

void USaoMenuWidget::RefreshAvatarTexts()
{
	if (AvatarStatValues.Num() < AvatarStatRowCount)
	{
		return;
	}
	const int32 TotalSec = FMath::FloorToInt(PlaytimeSeconds);
	const int32 Hours = TotalSec / 3600;
	const int32 Mins = (TotalSec % 3600) / 60;
	const int32 Secs = TotalSec % 60;
	const float EffectiveHp = 250.0f + ProgModel.Bonuses.BonusMaxHealth;

	const FDateTime Now = FDateTime::Now();
	const FString Vals[AvatarStatRowCount] = {
		FString::Printf(TEXT("%d"), ProgModel.Level),
		FString::Printf(TEXT("%d"), ProgModel.Exp),
		FString::Printf(TEXT("%d"), ProgModel.ExpToNextLevel),
		FString::Printf(TEXT("%.0f"), EffectiveHp),
		FString::Printf(TEXT("%d"), ProgModel.Col),
		FString::Printf(TEXT("%d:%02d:%02d"), Hours, Mins, Secs),
		FString::Printf(TEXT("%02d:%02d:%02d"), Now.GetHour(), Now.GetMinute(), Now.GetSecond())
	};
	for (int32 r = 0; r < AvatarStatRowCount; ++r)
	{
		if (AvatarStatValues[r])
		{
			AvatarStatValues[r]->SetText(FText::FromString(Vals[r]));
		}
	}
}

void USaoMenuWidget::RefreshPartyTexts()
{
	if (!PartyBodyText)
	{
		return;
	}
	if (!bInParty)
	{
		PartyBodyText->SetText(FText::FromString(TEXT("You are currently not in a party")));
	}
	else
	{
		PartyBodyText->SetText(FText::FromString(FString::Printf(
			TEXT("Party Leader\n%s\n\nParty Members\n%s"),
			*AvatarDisplayName, *AvatarDisplayName)));
	}
}

FVector2D USaoMenuWidget::Sub3CenterCanvas(int32 Index) const
{
	const float ParentY = SubItemCenterCanvas(FMath::Clamp(Sub3ParentSub2, 0, SubItemCount - 1)).Y;
	const float HalfSpan = (FMath::Max(Sub3Count, 1) - 1) * 0.5f * SubItemPitch;
	const float MinCenterY = -410.0f + SubItemHeight * 0.5f + HalfSpan;
	const float MaxCenterY = 400.0f - SubItemHeight * 0.5f - HalfSpan;
	const float CenterY = FMath::Clamp(ParentY, MinCenterY, MaxCenterY);
	const float TopY = CenterY - HalfSpan;
	return FVector2D(Sub3OffsetX, TopY + Index * SubItemPitch);
}

FVector2D USaoMenuWidget::Sub3ActionCenterCanvas(int32 ActionIndex) const
{
	const int32 Row = FMath::Clamp(Sub3ActionRow, 0, FMath::Max(Sub3Count - 1, 0));
	const FVector2D RowC = Sub3CenterCanvas(Row);
	static constexpr float Offsets[Sub3ActionCount] = { -58.0f, 26.0f, 110.0f };
	const int32 Clamped = FMath::Clamp(ActionIndex, 0, Sub3ActionCount - 1);
	return FVector2D(Sub3OffsetX + Offsets[Clamped], RowC.Y);
}

FVector2D USaoMenuWidget::Sub4CenterCanvas(int32 Index) const
{
	const float ParentY = Sub3CenterCanvas(FMath::Clamp(Sub4ParentSub3, 0, FMath::Max(Sub3Count - 1, 0))).Y;
	const float HalfSpan = (FMath::Max(Sub4Count, 1) - 1) * 0.5f * SubItemPitch;
	const float MinCenterY = -410.0f + SubItemHeight * 0.5f + HalfSpan;
	const float MaxCenterY = 400.0f - SubItemHeight * 0.5f - HalfSpan;
	const float CenterY = FMath::Clamp(ParentY, MinCenterY, MaxCenterY);
	const float TopY = CenterY - HalfSpan;
	return FVector2D(Sub4OffsetX, TopY + Index * SubItemPitch);
}

FVector2D USaoMenuWidget::MapButtonCenterCanvas(int32 Index)
{
	return FVector2D(MapCardCenterX + (Index - 1) * 174.0f, MapButtonY);
}

void USaoMenuWidget::SetSub3Items(const TArray<FSubMenuItemView>& Items, int32 ActiveRow, int32 ParentSub2Row)
{
	const int32 NewCount = FMath::Min(Items.Num(), Sub3MaxCount);
	const bool bReopened = (NewCount > 0 && Sub3Count == 0) || (Sub3ParentSub2 != ParentSub2Row);
	Sub3Count = NewCount;
	Sub3ParentSub2 = FMath::Clamp(ParentSub2Row, 0, SubItemCount - 1);
	Sub3HighlightIndex = (ActiveRow >= 0 && ActiveRow < Sub3Count) ? ActiveRow : INDEX_NONE;
	if (bReopened)
	{
		Sub3Time = 0.0f;
	}

	for (int32 j = 0; j < Sub3MaxCount; ++j)
	{
		if (j < Sub3Count)
		{
			if (Sub3Labels[j])
			{
				const FString Text = Items[j].RightValue.IsEmpty()
					? Items[j].Label
					: FString::Printf(TEXT("%s: %s"), *Items[j].Label, *Items[j].RightValue);
				Sub3Labels[j]->SetText(FText::FromString(Text));
			}
			if (Sub3BadgeIcons[j] && Items[j].Icon)
			{
				Sub3BadgeIcons[j]->SetBrushFromTexture(Items[j].Icon, false);
			}
		}
		else
		{
			bSub3Pressed[j] = false;
			Sub3PressAlpha[j] = 0.0f;
		}
	}
	if (Sub3FrameImage && Sub3FrameTextures.IsValidIndex(Sub3Count) && Sub3FrameTextures[Sub3Count])
	{
		Sub3FrameImage->SetBrushFromTexture(Sub3FrameTextures[Sub3Count], false);
	}
}

void USaoMenuWidget::SetSub3HighlightIndex(int32 Index)
{
	Sub3HighlightIndex = (Index >= 0 && Index < Sub3Count) ? Index : INDEX_NONE;
}

void USaoMenuWidget::SetSub3HoverIndex(int32 Index)
{
	Sub3HoverIndex = (Index >= 0 && Index < Sub3Count) ? Index : INDEX_NONE;
}

void USaoMenuWidget::SetSub3ItemPressed(int32 Index, bool bPressedNow)
{
	if (Index >= 0 && Index < Sub3MaxCount)
	{
		bSub3Pressed[Index] = bPressedNow;
	}
}

void USaoMenuWidget::SetSub3ActionRow(int32 RowIndex)
{
	Sub3ActionRow = (RowIndex >= 0 && RowIndex < Sub3Count) ? RowIndex : INDEX_NONE;
}

void USaoMenuWidget::SetSub3ActionHoverIndex(int32 ActionIndex)
{
	Sub3ActionHoverIndex = (ActionIndex >= 0 && ActionIndex < Sub3ActionCount) ? ActionIndex : INDEX_NONE;
}

void USaoMenuWidget::SetSub4Items(const TArray<FSubMenuItemView>& Items, int32 ActiveRow, int32 ParentSub3Row)
{
	const int32 NewCount = FMath::Min(Items.Num(), Sub4MaxCount);
	const bool bReopened = (NewCount > 0 && Sub4Count == 0) || (Sub4ParentSub3 != ParentSub3Row);
	Sub4Count = NewCount;
	Sub4ParentSub3 = FMath::Clamp(ParentSub3Row, 0, Sub3MaxCount - 1);
	Sub4HighlightIndex = (ActiveRow >= 0 && ActiveRow < Sub4Count) ? ActiveRow : INDEX_NONE;
	if (bReopened)
	{
		Sub4Time = 0.0f;
	}

	for (int32 j = 0; j < Sub4MaxCount; ++j)
	{
		if (j < Sub4Count)
		{
			if (Sub4Labels[j])
			{
				const FString Text = Items[j].RightValue.IsEmpty()
					? Items[j].Label
					: FString::Printf(TEXT("%s: %s"), *Items[j].Label, *Items[j].RightValue);
				Sub4Labels[j]->SetText(FText::FromString(Text));
			}
			if (Sub4BadgeIcons[j] && Items[j].Icon)
			{
				Sub4BadgeIcons[j]->SetBrushFromTexture(Items[j].Icon, false);
			}
		}
		else
		{
			bSub4Pressed[j] = false;
			Sub4PressAlpha[j] = 0.0f;
		}
	}
	if (Sub4FrameImage && Sub4FrameTextures.IsValidIndex(Sub4Count) && Sub4FrameTextures[Sub4Count])
	{
		Sub4FrameImage->SetBrushFromTexture(Sub4FrameTextures[Sub4Count], false);
	}
}

void USaoMenuWidget::SetSub4HighlightIndex(int32 Index)
{
	Sub4HighlightIndex = (Index >= 0 && Index < Sub4Count) ? Index : INDEX_NONE;
}

void USaoMenuWidget::SetSub4HoverIndex(int32 Index)
{
	Sub4HoverIndex = (Index >= 0 && Index < Sub4Count) ? Index : INDEX_NONE;
}

void USaoMenuWidget::SetSub4ItemPressed(int32 Index, bool bPressedNow)
{
	if (Index >= 0 && Index < Sub4MaxCount)
	{
		bSub4Pressed[Index] = bPressedNow;
	}
}

void USaoMenuWidget::SetDialogMode(ESaoMenuDialogMode InMode, const FString& InPartyName)
{
	const bool bWasOpen = (DialogMode != ESaoMenuDialogMode::None);
	DialogMode = InMode;
	bConfirmDialogOpen = (DialogMode != ESaoMenuDialogMode::None);
	DialogPartyName = InPartyName;
	if (!bWasOpen && bConfirmDialogOpen)
	{
		DialogTime = 0.0f;
	}
	else if (bConfirmDialogOpen)
	{
		DialogTime = FMath::Max(DialogTime, kSubSlideTime * 0.5f);
	}

	if (ConfirmTitleText && ConfirmBodyText)
	{
		switch (DialogMode)
		{
		case ESaoMenuDialogMode::Logout:
			ConfirmTitleText->SetText(FText::FromString(TEXT("Logout")));
			ConfirmBodyText->SetText(FText::FromString(TEXT("Are you sure you want to log out?")));
			break;
		case ESaoMenuDialogMode::CreateParty:
			ConfirmTitleText->SetText(FText::FromString(TEXT("Create Party")));
			ConfirmBodyText->SetText(FText::FromString(TEXT("Please enter a party name.")));
			if (DialogInputText)
			{
				DialogInputText->SetText(FText::FromString(DialogPartyName.IsEmpty()
					? FString::Printf(TEXT("%s's Party"), *AvatarDisplayName)
					: DialogPartyName));
			}
			break;
		case ESaoMenuDialogMode::PartyCreatedInfo:
			ConfirmTitleText->SetText(FText::FromString(TEXT("Party Creation Successful")));
			ConfirmBodyText->SetText(FText::FromString(TEXT("Your party was successfully created!\nYou can manage it from Party menu.")));
			break;
		case ESaoMenuDialogMode::PartyDetails:
			ConfirmTitleText->SetText(FText::FromString(TEXT("Party Details")));
			ConfirmBodyText->SetText(FText::FromString(FString::Printf(
				TEXT("Member count: 1\n%s (Party Owner)"), *AvatarDisplayName)));
			break;
		case ESaoMenuDialogMode::DisbandParty:
			ConfirmTitleText->SetText(FText::FromString(TEXT("Disband Party")));
			ConfirmBodyText->SetText(FText::FromString(TEXT("Are you sure you want to disband the party?")));
			break;
		default:
			break;
		}
	}
}

void USaoMenuWidget::SetDialogHoverIndex(int32 Index)
{
	DialogHoverIndex = (Index >= 0 && Index < ConfirmButtonCount) ? Index : INDEX_NONE;
}

void USaoMenuWidget::ShowAlertBanner(const FString& Message, float DurationSec)
{
	if (AlertBannerText)
	{
		AlertBannerText->SetText(FText::FromString(Message.IsEmpty()
			? FString(TEXT("This feature is currently\nnot implemented"))
			: Message));
	}
	AlertDuration = FMath::Max(0.8f, DurationSec);
	AlertElapsed = 0.0f;
	bAlertVisible = true;
}

void USaoMenuWidget::HideAlertBanner()
{
	bAlertVisible = false;
	AlertAlpha = 0.0f;
}

void USaoMenuWidget::SetPartyState(bool bInInParty, const FString& InPartyName)
{
	bInParty = bInInParty;
	PartyName = InPartyName;
	RefreshPartyTexts();
}

void USaoMenuWidget::SetMapQuestMode(bool bShowQuests)
{
	bMapShowQuests = bShowQuests;
	if (MapTitleText)
	{
		MapTitleText->SetText(FText::FromString(bShowQuests ? TEXT("Quest List") : TEXT("Map")));
	}
}

void USaoMenuWidget::SetMapZoom(float InZoom)
{
	MapZoom = FMath::Clamp(InZoom, 1.0f, 3.0f);
	if (MapRadarImage)
	{
		MapRadarImage->SetRenderScale(FVector2D(MapZoom, MapZoom));
	}
}

void USaoMenuWidget::SetMapPlayerNormalized(const FVector2D& InNormPos, float InYawDeg)
{
	MapPlayerNorm.X = FMath::Clamp(InNormPos.X, -0.8f, 0.8f);
	MapPlayerNorm.Y = FMath::Clamp(InNormPos.Y, -0.8f, 0.8f);
	MapPlayerYawDeg = InYawDeg;
	if (MapMarkerImage)
	{
		MapMarkerImage->SetRenderTransformAngle(MapPlayerYawDeg + 90.0f);
		if (MapMarkerSlot)
		{
			MapMarkerSlot->SetPosition(FVector2D(MapPlayerNorm.X * 150.0f * MapZoom, MapPlayerNorm.Y * 150.0f * MapZoom));
		}
	}
}

void USaoMenuWidget::SetMapBtnHoverIndex(int32 Index)
{
	MapBtnHoverIndex = (Index >= 0 && Index < MapButtonCount) ? Index : INDEX_NONE;
}

void USaoMenuWidget::SetMapBtnPressed(int32 Index, bool bPressedNow)
{
	if (Index >= 0 && Index < MapButtonCount)
	{
		bMapBtnPressed[Index] = bPressedNow;
	}
}

void USaoMenuWidget::SetAvatarConfirmHovered(bool bHovered)
{
	bAvatarConfirmHovered = bHovered;
}

void USaoMenuWidget::SetProgHoverKind(int32 InHoverClose, int32 InHoverUpgrade, int32 InHoverUpgradeAgi, int32 InHoverNodeId)
{
	bProgHoverClose = (InHoverClose != 0);
	bProgHoverUpgrade = (InHoverUpgrade != 0);
	bProgHoverUpgradeAgi = (InHoverUpgradeAgi != 0);
	ProgHoverNodeId = (InHoverNodeId >= 0 && InHoverNodeId < ProgNodeCount) ? InHoverNodeId : INDEX_NONE;
}

void USaoMenuWidget::SetMenuTime(float InSeconds)
{
	MenuTime = FMath::Max(0.0f, InSeconds);
}

void USaoMenuWidget::SetCloseAlpha(float InAlpha)
{
	CloseAlpha = FMath::Clamp(InAlpha, 0.0f, 1.0f);
}

void USaoMenuWidget::SetButtonPressed(int32 ButtonIndex, bool bPressedNow)
{
	if (ButtonIndex >= 0 && ButtonIndex < ButtonCount)
	{
		bPressed[ButtonIndex] = bPressedNow;
	}
}

void USaoMenuWidget::SetHoverIndex(int32 ButtonIndex)
{
	HoverIndex = (ButtonIndex >= 0 && ButtonIndex < ButtonCount) ? ButtonIndex : INDEX_NONE;
}

void USaoMenuWidget::SetSubHoverIndex(int32 SubIndex)
{
	SubHoverIndex = (SubIndex >= 0 && SubIndex < SubItemCount) ? SubIndex : INDEX_NONE;
}

int32 USaoMenuWidget::SlotIndexFor(int32 ButtonIndex) const
{
	// Выбранный кружок занимает верхнюю позицию рельса, остальные сохраняют порядок
	// исходного списка и сдвигаются вниз. Так нажатая кнопка всегда поднимается наверх,
	// а предыдущая возвращается по своему порядку — например настройки (последние
	// в списке) при любом другом нажатии уезжают в самый низ.
	if (HighlightIndex == INDEX_NONE || ButtonIndex == INDEX_NONE)
	{
		return ButtonIndex;
	}
	if (ButtonIndex == HighlightIndex)
	{
		return 0;
	}
	const int32 Ahead = (ButtonIndex > HighlightIndex) ? ButtonIndex - 1 : ButtonIndex;
	return Ahead + 1;
}

void USaoMenuWidget::SetHighlightIndex(int32 ButtonIndex)
{
	const int32 Clamped = (ButtonIndex >= 0 && ButtonIndex < ButtonCount) ? ButtonIndex : INDEX_NONE;
	if (HighlightIndex != Clamped)
	{
		HighlightIndex = Clamped;
		SubMenuTime = 0.0f;
		Sub3Count = 0;
		Sub4Count = 0;
		Sub3HighlightIndex = INDEX_NONE;
		Sub4HighlightIndex = INDEX_NONE;
		if (Clamped != INDEX_NONE)
		{
			ApplySubMenuContentForButton(Clamped);
		}
	}
}

void USaoMenuWidget::SetSubHighlightIndex(int32 SubIndex)
{
	const int32 Clamped = (SubIndex >= 0 && SubIndex < SubItemCount) ? SubIndex : INDEX_NONE;
	SubHighlightIndex = Clamped;
}

void USaoMenuWidget::SetSubItemPressed(int32 SubIndex, bool bPressedNow)
{
	if (SubIndex >= 0 && SubIndex < SubItemCount)
	{
		bSubPressed[SubIndex] = bPressedNow;
	}
}

void USaoMenuWidget::SetConfirmDialogOpen(bool bOpen)
{
	if (!bOpen)
	{
		SetDialogMode(ESaoMenuDialogMode::None);
	}
	else if (DialogMode == ESaoMenuDialogMode::None)
	{
		SetDialogMode(ESaoMenuDialogMode::Logout);
	}
}

void USaoMenuWidget::SnapLayout()
{
	// Открытие всегда начинается с чистого состояния: иначе после первого сворачивания
	// bClosing оставался включённым и виджет навсегда рисовался прозрачным.
	bClosing = false;
	CloseTime = 0.0f;
	CloseAlpha = 1.0f;
	SubMenuTime = 0.0f;
	Sub3Time = 0.0f;
	Sub4Time = 0.0f;
	DialogTime = 0.0f;
	MenuAlpha = 1.0f;
	DialogMode = ESaoMenuDialogMode::None;
	bConfirmDialogOpen = false;
	bProgressionOpen = false;
	ProgAlpha = 0.0f;
	ProgTime = 0.0f;
	ProgPressedNode = INDEX_NONE;
	ProgUpgradeFlash = 0.0f;
	AvatarCardAlpha = 0.0f;
	LeftCardAlpha = 0.0f;
	Sub3Count = 0;
	Sub4Count = 0;
	bAlertVisible = false;
	AlertAlpha = 0.0f;

	// При открытии кнопки стоят на своих местах: выбранного кружка ещё нет
	// (янтарь и переезд наверх включаются первым нажатием).
	HighlightIndex = INDEX_NONE;
	SubHighlightIndex = INDEX_NONE;
	Sub3HighlightIndex = INDEX_NONE;
	Sub3ActionRow = INDEX_NONE;
	Sub3ActionHoverIndex = INDEX_NONE;
	Sub4HighlightIndex = INDEX_NONE;
	HoverIndex = INDEX_NONE;
	SubHoverIndex = INDEX_NONE;
	Sub3HoverIndex = INDEX_NONE;
	Sub4HoverIndex = INDEX_NONE;
	Sub3ActionHoverAlpha[0] = 0.0f;
	Sub3ActionHoverAlpha[1] = 0.0f;
	Sub3ActionHoverAlpha[2] = 0.0f;
	MapBtnHoverIndex = INDEX_NONE;
	DialogHoverIndex = INDEX_NONE;
	bAvatarConfirmHovered = false;
	ProgHoverNodeId = INDEX_NONE;
	bProgHoverClose = false;
	bProgHoverUpgrade = false;
	for (int32 i = 0; i < ButtonCount; ++i)
	{
		HoldY[i] = (SlotIndexFor(i) - 2) * ButtonPitch;
		DimAlpha[i] = 1.0f;
		PressAlpha[i] = 0.0f;
		bPressed[i] = false;
	}
	for (int32 j = 0; j < SubItemCount; ++j)
	{
		bSubPressed[j] = false;
		SubPressAlpha[j] = 0.0f;
	}
	for (int32 j = 0; j < Sub3MaxCount; ++j)
	{
		bSub3Pressed[j] = false;
		Sub3PressAlpha[j] = 0.0f;
	}
	for (int32 j = 0; j < Sub4MaxCount; ++j)
	{
		bSub4Pressed[j] = false;
		Sub4PressAlpha[j] = 0.0f;
	}
	for (int32 b = 0; b < MapButtonCount; ++b)
	{
		bMapBtnPressed[b] = false;
		MapBtnAlpha[b] = 0.0f;
	}

	// Текстуры перепекаются здесь: правки геометрии подхватываются без перезапуска.
	DiscIdleTexture = MakeDiscTexture(256);
	for (int32 i = 0; i < ButtonCount; ++i)
	{
		if (DiscIdleTexture && ButtonDiscs.IsValidIndex(i) && ButtonDiscs[i])
		{
			ButtonDiscs[i]->SetBrushFromTexture(DiscIdleTexture, false);
		}
	}
	SubItemGlassTexture = MakeSubItemTexture(512, 128);
	for (int32 j = 0; j < SubItemCount; ++j)
	{
		if (SubItemGlassTexture && SubItemPanels.IsValidIndex(j) && SubItemPanels[j])
		{
			SubItemPanels[j]->SetBrushFromTexture(SubItemGlassTexture, false);
			SubItemPanels[j]->SetRenderOpacity(0.0f);
		}
	}
}

void USaoMenuWidget::BeginClose()
{
	bClosing = true;
	CloseTime = 0.0f;
}

float USaoMenuWidget::CloseTotalTime()
{
	// Тот же ритм, что и при открытии: последний кружок стартует через (N-1) шагов.
	return kSlideTime + kStagger * (ButtonCount - 1);
}

void USaoMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	PlaytimeSeconds += InDeltaTime;
	const int32 PrevSec = FMath::FloorToInt(PlaytimeSeconds - InDeltaTime);
	const int32 CurSec = FMath::FloorToInt(PlaytimeSeconds);
	if (CurSec != PrevSec && HighlightIndex == 0)
	{
		RefreshAvatarTexts();
	}

	if (bClosing)
	{
		CloseTime += InDeltaTime;
	}
	else if (HighlightIndex != INDEX_NONE)
	{
		SubMenuTime += InDeltaTime;
		if (Sub3Count > 0)
		{
			Sub3Time += InDeltaTime;
		}
		if (Sub4Count > 0)
		{
			Sub4Time += InDeltaTime;
		}
		if (bConfirmDialogOpen)
		{
			DialogTime += InDeltaTime;
		}
	}

	if (bAlertVisible)
	{
		AlertElapsed += InDeltaTime;
		if (AlertElapsed >= AlertDuration)
		{
			bAlertVisible = false;
		}
	}
	const float AlertTargetAlpha = bAlertVisible ? 1.0f : 0.0f;
	AlertAlpha = FMath::FInterpTo(AlertAlpha, AlertTargetAlpha, InDeltaTime, bAlertVisible ? 18.0f : 9.0f);

	const float GroupAlpha = FMath::Clamp(MenuTime / kGroupFade, 0.0f, 1.0f) * CloseAlpha;

	// Меню уступает место диалогу подтверждения или меню прокачки: рельс и карточка
	// гаснут, пока открыто окно, и возвращаются тем же темпом после выхода из него.
	const float MenuTarget = (bConfirmDialogOpen || bProgressionOpen || bAppraisalOpen) ? 0.0f : 1.0f;
	const float MenuFadeStep = InDeltaTime / kSubSlideTime;
	MenuAlpha = (MenuAlpha < MenuTarget)
		? FMath::Min(MenuAlpha + MenuFadeStep, MenuTarget)
		: FMath::Max(MenuAlpha - MenuFadeStep, MenuTarget);

	// Цвета нажатия считаются здесь, а не в статическом инициализаторе: так правка
	// палитры подхватывается Live Coding без перезапуска PIE.
	const FLinearColor DiscPressed = SrgbToWidgetTint(230.0f / 255.0f, 132.0f / 255.0f, 0.0f);
	const FLinearColor IconPressed = SrgbToWidgetTint(231.0f / 255.0f, 160.0f / 255.0f, 70.0f / 255.0f);

	for (int32 i = 0; i < ButtonCount; ++i)
	{
		float Alpha;
		float SpawnOffset;

		if (bClosing)
		{
			// Закрытие — зеркало открытия: тот же slide и тот же шаг, но ВЕРХНИЙ кружок
			// первым, движение вверх и прозрачность гаснет к половине пути.
			const float Delay = kStagger * i;
			const float K = FMath::Clamp((CloseTime - Delay) / kSlideTime, 0.0f, 1.0f);
			const float Eased = 1.0f - FMath::Pow(1.0f - K, 3.0f);
			Alpha = GroupAlpha * (1.0f - FMath::Clamp(Eased / 0.5f, 0.0f, 1.0f));
			SpawnOffset = Eased * kSpawnOffsetY;
		}
		else
		{
			// Открытие: нижний кружок выезжает первым: delay = step * (N-1-i)
			const float Delay = kStagger * (ButtonCount - 1 - i);
			const float K = FMath::Clamp((MenuTime - Delay) / kSlideTime, 0.0f, 1.0f);
			const float Eased = 1.0f - FMath::Pow(1.0f - K, 3.0f);
			Alpha = GroupAlpha * FMath::Clamp(Eased / 0.5f, 0.0f, 1.0f);
			SpawnOffset = (1.0f - Eased) * kSpawnOffsetY;
		}

		// Анкер слота — центр холста, поэтому это смещение от центра, а не абсолют.
		// HoldY — сглаженная позиция в слоте: выбранный (нажатый) кружок уезжает
		// на верхнюю позицию рельса, остальные сдвигаются, сохраняя свой порядок.
		const float TargetY = (SlotIndexFor(i) - 2) * ButtonPitch;
		HoldY[i] = FMath::FInterpTo(HoldY[i], TargetY, InDeltaTime, kSelectSpeed);
		const float OffsetY = HoldY[i] + SpawnOffset;

		if (ButtonSlots.IsValidIndex(i) && ButtonSlots[i])
		{
			ButtonSlots[i]->SetPosition(FVector2D(ButtonOffsetX, OffsetY));
		}

		// Кольцо нарисовано в текстуре кнопки и тонируется вместе с ней, поэтому
		// отдельных элементов на кольцо нет.
		// Кроссфейд состояния нажатия (0.07 с). Наведение пальцем в 4 см даёт тот же
		// янтарь, что и нажатие: палец ведёшь вдоль рельса — кружки загораются по пути.
		const float Target = (bPressed[i] || i == HoverIndex) ? 1.0f : 0.0f;
		float& A = PressAlpha[i];
		const float Step = InDeltaTime / kPressFade;
		A = (A < Target) ? FMath::Min(A + Step, Target) : FMath::Max(A - Step, Target);

		// Невыбранные кнопки рельса полупрозрачные, но по-прежнему нажимаются.
		// Наведённая пальцем кнопка перестаёт быть полупрозрачной: её видно сразу.
		const float DimTarget = (HighlightIndex != INDEX_NONE && i != HighlightIndex && i != HoverIndex)
			? kUnselectedAlpha : 1.0f;
		float& D = DimAlpha[i];
		D = FMath::FInterpTo(D, DimTarget, InDeltaTime, 18.0f);
		const float ButtonAlpha = Alpha * MenuAlpha * D;

		if (ButtonDiscs.IsValidIndex(i) && ButtonDiscs[i])
		{
			UImage* Disc = ButtonDiscs[i];
			Disc->SetColorAndOpacity(FLinearColor(
				FMath::Lerp(kDiscIdle.R, DiscPressed.R, A),
				FMath::Lerp(kDiscIdle.G, DiscPressed.G, A),
				FMath::Lerp(kDiscIdle.B, DiscPressed.B, A),
				1.0f));
			Disc->SetRenderOpacity(ButtonAlpha);
			if (UCanvasPanelSlot* DiscSlot = Cast<UCanvasPanelSlot>(Disc->Slot))
			{
				DiscSlot->SetPosition(FVector2D(ButtonOffsetX, OffsetY));
			}
		}
		if (ButtonIcons.IsValidIndex(i) && ButtonIcons[i])
		{
			UImage* Icon = ButtonIcons[i];
			Icon->SetColorAndOpacity(FLinearColor(
				FMath::Lerp(kIconIdle.R, IconPressed.R, A),
				FMath::Lerp(kIconIdle.G, IconPressed.G, A),
				FMath::Lerp(kIconIdle.B, IconPressed.B, A),
				1.0f));
			Icon->SetRenderOpacity(ButtonAlpha);
			if (UCanvasPanelSlot* IconCanvasSlot = Cast<UCanvasPanelSlot>(Icon->Slot))
			{
				IconCanvasSlot->SetPosition(FVector2D(ButtonOffsetX, OffsetY));
			}
		}

	}

	// --- 3 стеклянные полоски подменю справа от выбранной кнопки ---
	for (int32 j = 0; j < SubItemCount; ++j)
	{
		if (!SubItemPanels.IsValidIndex(j) || !SubItemPanels[j])
		{
			continue;
		}
		UImage* Panel = SubItemPanels[j];

		float SubAlpha = 0.0f;
		float SlideX = 0.0f;
		if (HighlightIndex != INDEX_NONE)
		{
			const float Delay = kSubStagger * j;
			const float K = FMath::Clamp((SubMenuTime - Delay) / kSubSlideTime, 0.0f, 1.0f);
			const float Eased = 1.0f - FMath::Pow(1.0f - K, 3.0f);
			SubAlpha = GroupAlpha * Eased;
			SlideX = (1.0f - Eased) * kSubSlideOffsetX;

			if (bClosing)
			{
				const float CloseK = FMath::Clamp(CloseTime / kSlideTime, 0.0f, 1.0f);
				SubAlpha *= (1.0f - CloseK);
			}
		}
		// Диалог подтверждения временно убирает карточку с глаз.
		// Если открыт уровень 3 — невыбранные строки 2-го уровня слегка притухают, но остаются читаемыми.
		const float Sub2Dim = (Sub3Count > 0 && j != Sub3ParentSub2 && j != SubHoverIndex) ? 0.86f : 1.0f;
		SubAlpha *= MenuAlpha * Sub2Dim;

		const float Target = (bSubPressed[j] || j == SubHoverIndex) ? 1.0f : 0.0f;
		float& SubA = SubPressAlpha[j];
		const float SubStep = InDeltaTime / kPressFade;
		SubA = (SubA < Target) ? FMath::Min(SubA + SubStep, Target) : FMath::Max(SubA - SubStep, Target);

		Panel->SetColorAndOpacity(FLinearColor(
			FMath::Lerp(kSubGlassIdle.R, DiscPressed.R, SubA),
			FMath::Lerp(kSubGlassIdle.G, DiscPressed.G, SubA),
			FMath::Lerp(kSubGlassIdle.B, DiscPressed.B, SubA),
			1.0f));
		Panel->SetRenderOpacity(SubAlpha);

		if (SubItemSlots.IsValidIndex(j) && SubItemSlots[j])
		{
			const FVector2D BasePos = SubItemCenterCanvas(j);
			SubItemSlots[j]->SetPosition(FVector2D(BasePos.X + SlideX, BasePos.Y));
		}

		const FVector2D BadgePos(
			(SubItemOffsetX - SubItemWidth * 0.5f) + SubBadgeOffsetFromLeft + SlideX,
			SubItemCenterCanvas(j).Y);
		if (SubBadgeDiscs.IsValidIndex(j) && SubBadgeDiscs[j])
		{
			SubBadgeDiscs[j]->SetColorAndOpacity(FMath::Lerp(kSubBadgeIdleDisc, kSubBadgeSelectedDisc, SubA));
			SubBadgeDiscs[j]->SetRenderOpacity(SubAlpha);
			if (SubBadgeDiscSlots.IsValidIndex(j) && SubBadgeDiscSlots[j])
			{
				SubBadgeDiscSlots[j]->SetPosition(BadgePos);
			}
		}
		if (SubBadgeIcons.IsValidIndex(j) && SubBadgeIcons[j])
		{
			const FLinearColor SubIconSelected = SrgbToWidgetTint(175.0f / 255.0f, 65.0f / 255.0f, 0.0f);
			SubBadgeIcons[j]->SetColorAndOpacity(FMath::Lerp(FLinearColor::White, SubIconSelected, SubA));
			SubBadgeIcons[j]->SetRenderOpacity(SubAlpha);
			if (SubBadgeIconSlots.IsValidIndex(j) && SubBadgeIconSlots[j])
			{
				SubBadgeIconSlots[j]->SetPosition(BadgePos);
			}
		}
		if (SubItemLabels.IsValidIndex(j) && SubItemLabels[j])
		{
			SubItemLabels[j]->SetColorAndOpacity(FSlateColor(FMath::Lerp(kSubBadgeIdleDisc, FLinearColor::White, SubA)));
			SubItemLabels[j]->SetRenderOpacity(SubAlpha);
			if (SubItemLabelSlots.IsValidIndex(j) && SubItemLabelSlots[j])
			{
				const FVector2D LabelPos(
					(SubItemOffsetX - SubItemWidth * 0.5f) + SubBadgeOffsetFromLeft + SubBadgeDiameter * 0.5f + 16.0f + SlideX,
					SubItemCenterCanvas(j).Y);
				SubItemLabelSlots[j]->SetPosition(LabelPos);
			}
		}
	}

	float CardAlpha = 0.0f;
	float CardSlideX = 0.0f;
	if (HighlightIndex != INDEX_NONE)
	{
		const float K = FMath::Clamp(SubMenuTime / kSubSlideTime, 0.0f, 1.0f);
		const float Eased = 1.0f - FMath::Pow(1.0f - K, 3.0f);
		CardAlpha = GroupAlpha * Eased;
		CardSlideX = (1.0f - Eased) * kSubSlideOffsetX;
		if (bClosing)
		{
			const float CloseK = FMath::Clamp(CloseTime / kSlideTime, 0.0f, 1.0f);
			CardAlpha *= (1.0f - CloseK);
		}
	}
	CardAlpha *= MenuAlpha;
	if (SubCardFrameImage)
	{
		SubCardFrameImage->SetRenderOpacity(CardAlpha);
		if (SubCardFrameSlot)
		{
			SubCardFrameSlot->SetPosition(FVector2D(SubItemOffsetX + CardSlideX, SubItemTopY + SubItemPitch));
		}
	}
	if (SubPointerImage)
	{
		SubPointerImage->SetRenderOpacity(CardAlpha);
		if (SubPointerSlot)
		{
			SubPointerSlot->SetPosition(FVector2D(
				(SubItemOffsetX - SubItemWidth * 0.5f) - SubPointerWidth * 0.5f + 1.0f + CardSlideX,
				SubItemTopY + SubItemPitch));
		}
	}

	// --- Янтарный хвостик активной строки уровня 2 + курсор-указатель справа ---
	const int32 ActiveSub2Row = (SubHoverIndex != INDEX_NONE) ? SubHoverIndex : SubHighlightIndex;
	const bool bShowTail = (HighlightIndex != INDEX_NONE) && (ActiveSub2Row >= 0 && ActiveSub2Row < SubItemCount) && (CardAlpha > 0.05f);
	if (SubTailImage)
	{
		SubTailImage->SetVisibility(bShowTail ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		SubTailImage->SetColorAndOpacity(DiscPressed);
		SubTailImage->SetRenderOpacity(bShowTail ? CardAlpha : 0.0f);
		if (bShowTail && SubTailSlot)
		{
			const FVector2D RowPos = SubItemCenterCanvas(ActiveSub2Row);
			SubTailSlot->SetPosition(FVector2D((SubItemOffsetX - SubItemWidth * 0.5f) - 8.0f + CardSlideX, RowPos.Y));
		}
	}

	// Выбираем, на какую строку наведён белый курсор-стрелка (уровень 4 -> уровень 3 -> уровень 2).
	FVector2D CursorPos(0.0f, 0.0f);
	bool bShowCursor = false;
	if (HighlightIndex != INDEX_NONE && !bClosing && MenuAlpha > 0.25f)
	{
		const int32 ActiveSub4Row = (Sub4HoverIndex != INDEX_NONE) ? Sub4HoverIndex : Sub4HighlightIndex;
		const int32 ActiveSub3Row = (Sub3HoverIndex != INDEX_NONE) ? Sub3HoverIndex : Sub3HighlightIndex;
		if (Sub4Count > 0 && ActiveSub4Row >= 0 && ActiveSub4Row < Sub4Count)
		{
			const FVector2D P = Sub4CenterCanvas(ActiveSub4Row);
			CursorPos = FVector2D(P.X + Sub4Width * 0.5f + 2.0f, P.Y);
			bShowCursor = true;
		}
		else if (Sub3Count > 0 && ActiveSub3Row >= 0 && ActiveSub3Row < Sub3Count)
		{
			const FVector2D P = Sub3CenterCanvas(ActiveSub3Row);
			CursorPos = FVector2D(P.X + Sub3Width * 0.5f + 2.0f, P.Y);
			bShowCursor = true;
		}
		else if (ActiveSub2Row >= 0 && ActiveSub2Row < SubItemCount)
		{
			const FVector2D P = SubItemCenterCanvas(ActiveSub2Row);
			CursorPos = FVector2D(P.X + SubItemWidth * 0.5f + 2.0f + CardSlideX, P.Y);
			bShowCursor = true;
		}
	}
	if (SubCursorImage)
	{
		SubCursorImage->SetVisibility(bShowCursor ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		SubCursorImage->SetRenderOpacity(bShowCursor ? (GroupAlpha * MenuAlpha) : 0.0f);
		if (bShowCursor && SubCursorSlot)
		{
			SubCursorSlot->SetPosition(CursorPos);
		}
	}

	// --- Каскадные подменю Уровень 3 и Уровень 4 ------------------------------
	auto TickCascadeLayer = [this, &InDeltaTime, &GroupAlpha, &DiscPressed](
		int32 RowCount,
		int32 MaxRows,
		float Width,
		float OffsetX,
		float LayerTime,
		int32 HoverRow,
		int32 ParentRow,
		bool bHasChildOpen,
		int32 ChildParentRow,
		const bool* bPressedArr,
		float* PressAlphaArr,
		const TArray<TObjectPtr<UImage>>& Panels,
		const TArray<TObjectPtr<UCanvasPanelSlot>>& Slots,
		const TArray<TObjectPtr<UImage>>& Discs,
		const TArray<TObjectPtr<UCanvasPanelSlot>>& DiscSlots,
		const TArray<TObjectPtr<UImage>>& Icons,
		const TArray<TObjectPtr<UCanvasPanelSlot>>& IconSlots,
		const TArray<TObjectPtr<UTextBlock>>& Labels,
		const TArray<TObjectPtr<UCanvasPanelSlot>>& LabelSlots,
		UImage* FrameImg,
		UCanvasPanelSlot* FrameSlot,
		UImage* PtrImg,
		UCanvasPanelSlot* PtrSlot,
		bool bIsLevel3)
	{
		const bool bActive = (HighlightIndex != INDEX_NONE && RowCount > 0 && !bConfirmDialogOpen && !bProgressionOpen && !bClosing);
		float LayerAlpha = 0.0f;
		float SlideX = 0.0f;
		if (bActive)
		{
			const float K = FMath::Clamp(LayerTime / kSubSlideTime, 0.0f, 1.0f);
			const float Eased = 1.0f - FMath::Pow(1.0f - K, 3.0f);
			LayerAlpha = GroupAlpha * MenuAlpha * Eased;
			SlideX = (1.0f - Eased) * kSubSlideOffsetX;
		}
		const bool bVisible = LayerAlpha > 0.002f && RowCount > 0;
		const ESlateVisibility Vis = bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;

		for (int32 j = 0; j < MaxRows; ++j)
		{
			const bool bRowVis = bVisible && (j < RowCount);
			const ESlateVisibility RowVis = bRowVis ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;

			const float Target = (bPressedArr[j] || j == HoverRow) ? 1.0f : 0.0f;
			float& RowA = PressAlphaArr[j];
			const float Step = InDeltaTime / kPressFade;
			RowA = (RowA < Target) ? FMath::Min(RowA + Step, Target) : FMath::Max(RowA - Step, Target);

			const float RowDim = (bHasChildOpen && j != ChildParentRow && j != HoverRow) ? 0.86f : 1.0f;
			const float RowAlpha = bRowVis ? (LayerAlpha * RowDim) : 0.0f;

			const FVector2D BasePos = bIsLevel3 ? Sub3CenterCanvas(j) : Sub4CenterCanvas(j);
			const FVector2D RowCenter(BasePos.X + SlideX, BasePos.Y);
			const FVector2D BadgePos((OffsetX - Width * 0.5f) + SubBadgeOffsetFromLeft + SlideX, BasePos.Y);
			const FVector2D LabelPos((OffsetX - Width * 0.5f) + SubBadgeOffsetFromLeft + SubBadgeDiameter * 0.5f + 14.0f + SlideX, BasePos.Y);

			const bool bIsActionRow = bIsLevel3 && (j == Sub3ActionRow);
			const FLinearColor ActionRowPeach = SrgbToWidgetTint(0.95f, 0.67f, 0.50f);

			if (Panels[j])
			{
				Panels[j]->SetVisibility(RowVis);
				if (bIsActionRow)
				{
					Panels[j]->SetColorAndOpacity(ActionRowPeach);
				}
				else
				{
					Panels[j]->SetColorAndOpacity(FLinearColor(
						FMath::Lerp(kSubGlassIdle.R, DiscPressed.R, RowA),
						FMath::Lerp(kSubGlassIdle.G, DiscPressed.G, RowA),
						FMath::Lerp(kSubGlassIdle.B, DiscPressed.B, RowA),
						1.0f));
				}
				Panels[j]->SetRenderOpacity(RowAlpha);
				if (Slots[j]) { Slots[j]->SetPosition(RowCenter); }
			}
			if (Discs[j])
			{
				Discs[j]->SetVisibility(RowVis);
				Discs[j]->SetColorAndOpacity(bIsActionRow ? FLinearColor::White : FMath::Lerp(kSubBadgeIdleDisc, kSubBadgeSelectedDisc, RowA));
				Discs[j]->SetRenderOpacity(RowAlpha);
				if (DiscSlots[j]) { DiscSlots[j]->SetPosition(BadgePos); }
			}
			if (Icons[j])
			{
				const FLinearColor SubIconSelected = SrgbToWidgetTint(175.0f / 255.0f, 65.0f / 255.0f, 0.0f);
				Icons[j]->SetVisibility(RowVis);
				Icons[j]->SetColorAndOpacity(bIsActionRow ? SubIconSelected : FMath::Lerp(FLinearColor::White, SubIconSelected, RowA));
				Icons[j]->SetRenderOpacity(RowAlpha);
				if (IconSlots[j]) { IconSlots[j]->SetPosition(BadgePos); }
			}
			if (Labels[j])
			{
				Labels[j]->SetVisibility((bRowVis && !bIsActionRow) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
				Labels[j]->SetColorAndOpacity(FSlateColor(FMath::Lerp(kSubBadgeIdleDisc, FLinearColor::White, RowA)));
				Labels[j]->SetRenderOpacity(bIsActionRow ? 0.0f : RowAlpha);
				if (LabelSlots[j]) { LabelSlots[j]->SetPosition(LabelPos); }
			}
		}

		if (FrameImg)
		{
			FrameImg->SetVisibility(Vis);
			FrameImg->SetRenderOpacity(LayerAlpha);
			if (FrameSlot && bVisible)
			{
				const FVector2D TopC = bIsLevel3 ? Sub3CenterCanvas(0) : Sub4CenterCanvas(0);
				const FVector2D BotC = bIsLevel3 ? Sub3CenterCanvas(RowCount - 1) : Sub4CenterCanvas(RowCount - 1);
				FrameSlot->SetSize(FVector2D(Width, RowCount * SubItemHeight));
				FrameSlot->SetPosition(FVector2D(OffsetX + SlideX, (TopC.Y + BotC.Y) * 0.5f));
			}
		}
		if (PtrImg)
		{
			PtrImg->SetVisibility(Vis);
			PtrImg->SetRenderOpacity(LayerAlpha);
			if (PtrSlot && bVisible)
			{
				const float TargetY = bIsLevel3
					? SubItemCenterCanvas(FMath::Clamp(ParentRow, 0, SubItemCount - 1)).Y
					: Sub3CenterCanvas(FMath::Clamp(ParentRow, 0, FMath::Max(Sub3Count - 1, 0))).Y;
				PtrSlot->SetPosition(FVector2D((OffsetX - Width * 0.5f) - SubPointerWidth * 0.5f + 1.0f + SlideX, TargetY));
			}
		}
	};

	TickCascadeLayer(Sub3Count, Sub3MaxCount, Sub3Width, Sub3OffsetX, Sub3Time,
		Sub3HoverIndex, Sub3ParentSub2, (Sub4Count > 0), Sub4ParentSub3,
		bSub3Pressed, Sub3PressAlpha, Sub3Panels, Sub3Slots, Sub3BadgeDiscs, Sub3BadgeDiscSlots,
		Sub3BadgeIcons, Sub3BadgeIconSlots, Sub3Labels, Sub3LabelSlots,
		Sub3FrameImage, Sub3FrameSlot, Sub3PointerImage, Sub3PointerSlot, true);

	// 3 кнопки действия (Play ▶ / Preview 🔍 / Delete ✖) на развёрнутой строке Sub3.
	const bool bShowActionBar = (HighlightIndex != INDEX_NONE && Sub3Count > 0 && Sub3ActionRow >= 0 && Sub3ActionRow < Sub3Count && !bConfirmDialogOpen && !bProgressionOpen && !bClosing);
	float Sub3LayerAlpha = 0.0f;
	float Sub3Slide = 0.0f;
	if (bShowActionBar)
	{
		const float K = FMath::Clamp(Sub3Time / kSubSlideTime, 0.0f, 1.0f);
		const float Eased = 1.0f - FMath::Pow(1.0f - K, 3.0f);
		Sub3LayerAlpha = GroupAlpha * MenuAlpha * Eased;
		Sub3Slide = (1.0f - Eased) * kSubSlideOffsetX;
	}
	const ESlateVisibility ActionVis = (bShowActionBar && Sub3LayerAlpha > 0.002f) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	const FLinearColor ActionCharcoal = SrgbToWidgetTint(0.18f, 0.19f, 0.22f);
	for (int32 a = 0; a < Sub3ActionCount; ++a)
	{
		const float ATarget = (bShowActionBar && Sub3ActionHoverIndex == a) ? 1.0f : 0.0f;
		Sub3ActionHoverAlpha[a] = FMath::FInterpTo(Sub3ActionHoverAlpha[a], ATarget, InDeltaTime, 18.0f);
		const FVector2D BasePos = bShowActionBar ? Sub3ActionCenterCanvas(a) : FVector2D::ZeroVector;
		const FVector2D BtnPos(BasePos.X + Sub3Slide, BasePos.Y);

		if (Sub3ActionBgs.IsValidIndex(a) && Sub3ActionBgs[a])
		{
			Sub3ActionBgs[a]->SetVisibility(ActionVis);
			Sub3ActionBgs[a]->SetColorAndOpacity(FMath::Lerp(ActionCharcoal, DiscPressed, Sub3ActionHoverAlpha[a]));
			Sub3ActionBgs[a]->SetRenderOpacity(Sub3LayerAlpha);
			if (Sub3ActionBgSlots.IsValidIndex(a) && Sub3ActionBgSlots[a])
			{
				Sub3ActionBgSlots[a]->SetPosition(BtnPos);
			}
		}
		if (Sub3ActionIcons.IsValidIndex(a) && Sub3ActionIcons[a])
		{
			Sub3ActionIcons[a]->SetVisibility(ActionVis);
			Sub3ActionIcons[a]->SetColorAndOpacity(FLinearColor::White);
			Sub3ActionIcons[a]->SetRenderOpacity(Sub3LayerAlpha);
			if (Sub3ActionIconSlots.IsValidIndex(a) && Sub3ActionIconSlots[a])
			{
				Sub3ActionIconSlots[a]->SetPosition(BtnPos);
			}
		}
	}

	TickCascadeLayer(Sub4Count, Sub4MaxCount, Sub4Width, Sub4OffsetX, Sub4Time,
		Sub4HoverIndex, Sub4ParentSub3, false, INDEX_NONE,
		bSub4Pressed, Sub4PressAlpha, Sub4Panels, Sub4Slots, Sub4BadgeDiscs, Sub4BadgeDiscSlots,
		Sub4BadgeIcons, Sub4BadgeIconSlots, Sub4Labels, Sub4LabelSlots,
		Sub4FrameImage, Sub4FrameSlot, Sub4PointerImage, Sub4PointerSlot, false);

	// --- Диалог подтверждения выхода (Logout) -------------------------------
	float DialogAlpha = 0.0f;
	float DialogSlideX = 0.0f;
	if (HighlightIndex != INDEX_NONE && bConfirmDialogOpen)
	{
		const float K = FMath::Clamp(DialogTime / kSubSlideTime, 0.0f, 1.0f);
		const float Eased = 1.0f - FMath::Pow(1.0f - K, 3.0f);
		DialogAlpha = GroupAlpha * Eased;
		DialogSlideX = (1.0f - Eased) * kSubSlideOffsetX;
		if (bClosing)
		{
			const float CloseK = FMath::Clamp(CloseTime / kSlideTime, 0.0f, 1.0f);
			DialogAlpha *= (1.0f - CloseK);
		}
	}
	if (ConfirmDialogBgImage)
	{
		ConfirmDialogBgImage->SetRenderOpacity(DialogAlpha);
		if (ConfirmDialogBgSlot)
		{
			ConfirmDialogBgSlot->SetPosition(FVector2D(DialogOffsetX + DialogSlideX, DialogOffsetY));
		}
	}
	if (ConfirmTitleText)
	{
		ConfirmTitleText->SetRenderOpacity(DialogAlpha);
		if (ConfirmTitleSlot)
		{
			ConfirmTitleSlot->SetPosition(FVector2D(DialogOffsetX + DialogSlideX, DialogOffsetY - DialogHeight * 0.37f));
		}
	}
	if (ConfirmBodyText)
	{
		ConfirmBodyText->SetRenderOpacity(DialogAlpha);
		if (ConfirmBodySlot)
		{
			ConfirmBodySlot->SetPosition(FVector2D(DialogOffsetX + DialogSlideX, DialogOffsetY - DialogHeight * 0.055f));
		}
	}
	const FLinearColor BlueConfirmTint = SrgbToWidgetTint(59.0f / 255.0f, 130.0f / 255.0f, 196.0f / 255.0f);
	const FLinearColor BlueConfirmHover = SrgbToWidgetTint(230.0f / 255.0f, 132.0f / 255.0f, 0.0f);
	const FLinearColor RedCancelTint = SrgbToWidgetTint(224.0f / 255.0f, 74.0f / 255.0f, 101.0f / 255.0f);
	const bool bSingleAcceptDialog = (DialogMode == ESaoMenuDialogMode::PartyCreatedInfo || DialogMode == ESaoMenuDialogMode::PartyDetails);

	if (ConfirmAcceptImage)
	{
		ConfirmAcceptImage->SetVisibility((DialogAlpha > 0.002f) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		ConfirmAcceptImage->SetColorAndOpacity((DialogHoverIndex == 0) ? BlueConfirmHover : BlueConfirmTint);
		ConfirmAcceptImage->SetRenderOpacity(DialogAlpha);
		if (ConfirmAcceptSlot)
		{
			const FVector2D Pos = bSingleAcceptDialog ? FVector2D(DialogOffsetX, DialogOffsetY + DialogButtonOffsetY) : ConfirmButtonCenterCanvas(0);
			ConfirmAcceptSlot->SetPosition(FVector2D(Pos.X + DialogSlideX, Pos.Y));
		}
	}
	if (ConfirmCancelImage)
	{
		const bool bShowCancel = !bSingleAcceptDialog && (DialogAlpha > 0.002f);
		ConfirmCancelImage->SetVisibility(bShowCancel ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		ConfirmCancelImage->SetColorAndOpacity((DialogHoverIndex == 1) ? BlueConfirmHover : RedCancelTint);
		ConfirmCancelImage->SetRenderOpacity(bShowCancel ? DialogAlpha : 0.0f);
		if (ConfirmCancelSlot)
		{
			const FVector2D Pos = ConfirmButtonCenterCanvas(1);
			ConfirmCancelSlot->SetPosition(FVector2D(Pos.X + DialogSlideX, Pos.Y));
		}
	}
	const bool bShowInputBox = (DialogMode == ESaoMenuDialogMode::CreateParty) && (DialogAlpha > 0.002f);
	const ESlateVisibility InputVis = bShowInputBox ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (DialogInputBoxImage)
	{
		DialogInputBoxImage->SetVisibility(InputVis);
		DialogInputBoxImage->SetRenderOpacity(DialogAlpha);
		if (DialogInputBoxSlot)
		{
			DialogInputBoxSlot->SetPosition(FVector2D(DialogOffsetX + DialogSlideX, DialogOffsetY + 34.0f));
		}
	}
	if (DialogInputText)
	{
		DialogInputText->SetVisibility(InputVis);
		DialogInputText->SetRenderOpacity(DialogAlpha);
		if (DialogInputSlot)
		{
			DialogInputSlot->SetPosition(FVector2D(DialogOffsetX + DialogSlideX, DialogOffsetY + 34.0f));
		}
	}
	if (ConfirmBodySlot && ConfirmBodyText)
	{
		const float BodyY = (DialogMode == ESaoMenuDialogMode::CreateParty) ? (DialogOffsetY - DialogHeight * 0.14f) : (DialogOffsetY - DialogHeight * 0.055f);
		ConfirmBodySlot->SetPosition(FVector2D(DialogOffsetX + DialogSlideX, BodyY));
	}

	// --- Окно аватара (слева от рельса) + Party + Map/Quests ----------------
	const float CardTarget = (HighlightIndex == 0 && !bProgressionOpen && !bConfirmDialogOpen && !bClosing) ? 1.0f : 0.0f;
	AvatarCardAlpha = FMath::FInterpTo(AvatarCardAlpha, CardTarget, InDeltaTime, 10.0f);
	const float AvatarCardVis = AvatarCardAlpha * MenuAlpha;
	const bool bCardVisible = AvatarCardVis > 0.002f;
	const ESlateVisibility CardVis = bCardVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;

	auto ApplyCardAlpha = [AvatarCardVis](UWidget* Widget, float Scale = 1.0f)
	{
		if (Widget)
		{
			Widget->SetRenderOpacity(AvatarCardVis * Scale);
		}
	};

	if (AvatarCardImage)
	{
		AvatarCardImage->SetVisibility(CardVis);
		ApplyCardAlpha(AvatarCardImage);
	}
	if (AvatarPointerImage)
	{
		AvatarPointerImage->SetVisibility(CardVis);
		ApplyCardAlpha(AvatarPointerImage);
	}
	if (AvatarNameText)
	{
		AvatarNameText->SetVisibility(CardVis);
		ApplyCardAlpha(AvatarNameText);
	}
	for (int32 r = 0; r < AvatarStatRowCount; ++r)
	{
		if (AvatarStatLabels.IsValidIndex(r) && AvatarStatLabels[r])
		{
			AvatarStatLabels[r]->SetVisibility(CardVis);
			ApplyCardAlpha(AvatarStatLabels[r]);
		}
		if (AvatarStatValues.IsValidIndex(r) && AvatarStatValues[r])
		{
			AvatarStatValues[r]->SetVisibility(CardVis);
			ApplyCardAlpha(AvatarStatValues[r]);
		}
	}
	if (AvatarConfirmBarImage)
	{
		AvatarConfirmBarImage->SetVisibility(CardVis);
		AvatarConfirmBarImage->SetColorAndOpacity(bAvatarConfirmHovered
			? DiscPressed
			: SrgbToWidgetTint(0.84f, 0.85f, 0.88f));
		ApplyCardAlpha(AvatarConfirmBarImage);
	}
	if (AvatarConfirmDisc)
	{
		AvatarConfirmDisc->SetVisibility(CardVis);
		AvatarConfirmDisc->SetColorAndOpacity(bAvatarConfirmHovered
			? SrgbToWidgetTint(0.96f, 0.62f, 0.14f)
			: SrgbToWidgetTint(0.62f, 0.64f, 0.68f));
		ApplyCardAlpha(AvatarConfirmDisc);
	}
	if (AvatarConfirmIcon)
	{
		AvatarConfirmIcon->SetVisibility(CardVis);
		AvatarConfirmIcon->SetColorAndOpacity(bAvatarConfirmHovered
			? SrgbToWidgetTint(175.0f / 255.0f, 65.0f / 255.0f, 0.0f)
			: FLinearColor::White);
		ApplyCardAlpha(AvatarConfirmIcon);
	}
	if (AvatarConfirmLabel)
	{
		AvatarConfirmLabel->SetVisibility(CardVis);
		AvatarConfirmLabel->SetColorAndOpacity(FSlateColor(bAvatarConfirmHovered
			? FLinearColor::White
			: SrgbToWidgetTint(0.20f, 0.21f, 0.24f)));
		ApplyCardAlpha(AvatarConfirmLabel);
	}

	// Левые карточки Party (1) и Map/Quests (3)
	const float LeftTarget = ((HighlightIndex == 1 || HighlightIndex == 3) && !bProgressionOpen && !bConfirmDialogOpen && !bClosing) ? 1.0f : 0.0f;
	LeftCardAlpha = FMath::FInterpTo(LeftCardAlpha, LeftTarget, InDeltaTime, 10.0f);
	const float LeftVisAlpha = LeftCardAlpha * MenuAlpha;
	const ESlateVisibility PartyVis = (HighlightIndex == 1 && LeftVisAlpha > 0.002f) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	const ESlateVisibility MapVis = (HighlightIndex == 3 && LeftVisAlpha > 0.002f) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	const ESlateVisibility MapRadarVis = (HighlightIndex == 3 && !bMapShowQuests && LeftVisAlpha > 0.002f) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	const ESlateVisibility QuestVis = (HighlightIndex == 3 && bMapShowQuests && LeftVisAlpha > 0.002f) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;

	UWidget* PartyWidgets[] = { PartyCardImage.Get(), PartyPointerImage.Get(), PartyTitleText.Get(), PartyBodyText.Get() };
	for (UWidget* W : PartyWidgets)
	{
		if (W) { W->SetVisibility(PartyVis); W->SetRenderOpacity(LeftVisAlpha); }
	}
	UWidget* MapWidgets[] = { MapCardImage.Get(), MapPointerImage.Get(), MapTitleText.Get() };
	for (UWidget* W : MapWidgets)
	{
		if (W) { W->SetVisibility(MapVis); W->SetRenderOpacity(LeftVisAlpha); }
	}
	if (MapClipCanvas) { MapClipCanvas->SetVisibility(MapRadarVis); MapClipCanvas->SetRenderOpacity(LeftVisAlpha); }
	if (QuestHeadersText) { QuestHeadersText->SetVisibility(QuestVis); QuestHeadersText->SetRenderOpacity(LeftVisAlpha); }
	if (QuestEmptyText) { QuestEmptyText->SetVisibility(QuestVis); QuestEmptyText->SetRenderOpacity(LeftVisAlpha); }
	for (int32 b = 0; b < MapButtonCount; ++b)
	{
		const float BTarget = (bMapBtnPressed[b] || b == MapBtnHoverIndex) ? 1.0f : 0.0f;
		MapBtnAlpha[b] = FMath::FInterpTo(MapBtnAlpha[b], BTarget, InDeltaTime, 18.0f);
		const float BA = MapBtnAlpha[b];
		if (MapBtnBgImages[b])
		{
			MapBtnBgImages[b]->SetVisibility(MapRadarVis);
			MapBtnBgImages[b]->SetColorAndOpacity(FLinearColor(
				FMath::Lerp(kDiscIdle.R, DiscPressed.R, BA),
				FMath::Lerp(kDiscIdle.G, DiscPressed.G, BA),
				FMath::Lerp(kDiscIdle.B, DiscPressed.B, BA),
				1.0f));
			MapBtnBgImages[b]->SetRenderOpacity(LeftVisAlpha);
		}
		if (MapBtnIcons[b])
		{
			MapBtnIcons[b]->SetVisibility(MapRadarVis);
			MapBtnIcons[b]->SetColorAndOpacity(FMath::Lerp(kSubBadgeIdleDisc, FLinearColor::White, BA));
			MapBtnIcons[b]->SetRenderOpacity(LeftVisAlpha);
		}
		if (MapBtnLabels[b])
		{
			MapBtnLabels[b]->SetVisibility(MapRadarVis);
			MapBtnLabels[b]->SetColorAndOpacity(FSlateColor(FMath::Lerp(kSubBadgeIdleDisc, FLinearColor::White, BA)));
			MapBtnLabels[b]->SetRenderOpacity(LeftVisAlpha);
		}
	}

	// Меню прокачки Player Growth: своя альфа, главное меню погашено через MenuAlpha.
	const float ProgTarget = bProgressionOpen ? 1.0f : 0.0f;
	ProgAlpha = FMath::FInterpTo(ProgAlpha, ProgTarget, InDeltaTime, 9.0f);
	if (bProgressionOpen)
	{
		ProgTime += InDeltaTime;
		ProgUpgradeFlash = FMath::Max(0.0f, ProgUpgradeFlash - InDeltaTime * 1.4f);
	}
	const float ProgressionAlpha = ProgAlpha * FMath::Clamp(MenuTime / kGroupFade, 0.0f, 1.0f);
	const bool bProgVisible = ProgressionAlpha > 0.002f;
	const ESlateVisibility ProgVis = bProgVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;

	UWidget* ProgWidgets[] = {
		ProgPanelImage, ProgCloseImage, ProgTitleText, ProgStrengthText, ProgMatrixText, ProgAgilityText,
		ProgUpgradeImage, ProgUpgradeLabel, ProgUpgradeAgiImage, ProgUpgradeAgiLabel,
		ProgSpBadgeImage, ProgSpText, ProgCardImage, ProgCardNameText,
		ProgReturnImage, ProgReturnLabel, ProgNoPointImage, ProgNoPointMark,
		ProgHintTitleText, ProgHintBodyText
	};
	for (UWidget* W : ProgWidgets)
	{
		if (W)
		{
			W->SetVisibility(ProgVis);
			W->SetRenderOpacity(ProgressionAlpha);
		}
	}
	for (int32 Row = 0; Row < ProgStatLabels.Num(); ++Row)
	{
		if (ProgStatLabels[Row]) { ProgStatLabels[Row]->SetVisibility(ProgVis); ProgStatLabels[Row]->SetRenderOpacity(ProgressionAlpha); }
		if (ProgStatValues.IsValidIndex(Row) && ProgStatValues[Row]) { ProgStatValues[Row]->SetVisibility(ProgVis); ProgStatValues[Row]->SetRenderOpacity(ProgressionAlpha); }
	}
	for (int32 Id = 0; Id < ProgNodeIcons.Num(); ++Id)
	{
		if (ProgNodeIcons[Id])
		{
			ProgNodeIcons[Id]->SetVisibility(ProgVis);
			ProgNodeIcons[Id]->SetRenderOpacity(ProgressionAlpha);
		}
	}

	if (ProgGraphLayer)
	{
		ProgGraphLayer->SetVisibility(ProgVis);
		ProgGraphLayer->SetRenderOpacity(ProgressionAlpha);
		const bool bCanUpgrade = ProgSelectedNode != INDEX_NONE;
		const int32 EffPressedNode = (ProgPressedNode != INDEX_NONE) ? ProgPressedNode : ProgHoverNodeId;
		if (bProgVisible || ProgAlpha > 0.001f)
		{
			ProgGraphLayer->SetViewState(ProgModel, ProgSelectedNode, EffPressedNode, ProgressionAlpha,
				ProgTime, ProgUpgradeFlash, bCanUpgrade);
		}
	}
	if (ProgUpgradeImage)
	{
		ProgUpgradeImage->SetColorAndOpacity(bProgHoverUpgrade
			? SrgbToWidgetTint(0.98f, 0.80f, 0.45f)
			: SrgbToWidgetTint(0.78f, 0.80f, 0.83f));
	}
	if (ProgUpgradeAgiImage)
	{
		ProgUpgradeAgiImage->SetColorAndOpacity(bProgHoverUpgradeAgi
			? SrgbToWidgetTint(0.98f, 0.80f, 0.45f)
			: SrgbToWidgetTint(0.78f, 0.80f, 0.83f));
	}
	if (ProgCloseImage)
	{
		ProgCloseImage->SetColorAndOpacity(bProgHoverClose
			? SrgbToWidgetTint(1.0f, 0.52f, 0.20f)
			: SrgbToWidgetTint(224.0f / 255.0f, 74.0f / 255.0f, 101.0f / 255.0f));
	}

	// --- окно Appraisal ------------------------------------------------------
	const float AppraisalTarget = bAppraisalOpen ? 1.0f : 0.0f;
	AppraisalAlpha = FMath::FInterpTo(AppraisalAlpha, AppraisalTarget, InDeltaTime, 10.0f);
	const float AppraisalVisAlpha = AppraisalAlpha * FMath::Clamp(MenuTime / kGroupFade, 0.0f, 1.0f);
	const bool bAppraisalVisible = AppraisalVisAlpha > 0.002f;
	const ESlateVisibility ApprVis = bAppraisalVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	UWidget* AppraisalWidgets[] = {
		AppraisalPanelImage, AppraisalTitleText, AppraisalIconDisc, AppraisalIconImage,
		AppraisalNameText, AppraisalSubtitleText, AppraisalDescText, AppraisalSellText, AppraisalSkinText,
		AppraisalModelImage, AppraisalConfirmImage, AppraisalHeaderDivider, AppraisalNameDivider
	};
	for (UWidget* W : AppraisalWidgets)
	{
		if (W)
		{
			W->SetVisibility(ApprVis);
			W->SetRenderOpacity(AppraisalVisAlpha);
		}
	}
	for (int32 Row = 0; Row < AppraisalCol1Texts.Num(); ++Row)
	{
		if (AppraisalCol1Texts[Row]) { AppraisalCol1Texts[Row]->SetVisibility(ApprVis); AppraisalCol1Texts[Row]->SetRenderOpacity(AppraisalVisAlpha); }
		if (AppraisalCol2Texts.IsValidIndex(Row) && AppraisalCol2Texts[Row]) { AppraisalCol2Texts[Row]->SetVisibility(ApprVis); AppraisalCol2Texts[Row]->SetRenderOpacity(AppraisalVisAlpha); }
	}
	if (AppraisalConfirmImage && bAppraisalVisible)
	{
		AppraisalConfirmImage->SetColorAndOpacity(SrgbToWidgetTint(0.23f, 0.51f, 0.77f));
	}

	// --- Красная гексагональная плашка «Not implemented» ---------------------
	const bool bAlertShow = AlertAlpha > 0.005f;
	const ESlateVisibility AlertVis = bAlertShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (AlertBannerImage)
	{
		AlertBannerImage->SetVisibility(AlertVis);
		AlertBannerImage->SetRenderOpacity(AlertAlpha);
	}
	if (AlertBannerText)
	{
		AlertBannerText->SetVisibility(AlertVis);
		AlertBannerText->SetRenderOpacity(AlertAlpha);
	}
}
