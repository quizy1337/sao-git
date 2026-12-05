// Copyright Epic Games, Inc. All Rights Reserved.

#include "HUD/SaoHealthHudWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/ScaleBox.h"
#include "Components/TextBlock.h"
#include "Components/WidgetComponent.h"
#include "Engine/Texture2D.h"
#include "Health/HealthComponent.h"
#include "HUD/SaoHudArt.h"
#include "Styling/CoreStyle.h"

USaoHealthHudWidget::USaoHealthHudWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// HUD не должен перехватывать ввод: он только рисуется.
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

TSharedRef<SWidget> USaoHealthHudWidget::RebuildWidget()
{
	if (!bTreeBuilt)
	{
		BuildTree();
		bTreeBuilt = true;
	}
	return Super::RebuildWidget();
}

void USaoHealthHudWidget::BuildTree()
{
	if (!WidgetTree)
	{
		return;
	}

	RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
	WidgetTree->RootWidget = RootCanvas;
	RootCanvas->SetVisibility(ESlateVisibility::HitTestInvisible);

	auto PlaceIn = [](UCanvasPanel* Parent, UWidget* Widget, float X, float Y, float Width, float Height)
	{
		UCanvasPanelSlot* Slot = Parent->AddChildToCanvas(Widget);
		Slot->SetAnchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
		Slot->SetAlignment(FVector2D::ZeroVector);
		Slot->SetAutoSize(false);
		Slot->SetPosition(FVector2D(X, Y));
		Slot->SetSize(FVector2D(Width, Height));
		return Slot;
	};

	auto AddImage = [this, &PlaceIn](UCanvasPanel* Parent, const TCHAR* Name, UTexture2D* Texture,
		float X, float Y, float Width, float Height, const FLinearColor& Tint) -> UImage*
	{
		UImage* Image = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), Name);
		if (Texture)
		{
			Image->SetBrushFromTexture(Texture, false);
		}
		Image->SetColorAndOpacity(Tint);
		Image->SetVisibility(ESlateVisibility::HitTestInvisible);
		PlaceIn(Parent, Image, X, Y, Width, Height);
		return Image;
	};

	// --- процедурные маски (белые, цвет задаётся тинтом) ---
	UTexture2D* ShapeTexture = SaoHudArt::MakeBarShapeTexture(this);
	UTexture2D* ShadeTexture = SaoHudArt::MakeBarShadeTexture(this);
	UTexture2D* FrameTexture = SaoHudArt::MakeBarFrameTexture(this);
	UTexture2D* RimTexture = SaoHudArt::MakeBarRimTexture(this);
	UTexture2D* LeftCapTexture = SaoHudArt::MakeLeftCapTexture(this, 184, 392);
	UTexture2D* MainPanelTexture = SaoHudArt::MakeMainPanelTexture(this, 1500, 196);
	UTexture2D* BadgeTexture = SaoHudArt::MakeRoundedSquareTexture(this, 128, 0.24f);
	UTexture2D* BadgeOutlineTexture = SaoHudArt::MakeRoundedSquareOutlineTexture(this, 128, 0.24f, 2.2f);
	UTexture2D* PlusTexture = SaoHudArt::MakePlusTexture(this, 96);
	UTexture2D* ShadowTexture = SaoHudArt::MakeSoftShadowTexture(this, 128, 0.24f);

	const FLinearColor WhiteTint = ToWidgetColor(FLinearColor(1.0f, 1.0f, 1.0f, 1.0f));
	const FLinearColor ShadowTint(0.0f, 0.0f, 0.0f, 1.0f);
	const FLinearColor BadgeShadowTint(0.0f, 0.0f, 0.0f, 0.35f);
	const FLinearColor OutlineTint = ToWidgetColor(FLinearColor(0.55f, 0.57f, 0.58f, 0.55f));
	const FLinearColor FrameTint = ToWidgetColor(FrameColor);
	const FLinearColor RimTint = ToWidgetColor(RimColor);
	const FLinearColor TrackTint = ToWidgetColor(TrackColor);
	const FLinearColor PlusTint = ToWidgetColor(PlusColor);
	const FLinearColor GlassTint = ToWidgetColor(GlassColor);
	const FLinearColor TextTint = ToWidgetColor(TextColor);

	// --- 1. Отдельная левая плашка с выемкой + белый «+»-бейдж в выемке ---
	// Плашка (X=28..74, Y=6..104) отделена от основной панели (X=80..)
	// прозрачным зазором 6 px. В выемке по левой кромке сидит наш белый
	// скруглённый квадрат с тёмным «+» (без серого фона внутри квадрата).
	constexpr float PanelTop = 6.0f;
	constexpr float PanelHeight = 98.0f;
	constexpr float LeftCapX = 28.0f;
	constexpr float LeftCapW = 46.0f;
	AddImage(RootCanvas, TEXT("LeftCap"), LeftCapTexture, LeftCapX, PanelTop, LeftCapW, PanelHeight, GlassTint);

	constexpr float BadgeSize = 54.0f;
	constexpr float BadgeLeft = 1.0f;
	constexpr float BadgeTop = PanelTop + (PanelHeight - BadgeSize) * 0.5f; // 28.0
	AddImage(RootCanvas, TEXT("BadgeShadow"), ShadowTexture, BadgeLeft + 1.0f, BadgeTop + 3.0f, BadgeSize, BadgeSize, BadgeShadowTint);
	AddImage(RootCanvas, TEXT("Badge"), BadgeTexture, BadgeLeft, BadgeTop, BadgeSize, BadgeSize, WhiteTint);
	AddImage(RootCanvas, TEXT("BadgeOutline"), BadgeOutlineTexture, BadgeLeft, BadgeTop, BadgeSize, BadgeSize, OutlineTint);
	AddImage(RootCanvas, TEXT("Plus"), PlusTexture, BadgeLeft + 13.0f, BadgeTop + 13.0f, 28.0f, 28.0f, PlusTint);

	// --- 2. Основная панель HUD (50% альфы слева -> 0% справа) ---------------
	// Начинается после прозрачного зазора (X=80..830), снизу-справа вырез под ячейки.
	constexpr float PanelW = 750.0f;
	AddImage(RootCanvas, TEXT("MainPanel"), MainPanelTexture, PanelLeft, PanelTop, PanelW, PanelHeight, GlassTint);

	// --- 3. Ник игрока (белый, в строку с полосой HP) ----------------------
	const FSlateFontInfo NameFont = FCoreStyle::GetDefaultFontStyle(FName(TEXT("BoldCondensed")), 28.0f);
	PlayerNameText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PlayerName"));
	PlayerNameText->SetText(FText::FromString(TEXT("quizy")));
	PlayerNameText->SetFont(NameFont);
	PlayerNameText->SetColorAndOpacity(FSlateColor(TextTint));
	PlayerNameText->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
	PlayerNameText->SetShadowOffset(FVector2D(1.0f, 1.5f));
	PlayerNameText->SetJustification(ETextJustify::Center);
	PlayerNameText->SetAutoWrapText(false);
	PlayerNameText->SetVisibility(ESlateVisibility::HitTestInvisible);

	UScaleBox* NameScaleBox = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), TEXT("NameScaleBox"));
	NameScaleBox->SetStretch(EStretch::ScaleToFit);
	NameScaleBox->SetStretchDirection(EStretchDirection::DownOnly);
	NameScaleBox->SetVisibility(ESlateVisibility::HitTestInvisible);
	NameScaleBox->AddChild(PlayerNameText);
	PlaceIn(RootCanvas, NameScaleBox, PanelLeft + 8.0f, BarY + 2.0f, BarX - PanelLeft - 14.0f, BarHeight - 4.0f);

	// --- 4. Полоса HP: тёмный трек, заливка с клипом, канавка и светлая кромка ---
	TrackImage = AddImage(RootCanvas, TEXT("BarTrack"), ShapeTexture, BarX, BarY, BarWidth, BarHeight, TrackTint);

	FillClip = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("FillClip"));
	FillClip->SetClipping(EWidgetClipping::ClipToBounds);
	FillClip->SetVisibility(ESlateVisibility::HitTestInvisible);
	PlaceIn(RootCanvas, FillClip, BarX, BarY, BarWidth, BarHeight);

	FillImage = AddImage(FillClip, TEXT("Fill"), ShapeTexture, 0.0f, 0.0f, BarWidth, BarHeight, ToWidgetColor(HealthyColor));
	FillShade = AddImage(FillClip, TEXT("FillShade"), ShadeTexture, 0.0f, 0.0f, BarWidth, BarHeight, ShadowTint);

	FrameImage = AddImage(RootCanvas, TEXT("BarFrame"), FrameTexture, BarX, BarY, BarWidth, BarHeight, FrameTint);
	RimImage = AddImage(RootCanvas, TEXT("BarRim"), RimTexture, BarX, BarY, BarWidth, BarHeight, RimTint);

	// --- 5. Две отдельные ячейки «HP / HP» и «LV: N» под тонким хвостом ---
	// Отделены прозрачными зазорами от основной панели (4 px сверху, 6 px слева)
	// и друг от друга (5 px между ячейками), с тем же затуханием вправо.
	constexpr float CellTop = 79.0f;
	constexpr float CellHeight = 56.0f;
	constexpr float HealthCellLeft = 520.0f;
	constexpr float HealthCellWidth = 192.0f;
	constexpr float LevelCellLeft = 717.0f;
	constexpr float LevelCellWidth = 113.0f;

	UTexture2D* HealthCellTexture = SaoHudArt::MakeFadedRoundedBoxTexture(
		this, 384, 112, 10.0f,
		(HealthCellLeft - PanelLeft) / PanelW,
		(HealthCellLeft + HealthCellWidth - PanelLeft) / PanelW);
	UTexture2D* LevelCellTexture = SaoHudArt::MakeFadedRoundedBoxTexture(
		this, 226, 112, 10.0f,
		(LevelCellLeft - PanelLeft) / PanelW,
		(LevelCellLeft + LevelCellWidth - PanelLeft) / PanelW);

	AddImage(RootCanvas, TEXT("HealthCell"), HealthCellTexture, HealthCellLeft, CellTop, HealthCellWidth, CellHeight, GlassTint);
	AddImage(RootCanvas, TEXT("LevelCell"), LevelCellTexture, LevelCellLeft, CellTop, LevelCellWidth, CellHeight, GlassTint);

	const FSlateFontInfo ValueFont = FCoreStyle::GetDefaultFontStyle(FName(TEXT("BoldCondensed")), 24.0f);
	auto AddCellText = [this, &ValueFont, &PlaceIn, TextTint](
		const TCHAR* BoxName, const TCHAR* TextName, ETextJustify::Type Justify,
		float X, float Y, float W, float H) -> UTextBlock*
	{
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TextName);
		Text->SetFont(ValueFont);
		Text->SetColorAndOpacity(FSlateColor(TextTint));
		Text->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.45f));
		Text->SetShadowOffset(FVector2D(1.0f, 1.5f));
		Text->SetJustification(Justify);
		Text->SetAutoWrapText(false);
		Text->SetVisibility(ESlateVisibility::HitTestInvisible);

		UScaleBox* ScaleBox = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), BoxName);
		ScaleBox->SetStretch(EStretch::ScaleToFit);
		ScaleBox->SetStretchDirection(EStretchDirection::DownOnly);
		ScaleBox->SetVisibility(ESlateVisibility::HitTestInvisible);
		ScaleBox->AddChild(Text);
		PlaceIn(RootCanvas, ScaleBox, X, Y, W, H);
		return Text;
	};

	HealthValueText = AddCellText(TEXT("HealthValueBox"), TEXT("HealthValue"), ETextJustify::Right,
		HealthCellLeft + 10.0f, CellTop + 12.0f, HealthCellWidth - 24.0f, 32.0f);
	HealthValueText->SetText(FText::FromString(TEXT("100 / 100")));

	LevelValueText = AddCellText(TEXT("LevelValueBox"), TEXT("LevelValue"), ETextJustify::Left,
		LevelCellLeft + 14.0f, CellTop + 12.0f, LevelCellWidth - 22.0f, 32.0f);
	LevelValueText->SetText(FText::FromString(FString::Printf(TEXT("LV: %d"), FMath::Max(1, PlayerLevel))));

	// Стартовое состояние до привязки к компоненту.
	UpdateBar();
}

