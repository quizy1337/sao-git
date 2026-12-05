// Copyright Epic Games, Inc. All Rights Reserved.

#include "Mirror/SaoMirrorMenuWidget.h"

#include "Engine/Texture2D.h"
#include "Layout/Geometry.h"
#include "Menu/SaoMenuArt.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace
{
	// Палитра в духе SAO: тёплые кожи, естественные и «аниме» цвета волос,
	// насыщенные радужки. Индексы совпадают с тем, что применяет ASaoMirrorActor.
	const TArray<FLinearColor>& SkinPalette()
	{
		static const TArray<FLinearColor> Palette = {
			FLinearColor(0.98f, 0.87f, 0.79f),
			FLinearColor(0.94f, 0.79f, 0.68f),
			FLinearColor(0.88f, 0.70f, 0.57f),
			FLinearColor(0.80f, 0.61f, 0.47f),
			FLinearColor(0.70f, 0.50f, 0.37f),
			FLinearColor(0.56f, 0.38f, 0.27f),
			FLinearColor(0.42f, 0.27f, 0.19f),
			FLinearColor(0.29f, 0.18f, 0.12f)
		};
		return Palette;
	}

	const TArray<FLinearColor>& HairPalette()
	{
		static const TArray<FLinearColor> Palette = {
			FLinearColor(0.06f, 0.05f, 0.05f),   // чёрный
			FLinearColor(0.17f, 0.11f, 0.07f),   // тёмно-каштановый
			FLinearColor(0.35f, 0.21f, 0.11f),   // каштановый
			FLinearColor(0.72f, 0.55f, 0.25f),   // блонд
			FLinearColor(0.88f, 0.86f, 0.82f),   // белый
			FLinearColor(0.55f, 0.12f, 0.08f),   // рыжий
			FLinearColor(0.16f, 0.24f, 0.45f),   // синий
			FLinearColor(0.72f, 0.36f, 0.48f)    // розовый
		};
		return Palette;
	}

	const TArray<FLinearColor>& EyePalette()
	{
		static const TArray<FLinearColor> Palette = {
			FLinearColor(0.28f, 0.17f, 0.09f),   // карий
			FLinearColor(0.20f, 0.45f, 0.62f),   // голубой
			FLinearColor(0.16f, 0.42f, 0.24f),   // зелёный
			FLinearColor(0.45f, 0.47f, 0.50f),   // серый
			FLinearColor(0.42f, 0.24f, 0.58f),   // фиолетовый
			FLinearColor(0.72f, 0.44f, 0.10f),   // янтарный
			FLinearColor(0.58f, 0.09f, 0.09f),   // красный
			FLinearColor(0.06f, 0.42f, 0.40f)    // бирюзовый
		};
		return Palette;
	}

	const FLinearColor kDiscIdle(0.92f, 0.92f, 0.94f, 1.0f);
	const FLinearColor kRingColour(0.42f, 0.44f, 0.48f, 1.0f);
	const FLinearColor kAmber(0.96f, 0.44f, 0.02f, 1.0f);
	const FLinearColor kPanelColour(0.015f, 0.020f, 0.028f, 0.62f);
	const FLinearColor kTextColour(0.94f, 0.94f, 0.96f, 1.0f);
	const FLinearColor kTextDim(0.62f, 0.64f, 0.68f, 1.0f);

	/** Квадрат с мягкими углами: тёмная подложка панели. */
	UTexture2D* MakePanelTexture(UObject* Outer, int32 Size = 128, float CornerPx = 18.0f)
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
		const float Half = (Size - 1) * 0.5f;
		const float Inner = Half - CornerPx;

		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const float DX = FMath::Max(FMath::Abs(X - Half) - Inner, 0.0f);
				const float DY = FMath::Max(FMath::Abs(Y - Half) - Inner, 0.0f);
				const float Dist = FMath::Sqrt(DX * DX + DY * DY);
				const float Alpha = FMath::Clamp((CornerPx - Dist) / 2.0f, 0.0f, 1.0f);

				const int32 Index = (Y * Size + X) * 4;
				Data[Index + 0] = 255;
				Data[Index + 1] = 255;
				Data[Index + 2] = 255;
				Data[Index + 3] = static_cast<uint8>(Alpha * 255.0f);
			}
		}
		Mip.BulkData.Unlock();
		Texture->UpdateResource();
		return Texture;
	}
}

FVector2f USaoMirrorMenuWidget::CategoryCenter(int32 Index)
{
	// Рельс слева, как в главном меню: пять кружков с шагом 160 px.
	return FVector2f(155.0f, CanvasH * 0.5f + (Index - 2) * 160.0f);
}

