// Copyright Epic Games, Inc. All Rights Reserved.

#include "HUD/SaoKillResultWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/WidgetComponent.h"
#include "Engine/Texture2D.h"
#include "Styling/CoreStyle.h"

namespace
{
	// Калибровка под тонмаппинг мирового WidgetComponent (та же формула, что в SaoMenuWidget).
	FLinearColor ResultSrgbToWidgetTint(float R, float G, float B, float A = 1.0f)
	{
		auto Solve = [](float C)
		{
			const float Clamped = FMath::Clamp(C, 0.0f, 1.0f);
			const float Lin = Clamped <= 0.04045f
				? Clamped / 12.92f
				: FMath::Pow((Clamped + 0.055f) / 1.055f, 2.4f);
			return Lin <= 0.0f ? 0.0f : FMath::Pow(Lin / 1.687f, 1.0f / 0.787f);
		};
		return FLinearColor(Solve(R), Solve(G), Solve(B), FMath::Clamp(A, 0.0f, 1.0f));
	}
}

USaoKillResultWidget::USaoKillResultWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

TSharedRef<SWidget> USaoKillResultWidget::RebuildWidget()
{
	if (!bTreeBuilt)
	{
		BuildTree();
		bTreeBuilt = true;
	}
	return Super::RebuildWidget();
}