void USaoHealthHudWidget::BindHealthComponent(UHealthComponent* InHealthComponent)
{
	if (HealthComponent == InHealthComponent)
	{
		if (HealthComponent)
		{
			SetHealth(HealthComponent->GetHealth(), HealthComponent->GetMaxHealth());
		}
		return;
	}

	UnbindHealthComponent();
	HealthComponent = InHealthComponent;

	if (HealthComponent)
	{
		HealthComponent->OnHealthChanged.AddUniqueDynamic(this, &USaoHealthHudWidget::HandleHealthChanged);
		HealthComponent->OnDeath.AddUniqueDynamic(this, &USaoHealthHudWidget::HandleDeath);
		SetHealth(HealthComponent->GetHealth(), HealthComponent->GetMaxHealth());
	}
	else
	{
		SetHealth(0.0f, 100.0f);
	}
}

void USaoHealthHudWidget::UnbindHealthComponent()
{
	if (HealthComponent)
	{
		HealthComponent->OnHealthChanged.RemoveDynamic(this, &USaoHealthHudWidget::HandleHealthChanged);
		HealthComponent->OnDeath.RemoveDynamic(this, &USaoHealthHudWidget::HandleDeath);
	}
	HealthComponent = nullptr;
}

void USaoHealthHudWidget::SetPlayerName(const FString& InPlayerName)
{
	if (PlayerNameText)
	{
		const FString Name = InPlayerName.IsEmpty() ? TEXT("quizy") : InPlayerName;
		PlayerNameText->SetText(FText::FromString(Name));
	}
	RequestHostRedraw();
}