void USaoMirrorMenuWidget::GetElements(int32 Category, TArray<FSaoMirrorElement>& Out)
{
	Out.Reset();

	auto AddDisc = [&Out](float X, float Y)
	{
		FSaoMirrorElement Element;
		Element.Center = FVector2f(X, Y);
		Element.Size = FVector2f(ElementRadiusPx * 2.0f, ElementRadiusPx * 2.0f);
		Element.bRound = true;
		Out.Add(Element);
	};

	switch (Category)
	{
	case 0: // тело: мужское / женское
		AddDisc(470.0f, 330.0f);
		AddDisc(650.0f, 330.0f);
		break;

	case 2: // волосы: четыре формы
		AddDisc(430.0f, 300.0f);
		AddDisc(570.0f, 300.0f);
		AddDisc(710.0f, 300.0f);
		AddDisc(850.0f, 300.0f);
		break;

	case 4: // одежда: случайная / сброс роста
		AddDisc(470.0f, 330.0f);
		AddDisc(650.0f, 330.0f);
		break;

	default:
		break;
	}
}

int32 USaoMirrorMenuWidget::GetSwatchCount(int32 Category)
{
	switch (Category)
	{
	case 1: return SkinPalette().Num();
	case 2: return HairPalette().Num();
	case 3: return EyePalette().Num();
	default: return 0;
	}
}

FVector2f USaoMirrorMenuWidget::SwatchCenter(int32 Category, int32 Index)
{
	// 4 в ряд, две строки; ниже кружков формы (для волос — под ними).
	const float StartX = 470.0f;
	const float StepX = 140.0f;
	const float StartY = (Category == 2) ? 560.0f : 400.0f;
	const int32 Column = Index % 4;
	const int32 Row = Index / 4;
	return FVector2f(StartX + Column * StepX, StartY + Row * 150.0f);
}

const TArray<FLinearColor>& USaoMirrorMenuWidget::GetSwatchPalette(int32 Category)
{
	switch (Category)
	{
	case 1: return SkinPalette();
	case 2: return HairPalette();
	case 3: return EyePalette();
	default: return SkinPalette();
	}
}

const TCHAR* USaoMirrorMenuWidget::GetCategoryLabel(int32 Index)
{
	switch (Index)
	{
	case 0: return TEXT("BODY");
	case 1: return TEXT("SKIN");
	case 2: return TEXT("HAIR");
	case 3: return TEXT("EYES");
	case 4: return TEXT("OUTFIT");
	default: return TEXT("");
	}
}

void USaoMirrorMenuWidget::SetAppearance(const FSaoAvatarAppearance& InAppearance)
{
	Appearance = InAppearance;
}

void USaoMirrorMenuWidget::SetActiveCategory(int32 Index)
{
	ActiveCategory = FMath::Clamp(Index, 0, CategoryCount - 1);
}

void USaoMirrorMenuWidget::SetPressed(int32 Category, int32 Element)
{
	PressedCategory = Category;
	PressedElement = Element;
}

void USaoMirrorMenuWidget::SetPressStrength(float InStrength)
{
	PressStrength = FMath::Clamp(InStrength, 0.0f, 1.0f);
}

void USaoMirrorMenuWidget::SetPanelAlpha(float InAlpha)
{
	PanelAlpha = FMath::Clamp(InAlpha, 0.0f, 1.0f);
}

void USaoMirrorMenuWidget::EnsureBrushes()
{
	if (bBrushesReady)
	{
		return;
	}

	UTexture2D* Disc = SaoMenuArt::MakeDiscTexture(this, 256);
	UTexture2D* Glow = SaoMenuArt::MakeGlowTexture(this, 256);
	UTexture2D* Panel = MakePanelTexture(this, 128, 20.0f);

	auto InitBrush = [](FSlateBrush& Brush, UTexture2D* Texture)
	{
		Brush = FSlateBrush();
		Brush.DrawAs = ESlateBrushDrawType::Image;
		Brush.TintColor = FSlateColor(FLinearColor::White);
		if (Texture)
		{
			Brush.SetResourceObject(Texture);
			Brush.ImageSize = FVector2f(Texture->GetSizeX(), Texture->GetSizeY());
		}
	};

	InitBrush(DiscBrush, Disc);
	InitBrush(RingBrush, Disc);
	InitBrush(GlowBrush, Glow);
	InitBrush(PanelBrush, Panel);
	bBrushesReady = true;
}