UTexture2D* USaoKillResultWidget::MakeFrostedPanelTexture(UObject* Outer, int32 Width, int32 Height)
{
	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8,
		MakeUniqueObjectName(Outer ? Outer : GetTransientPackage(), UTexture2D::StaticClass(), TEXT("SaoKillResult_Panel")));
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

	const float FW = static_cast<float>(Width);
	const float FH = static_cast<float>(Height);
	constexpr float BorderPx = 2.0f;

	for (int32 Y = 0; Y < Height; ++Y)
	{
		const float Py = Y + 0.5f;
		const float V = Py / FH;
		const float EdgeDistY = FMath::Min(Py, FH - Py);

		for (int32 X = 0; X < Width; ++X)
		{
			const float Px = X + 0.5f;
			const float U = Px / FW;
			const float EdgeDistX = FMath::Min(Px, FW - Px);
			const float EdgeDist = FMath::Min(EdgeDistX, EdgeDistY);

			// Чисто-белое матовое стекло («еле прозрачное» — фон мягко просвечивает,
			// но карточка остаётся белой, не уходя в серый).
			const float DiagMix = FMath::Clamp((1.0f - U) * 0.45f + V * 0.55f, 0.0f, 1.0f);
			float Alpha = FMath::Lerp(0.56f, 0.65f, DiagMix);
			constexpr float Brightness = 1.0f;

			// Мягкий стеклянный блик вдоль диагонали (без снижения яркости ниже белого).
			const float SpecBand = FMath::Exp(-FMath::Square((U * 0.75f + (1.0f - V) * 0.25f - 0.36f) / 0.22f));
			Alpha = FMath::Min(0.72f, Alpha + SpecBand * 0.04f);

			if (EdgeDist <= BorderPx)
			{
				Alpha = 0.90f;
			}

			// Сглаживание самой внешней кромки в 1 пиксель.
			const float OuterAA = FMath::Clamp(EdgeDist / 1.0f, 0.0f, 1.0f);
			Alpha = FMath::Clamp(Alpha * OuterAA, 0.0f, 1.0f);

			const uint8 C = static_cast<uint8>(Brightness * 255.0f + 0.5f);
			const int32 Index = (Y * Width + X) * 4;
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

UTexture2D* USaoKillResultWidget::MakeSolidWhiteTexture(UObject* Outer, int32 Size)
{
	UTexture2D* Texture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8,
		MakeUniqueObjectName(Outer ? Outer : GetTransientPackage(), UTexture2D::StaticClass(), TEXT("SaoKillResult_White")));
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

	const int32 ByteCount = Size * Size * 4;
	FMemory::Memset(Data, 255, ByteCount);

	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

void USaoKillResultWidget::BuildTree()
{
	if (!WidgetTree)
	{
		return;
	}

	PanelTexture = MakeFrostedPanelTexture(this, static_cast<int32>(CanvasW), static_cast<int32>(CanvasH));
	LineTexture = MakeSolidWhiteTexture(this, 8);

	RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
	WidgetTree->RootWidget = RootCanvas;
	RootCanvas->SetVisibility(ESlateVisibility::HitTestInvisible);
	RootCanvas->SetRenderOpacity(FadeAlpha);

	// 1. Фон — чисто-белое матовое стекло SAO (еле прозрачное, ~60% альфы в UE-бленде).
	// Без затемняющего тинта: White даёт чистый белый без ухода в серый после тонмапа.
	PanelBgImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("PanelBg"));
	if (PanelTexture)
	{
		PanelBgImage->SetBrushFromTexture(PanelTexture, false);
	}
	PanelBgImage->SetColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, PanelOpacity));
	PanelBgImage->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UCanvasPanelSlot* BgSlot = RootCanvas->AddChildToCanvas(PanelBgImage))
	{
		BgSlot->SetAnchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
		BgSlot->SetAlignment(FVector2D::ZeroVector);
		BgSlot->SetPosition(FVector2D::ZeroVector);
		BgSlot->SetSize(FVector2D(CanvasW, CanvasH));
		BgSlot->SetAutoSize(false);
	}

	// Единый тёмно-графитовый тон чернил для заголовка, строк и разделителей (как на референсе).
	const FLinearColor InkTint = ResultSrgbToWidgetTint(42.0f / 255.0f, 42.0f / 255.0f, 46.0f / 255.0f, 1.0f);
	const FLinearColor DividerTint(InkTint.R, InkTint.G, InkTint.B, 0.85f);

	// 2. Три горизонтальные разделительные линии (под Result, Exp, Col).
	constexpr float MarginX = 48.0f;
	const float LineWidth = CanvasW - MarginX * 2.0f;
	constexpr float LineThickness = 2.0f;
	const float LineYs[3] = { 104.0f, 232.0f, 360.0f };

	for (int32 i = 0; i < 3; ++i)
	{
		UImage* Line = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(),
			*FString::Printf(TEXT("Divider%d"), i));
		if (LineTexture)
		{
			Line->SetBrushFromTexture(LineTexture, false);
		}
		Line->SetColorAndOpacity(DividerTint);
		Line->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (UCanvasPanelSlot* LineSlot = RootCanvas->AddChildToCanvas(Line))
		{
			LineSlot->SetAnchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
			LineSlot->SetAlignment(FVector2D(0.0f, 0.5f));
			LineSlot->SetPosition(FVector2D(MarginX, LineYs[i]));
			LineSlot->SetSize(FVector2D(LineWidth, LineThickness));
			LineSlot->SetAutoSize(false);
		}
	}

	// 3. Заголовок «Result» по центру верхней зоны.
	const FSlateFontInfo HeaderFont = FCoreStyle::GetDefaultFontStyle(FName(TEXT("BoldCondensed")), 40.0f);
	UTextBlock* TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TitleResult"));
	TitleText->SetText(FText::FromString(TEXT("Result")));
	TitleText->SetFont(HeaderFont);
	TitleText->SetColorAndOpacity(FSlateColor(InkTint));
	TitleText->SetJustification(ETextJustify::Center);
	TitleText->SetAutoWrapText(false);
	TitleText->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UCanvasPanelSlot* TitleSlot = RootCanvas->AddChildToCanvas(TitleText))
	{
		TitleSlot->SetAnchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
		TitleSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		TitleSlot->SetAutoSize(true);
		TitleSlot->SetPosition(FVector2D(CanvasW * 0.5f, 56.0f));
	}

	// 4. Строки Exp / Col / Items и значения справа.
	const FSlateFontInfo RowFont = FCoreStyle::GetDefaultFontStyle(FName(TEXT("BoldCondensed")), 37.0f);
	constexpr float TextInsetX = 50.0f;
	const float RowCenterYs[3] = { 168.0f, 296.0f, 424.0f };
	const TCHAR* RowLabels[3] = { TEXT("Exp"), TEXT("Col"), TEXT("Items") };
	const TCHAR* RowNames[3] = { TEXT("LabelExp"), TEXT("LabelCol"), TEXT("LabelItems") };

	auto MakeRowText = [this, &RowFont, &InkTint](const TCHAR* Name, const FString& InitialText,
		ETextJustify::Type Justify, const FVector2D& Pos, const FVector2D& Alignment) -> UTextBlock*
	{
		UTextBlock* Block = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		Block->SetText(FText::FromString(InitialText));
		Block->SetFont(RowFont);
		Block->SetColorAndOpacity(FSlateColor(InkTint));
		Block->SetJustification(Justify);
		Block->SetAutoWrapText(false);
		Block->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (UCanvasPanelSlot* Slot = RootCanvas->AddChildToCanvas(Block))
		{
			Slot->SetAnchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
			Slot->SetAlignment(Alignment);
			Slot->SetAutoSize(true);
			Slot->SetPosition(Pos);
		}
		return Block;
	};

	for (int32 i = 0; i < 3; ++i)
	{
		MakeRowText(RowNames[i], RowLabels[i], ETextJustify::Left,
			FVector2D(TextInsetX, RowCenterYs[i]), FVector2D(0.0f, 0.5f));
	}

	ExpValueText = MakeRowText(TEXT("ValueExp"), FString::FromInt(ShownExp), ETextJustify::Right,
		FVector2D(CanvasW - TextInsetX, RowCenterYs[0]), FVector2D(1.0f, 0.5f));
	ColValueText = MakeRowText(TEXT("ValueCol"), FString::FromInt(ShownCol), ETextJustify::Right,
		FVector2D(CanvasW - TextInsetX, RowCenterYs[1]), FVector2D(1.0f, 0.5f));
	ItemsValueText = MakeRowText(TEXT("ValueItems"), FString::FromInt(ShownItems), ETextJustify::Right,
		FVector2D(CanvasW - TextInsetX, RowCenterYs[2]), FVector2D(1.0f, 0.5f));
}

