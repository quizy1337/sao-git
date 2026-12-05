// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SaoKillResultWidget.generated.h"

class UCanvasPanel;
class UImage;
class UTextBlock;
class UTexture2D;
class UWidgetComponent;

/**
 * Всплывающее окно «Result» в стиле SAO при убийстве моба:
 * полупрозрачное белое матовое стекло, заголовок «Result» и три строки
 * (Exp / Col / Items), разделённые тонкими тёмными линиями.
 *
 * Строится целиком в C++ (как USaoHealthHudWidget и USaoMenuWidget), без WBP.
 */
UCLASS()
class SAO_VR_API USaoKillResultWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	USaoKillResultWidget(const FObjectInitializer& ObjectInitializer);

	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** Задать числа награды в строках Exp / Col / Items. */
	void SetResult(int32 Exp, int32 Col, int32 Items);

	/** Текущая прозрачность всей карточки для анимации появления/затухания (0..1). */
	void SetFadeAlpha(float InAlpha);

	/** Множитель прозрачности белого фона карточки (0..1, по умолчанию 1.0). */
	void SetPanelOpacity(float InOpacity);

	/** Компонент-хозяин: нужен для принудительной перерисовки render target мирового виджета. */
	void SetHostWidgetComponent(UWidgetComponent* InHostComponent);

	static constexpr float CanvasW = 540.0f;
	static constexpr float CanvasH = 490.0f;

private:
	void BuildTree();
	void RequestHostRedraw();

	static UTexture2D* MakeFrostedPanelTexture(UObject* Outer, int32 Width, int32 Height);
	static UTexture2D* MakeSolidWhiteTexture(UObject* Outer, int32 Size = 8);

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> RootCanvas;

	UPROPERTY(Transient)
	TObjectPtr<UImage> PanelBgImage;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ExpValueText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ColValueText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ItemsValueText;

	UPROPERTY(Transient)
	TObjectPtr<UWidgetComponent> HostWidgetComponent;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> PanelTexture;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> LineTexture;

	int32 ShownExp = 352;
	int32 ShownCol = 180;
	int32 ShownItems = 1;
	float FadeAlpha = 1.0f;
	float PanelOpacity = 1.0f;
	bool bTreeBuilt = false;
	bool bPendingRedraw = false;
};