void USaoHealthHudWidget::SetPlayerLevel(int32 InLevel)
{
	PlayerLevel = FMath::Max(1, InLevel);
	if (LevelValueText)
	{
		LevelValueText->SetText(FText::FromString(FString::Printf(TEXT("LV: %d"), PlayerLevel)));
	}
	RequestHostRedraw();
}

void USaoHealthHudWidget::SetHealth(float InCurrentHealth, float InMaxHealth)
{
	ShownMaxHealth = FMath::Max(1.0f, InMaxHealth);
	ShownHealth = FMath::Clamp(InCurrentHealth, 0.0f, ShownMaxHealth);
	UpdateBar();
}

void USaoHealthHudWidget::SetHostWidgetComponent(UWidgetComponent* InHostComponent)
{
	HostWidgetComponent = InHostComponent;
	RequestHostRedraw();
}

void USaoHealthHudWidget::UpdateBar()
{
	const float Percent = ShownMaxHealth > KINDA_SMALL_NUMBER
		? FMath::Clamp(ShownHealth / ShownMaxHealth, 0.0f, 1.0f)
		: 0.0f;

	if (FillClip)
	{
		UCanvasPanelSlot* ClipSlot = Cast<UCanvasPanelSlot>(FillClip->Slot);
		if (ClipSlot)
		{
			ClipSlot->SetSize(FVector2D(Percent * BarWidth, BarHeight));
		}
		FillClip->SetVisibility(Percent > 0.0f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	if (FillImage)
	{
		FillImage->SetColorAndOpacity(ToWidgetColor(TierColor(Percent)));
	}

	// Числа ХП в блоке справа-внизу: «текущее / максимум».
	if (HealthValueText)
	{
		HealthValueText->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"),
			FMath::RoundToInt(ShownHealth), FMath::RoundToInt(ShownMaxHealth))));
	}

	RequestHostRedraw();
}