void USaoKillResultWidget::SetResult(int32 Exp, int32 Col, int32 Items)
{
	ShownExp = FMath::Max(0, Exp);
	ShownCol = FMath::Max(0, Col);
	ShownItems = FMath::Max(0, Items);

	if (ExpValueText)
	{
		ExpValueText->SetText(FText::FromString(FString::FromInt(ShownExp)));
	}
	if (ColValueText)
	{
		ColValueText->SetText(FText::FromString(FString::FromInt(ShownCol)));
	}
	if (ItemsValueText)
	{
		ItemsValueText->SetText(FText::FromString(FString::FromInt(ShownItems)));
	}
	RequestHostRedraw();
}

void USaoKillResultWidget::SetFadeAlpha(float InAlpha)
{
	FadeAlpha = FMath::Clamp(InAlpha, 0.0f, 1.0f);
	if (RootCanvas)
	{
		RootCanvas->SetRenderOpacity(FadeAlpha);
	}
	RequestHostRedraw();
}

void USaoKillResultWidget::SetPanelOpacity(float InOpacity)
{
	PanelOpacity = FMath::Clamp(InOpacity, 0.0f, 1.5f);
	if (PanelBgImage)
	{
		PanelBgImage->SetColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, PanelOpacity));
	}
	RequestHostRedraw();
}

void USaoKillResultWidget::SetHostWidgetComponent(UWidgetComponent* InHostComponent)
{
	HostWidgetComponent = InHostComponent;
	RequestHostRedraw();
}

void USaoKillResultWidget::RequestHostRedraw()
{
	bPendingRedraw = true;
	if (HostWidgetComponent)
	{
		HostWidgetComponent->RequestRenderUpdate();
	}
}

void USaoKillResultWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (bPendingRedraw)
	{
		bPendingRedraw = false;
		if (HostWidgetComponent)
		{
			HostWidgetComponent->RequestRenderUpdate();
		}
	}
}