void USaoMirrorMenuWidget::DrawDisc(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
	const FVector2f& Center, float RadiusPx, const FLinearColor& Tint, float GlowAlpha) const
{
	const FVector2f Size(RadiusPx * 2.0f, RadiusPx * 2.0f);
	const FVector2f TopLeft = Center - FVector2f(RadiusPx, RadiusPx);

	if (GlowAlpha > 0.0f)
	{
		const float GlowRadius = RadiusPx * 1.9f;
		const FPaintGeometry GlowGeometry = Geometry.ToPaintGeometry(
			FVector2f(GlowRadius * 2.0f, GlowRadius * 2.0f),
			FSlateLayoutTransform(1.0f, Center - FVector2f(GlowRadius, GlowRadius)));
		FSlateDrawElement::MakeBox(Out, static_cast<uint32>(Layer), GlowGeometry, &GlowBrush,
			ESlateDrawEffect::None, FLinearColor(Tint.R, Tint.G, Tint.B, GlowAlpha));
	}

	// Кольцо: тот же диск чуть большего размера под основным.
	const FVector2f RingSize(Size.X + 12.0f, Size.Y + 12.0f);
	const FPaintGeometry RingGeometry = Geometry.ToPaintGeometry(
		RingSize, FSlateLayoutTransform(1.0f, Center - RingSize * 0.5f));
	FSlateDrawElement::MakeBox(Out, static_cast<uint32>(Layer), RingGeometry, &RingBrush,
		ESlateDrawEffect::None, kRingColour);

	const FPaintGeometry DiscGeometry = Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(1.0f, TopLeft));
	FSlateDrawElement::MakeBox(Out, static_cast<uint32>(Layer + 1), DiscGeometry, &DiscBrush,
		ESlateDrawEffect::None, Tint);
}

void USaoMirrorMenuWidget::DrawSwatch(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
	const FVector2f& Center, float SizePx, const FLinearColor& Color, bool bSelected) const
{
	const FVector2f Size(SizePx, SizePx);
	const FVector2f TopLeft = Center - Size * 0.5f;
	const FPaintGeometry PaintGeometry = Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(1.0f, TopLeft));

	// Рамка выбора — янтарное кольцо вокруг свотча.
	if (bSelected)
	{
		const float Border = 7.0f;
		const FVector2f Outer(SizePx + Border * 2.0f, SizePx + Border * 2.0f);
		const FPaintGeometry BorderGeometry = Geometry.ToPaintGeometry(
			Outer, FSlateLayoutTransform(1.0f, Center - Outer * 0.5f));
		FSlateDrawElement::MakeBox(Out, static_cast<uint32>(Layer), BorderGeometry, &RingBrush,
			ESlateDrawEffect::None, kAmber);
	}

	FSlateDrawElement::MakeBox(Out, static_cast<uint32>(Layer + 1), PaintGeometry, &PanelBrush,
		ESlateDrawEffect::None, FLinearColor(Color.R, Color.G, Color.B, 1.0f));
}

void USaoMirrorMenuWidget::DrawLabel(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
	const FVector2f& Center, const FString& Text, float Scale, const FLinearColor& Color) const
{
	if (Text.IsEmpty())
	{
		return;
	}

	const FSlateFontInfo FontInfo = FCoreStyle::GetDefaultFontStyle("Bold", static_cast<int32>(FMath::Clamp(Scale, 8.0f, 64.0f)));
	const FVector2f ApproxSize(Text.Len() * Scale * 0.55f, Scale * 1.4f);
	const FPaintGeometry PaintGeometry = Geometry.ToPaintGeometry(
		ApproxSize, FSlateLayoutTransform(1.0f, Center - ApproxSize * 0.5f));
	FSlateDrawElement::MakeText(Out, static_cast<uint32>(Layer), PaintGeometry, Text, FontInfo,
		ESlateDrawEffect::None, Color);
}