FLinearColor USaoHealthHudWidget::TierColor(float Percent) const
{
	const float Warn = FMath::Clamp(WarningThreshold, 0.0f, 1.0f);
	const float Crit = FMath::Clamp(CriticalThreshold, 0.0f, Warn);

	if (Percent >= Warn)
	{
		return HealthyColor;
	}
	if (Percent >= Crit)
	{
		return WarningColor;
	}
	return CriticalColor;
}

FLinearColor USaoHealthHudWidget::ToWidgetColor(const FLinearColor& SrgbColor) const
{
	if (bCompensateWorldWidgetGamma)
	{
		return SaoHudArt::WorldWidgetColor(SrgbColor);
	}

	auto Decode = [](float Channel)
	{
		const float C = FMath::Clamp(Channel, 0.0f, 1.0f);
		return C <= 0.04045f ? C / 12.92f : FMath::Pow((C + 0.055f) / 1.055f, 2.4f);
	};

	return FLinearColor(Decode(SrgbColor.R), Decode(SrgbColor.G), Decode(SrgbColor.B), SrgbColor.A);
}

void USaoHealthHudWidget::RequestHostRedraw()
{
	bPendingRedraw = true;
	if (HostWidgetComponent)
	{
		HostWidgetComponent->RequestRenderUpdate();
	}
}

void USaoHealthHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// Второй запрос на кадр позже: к этому моменту Slate уже разложил новую
	// геометрию клипа, и render target мирового виджета получает свежую картинку.
	if (bPendingRedraw)
	{
		bPendingRedraw = false;
		if (HostWidgetComponent)
		{
			HostWidgetComponent->RequestRenderUpdate();
		}
	}
}

void USaoHealthHudWidget::HandleHealthChanged(float NewHealth, float InMaxHealth, float Delta)
{
	SetHealth(NewHealth, InMaxHealth);
}

void USaoHealthHudWidget::HandleDeath(AActor* Killer, AController* KillerController)
{
	const float MaxHealth = HealthComponent ? HealthComponent->GetMaxHealth() : ShownMaxHealth;
	SetHealth(0.0f, MaxHealth);
}

void USaoHealthHudWidget::NativeDestruct()
{
	UnbindHealthComponent();
	Super::NativeDestruct();
}