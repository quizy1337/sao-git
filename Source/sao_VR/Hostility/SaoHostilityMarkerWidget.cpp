// Copyright Epic Games, Inc. All Rights Reserved.

#include "Hostility/SaoHostilityMarkerWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "Math/UnrealMathUtility.h"

namespace
{
	/** sRGB (как видно на экране) -> линейный -> обратная поправка тонмапа мир-виджета. */
	FLinearColor SrgbToMarkerTint(float R, float G, float B)
	{
		auto Solve = [](float C)
		{
			const float Lin = C <= 0.04045f ? C / 12.92f : FMath::Pow((C + 0.055f) / 1.055f, 2.4f);
			return Lin <= 0.0f ? 0.0f : FMath::Pow(Lin / 1.687f, 1.0f / 0.787f);
		};
		return FLinearColor(Solve(R), Solve(G), Solve(B), 1.0f);
	}

	const FLinearColor kGreenScreen(0.20f, 0.85f, 0.35f, 1.0f);
	const FLinearColor kYellowScreen(1.00f, 0.78f, 0.10f, 1.0f);
	const FLinearColor kRedScreen(0.95f, 0.20f, 0.16f, 1.0f);

	const FLinearColor kGreenTint = SrgbToMarkerTint(kGreenScreen.R, kGreenScreen.G, kGreenScreen.B);
	const FLinearColor kYellowTint = SrgbToMarkerTint(kYellowScreen.R, kYellowScreen.G, kYellowScreen.B);
	const FLinearColor kRedTint = SrgbToMarkerTint(kRedScreen.R, kRedScreen.G, kRedScreen.B);
}

USaoHostilityMarkerWidget::USaoHostilityMarkerWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

TSharedRef<SWidget> USaoHostilityMarkerWidget::RebuildWidget()
{
	if (!bTreeBuilt)
	{
		BuildTree();
		bTreeBuilt = true;
	}
	return Super::RebuildWidget();
}

void USaoHostilityMarkerWidget::BuildTree()
{
	if (!WidgetTree)
	{
		return;
	}

	RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
	WidgetTree->RootWidget = RootCanvas;
	if (!RootCanvas)
	{
		return;
	}

	DiamondTexture = MakeDiamondTexture(this, static_cast<int32>(CanvasSize));
	DiamondImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Diamond"));
	if (!DiamondImage)
	{
		return;
	}

	if (DiamondTexture)
	{
		DiamondImage->SetBrushFromTexture(DiamondTexture, false);
	}
	DiamondImage->SetColorAndOpacity(GetWidgetTint(MarkerColor));
	// Ромб — только картинка: он не должен перехватывать попадания по меню/рукам.
	DiamondImage->SetVisibility(ESlateVisibility::HitTestInvisible);

	if (UCanvasPanelSlot* DiamondSlot = RootCanvas->AddChildToCanvas(DiamondImage))
	{
		DiamondSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		DiamondSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		DiamondSlot->SetSize(FVector2D(CanvasSize, CanvasSize));
		DiamondSlot->SetPosition(FVector2D::ZeroVector);
		DiamondSlot->SetAutoSize(false);
	}
}

void USaoHostilityMarkerWidget::SetMarkerColor(ESaoHostilityColor NewColor)
{
	MarkerColor = NewColor;
	if (DiamondImage)
	{
		DiamondImage->SetColorAndOpacity(GetWidgetTint(NewColor));
	}
}

FLinearColor USaoHostilityMarkerWidget::GetScreenColor(ESaoHostilityColor Color)
{
	switch (Color)
	{
	case ESaoHostilityColor::Yellow: return kYellowScreen;
	case ESaoHostilityColor::Red:    return kRedScreen;
	default:                         return kGreenScreen;
	}
}

FLinearColor USaoHostilityMarkerWidget::GetWidgetTint(ESaoHostilityColor Color)
{
	switch (Color)
	{
	case ESaoHostilityColor::Yellow: return kYellowTint;
	case ESaoHostilityColor::Red:    return kRedTint;
	default:                         return kGreenTint;
	}
}

UTexture2D* USaoHostilityMarkerWidget::MakeDiamondTexture(UObject* Outer, int32 Size)
{
	if (Size < 16)
	{
		return nullptr;
	}

	UTexture2D* Texture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8,
		MakeUniqueObjectName(Outer ? Outer : GetTransientPackage(), UTexture2D::StaticClass(),
			TEXT("SaoDiamondTexture")));
	if (!Texture || !Texture->GetPlatformData() || Texture->GetPlatformData()->Mips.Num() == 0)
	{
		return nullptr;
	}

	Texture->SRGB = true;
	Texture->Filter = TF_Bilinear;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;
	Texture->NeverStream = true;
	Texture->LODGroup = TEXTUREGROUP_UI;

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	if (!Data)
	{
		Mip.BulkData.Unlock();
		return nullptr;
	}

	// Ромб задаётся L1-нормой: |x|+|y| <= 1. Ось Y текстуры идёт вниз, но ромб
	// симметричен, поэтому переворот не важен.
	const float InvHalf = 2.0f / static_cast<float>(Size);
	const float PixelsToEdge = static_cast<float>(Size) * 0.5f;
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const float Px = (static_cast<float>(X) + 0.5f) * InvHalf - 1.0f;
			const float Py = (static_cast<float>(Y) + 0.5f) * InvHalf - 1.0f;
			const float D = FMath::Abs(Px) + FMath::Abs(Py);

			// Сглаживание кромки: 1.6 пикселя по нормали к диагональной грани.
			const float Alpha = FMath::Clamp((1.0f - D) * PixelsToEdge / 1.6f, 0.0f, 1.0f);

			// Тёмная обводка у самого края и лёгкое затемнение к кромке.
			const float Rim = FMath::SmoothStep(0.80f, 0.88f, D);
			float Brightness = FMath::Lerp(1.0f, 0.30f, Rim);
			Brightness *= 1.0f - 0.05f * FMath::Clamp(D, 0.0f, 1.0f);

			const int32 Index = (Y * Size + X) * 4;
			const uint8 Value = static_cast<uint8>(FMath::Clamp(Brightness, 0.0f, 1.0f) * 255.0f + 0.5f);
			Data[Index + 0] = Value;
			Data[Index + 1] = Value;
			Data[Index + 2] = Value;
			Data[Index + 3] = static_cast<uint8>(FMath::Clamp(Alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
		}
	}

	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}