int32 USaoMirrorMenuWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 SuperLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements,
		LayerId, InWidgetStyle, bParentEnabled);

	const_cast<USaoMirrorMenuWidget*>(this)->EnsureBrushes();

	int32 Layer = SuperLayer + 1;
	const float Alpha = FMath::Max(PanelAlpha, 0.001f);

	// Подложка панели справа.
	{
		const FVector2f PanelCenter(690.0f, 520.0f);
		const FVector2f PanelSize(660.0f, 700.0f);
		const FPaintGeometry PanelGeometry = AllottedGeometry.ToPaintGeometry(
			PanelSize, FSlateLayoutTransform(1.0f, PanelCenter - PanelSize * 0.5f));
		FSlateDrawElement::MakeBox(OutDrawElements, static_cast<uint32>(Layer), PanelGeometry, &PanelBrush,
			ESlateDrawEffect::None, FLinearColor(kPanelColour.R, kPanelColour.G, kPanelColour.B, kPanelColour.A * Alpha));
	}

	// Рельс категорий.
	for (int32 Index = 0; Index < CategoryCount; ++Index)
	{
		const FVector2f Center = CategoryCenter(Index);
		const bool bActive = (Index == ActiveCategory);
		const bool bPressed = (PressedCategory == Index && PressedElement == INDEX_NONE);
		const float Glow = (bActive ? 0.55f : 0.0f) + (bPressed ? 0.35f * PressStrength : 0.0f);
		const FLinearColor Tint = bActive ? kAmber : kDiscIdle;

		DrawDisc(OutDrawElements, Layer, AllottedGeometry, Center, CategoryRadiusPx, Tint, Glow);
		DrawLabel(OutDrawElements, Layer + 2, AllottedGeometry,
			Center + FVector2f(0.0f, CategoryRadiusPx + 26.0f),
			GetCategoryLabel(Index), 22.0f, bActive ? kAmber : kTextDim);
	}

	// Заголовок страницы.
	DrawLabel(OutDrawElements, Layer + 1, AllottedGeometry, FVector2f(690.0f, 210.0f),
		GetCategoryLabel(ActiveCategory), 34.0f, kTextColour);

	// Элементы-кружки страницы.
	TArray<FSaoMirrorElement> Elements;
	GetElements(ActiveCategory, Elements);
	for (int32 Index = 0; Index < Elements.Num(); ++Index)
	{
		const FSaoMirrorElement& Element = Elements[Index];
		const bool bPressed = (PressedCategory == ActiveCategory && PressedElement == Index);

		FLinearColor Tint = kDiscIdle;
		bool bSelected = false;

		if (ActiveCategory == 0)
		{
			const int32 Gender = (Appearance.Gender == ESaoAvatarGender::Female) ? 1 : 0;
			bSelected = (Gender == Index);
		}
		else if (ActiveCategory == 2)
		{
			bSelected = (Appearance.HairStyleId == Index);
		}

		if (bSelected)
		{
			Tint = kAmber;
		}

		DrawDisc(OutDrawElements, Layer, AllottedGeometry, Element.Center, ElementRadiusPx, Tint,
			bSelected ? 0.45f : (bPressed ? 0.35f * PressStrength : 0.0f));

		const TCHAR* Glyph = TEXT("");
		if (ActiveCategory == 0)
		{
			Glyph = (Index == 0) ? TEXT("M") : TEXT("F");
		}
		else if (ActiveCategory == 2)
		{
			switch (Index)
			{
			case 0: Glyph = TEXT("1"); break;
			case 1: Glyph = TEXT("2"); break;
			case 2: Glyph = TEXT("3"); break;
			default: Glyph = TEXT("4"); break;
			}
		}
		else if (ActiveCategory == 4)
		{
			Glyph = (Index == 0) ? TEXT("R") : TEXT("H");
		}

		DrawLabel(OutDrawElements, Layer + 2, AllottedGeometry, Element.Center,
			FString(Glyph), 30.0f, bSelected ? FLinearColor::Black : kTextColour);
	}

	// Цветовые свотчи.
	const int32 SwatchCount = GetSwatchCount(ActiveCategory);
	if (SwatchCount > 0)
	{
		const TArray<FLinearColor>& Palette = GetSwatchPalette(ActiveCategory);
		const FLinearColor Current = (ActiveCategory == 1) ? Appearance.SkinColor
			: (ActiveCategory == 2) ? Appearance.HairColor : Appearance.EyeColor;

		for (int32 Index = 0; Index < SwatchCount; ++Index)
		{
			const FVector2f Center = SwatchCenter(ActiveCategory, Index);
			const FLinearColor Colour = Palette.IsValidIndex(Index) ? Palette[Index] : FLinearColor::White;

			// «Выбрано» — ближайший цвет палитры к текущему (цвета меняются плавно).
			const bool bSelected = Colour.Equals(Current, 0.02f);
			DrawSwatch(OutDrawElements, Layer, AllottedGeometry, Center, SwatchSizePx, Colour, bSelected);
		}

		DrawLabel(OutDrawElements, Layer + 3, AllottedGeometry, FVector2f(690.0f, 760.0f),
			(ActiveCategory == 1) ? TEXT("SKIN TONE") : (ActiveCategory == 2 ? TEXT("HAIR COLOUR") : TEXT("EYE COLOUR")),
			20.0f, kTextDim);
	}

	if (ActiveCategory == 4)
	{
		DrawLabel(OutDrawElements, Layer + 3, AllottedGeometry, FVector2f(560.0f, 440.0f),
			TEXT("RANDOM"), 20.0f, kTextDim);
		DrawLabel(OutDrawElements, Layer + 3, AllottedGeometry, FVector2f(740.0f, 440.0f),
			TEXT("RESET"), 20.0f, kTextDim);
	}

	// Подписи тела: под кружками.
	if (ActiveCategory == 0)
	{
		DrawLabel(OutDrawElements, Layer + 3, AllottedGeometry, FVector2f(470.0f, 440.0f),
			TEXT("MALE"), 20.0f, kTextDim);
		DrawLabel(OutDrawElements, Layer + 3, AllottedGeometry, FVector2f(650.0f, 440.0f),
			TEXT("FEMALE"), 20.0f, kTextDim);
	}

	return Layer + 4;
}