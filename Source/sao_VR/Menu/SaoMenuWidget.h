// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Menu/SaoMenuPanelsView.h"
#include "Progression/SaoProgressionTypes.h"
#include "SaoMenuWidget.generated.h"

class UImage;
class UTextBlock;
class UTexture2D;
class UTexture;
class UCanvasPanel;
class UCanvasPanelSlot;
class USaoProgGraphLayerWidget;
class UTexture2D;

/**
 * Меню SAO в мире: вертикальный рельс из 5 кружков.
 *
 * Порт поведения из Unity-реализации проекта sao (VRMenuController):
 *   - все кнопки в покое белые с серыми иконками;
 *   - янтарной становится ТОЛЬКО кнопка, которую сейчас нажимают пальцем (кроссфейд 0.07 с);
 *   - появление: кружки выезжают сверху вниз, НИЖНИЙ первым,
 *     slide 0.1267 с, шаг 0.0667 с, easing 1-(1-k)^3, альфа гаснет к половине хода.
 *
 * Геометрия взята из Unity-билдера: круг 120, шаг 129 -> здесь 96 и 104.
 */
UCLASS()
class SAO_VR_API USaoMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	USaoMenuWidget(const FObjectInitializer& ObjectInitializer);

	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** Секунды с момента открытия (меню живёт по своему таймлайну). */
	void SetMenuTime(float InSeconds);

	/** Множитель общей прозрачности (0..1) — используется при сворачивании. */
	void SetCloseAlpha(float InAlpha);

	/** Нажатие пальцем на кнопку (0..4), с гистерезисом на стороне актора. */
	void SetButtonPressed(int32 ButtonIndex, bool bPressed);

	/**
	 * Палец рядом с кнопкой (4 см), но ещё не коснулся: кружок сразу горит янтарём.
	 * INDEX_NONE — палец ушёл. Нажатие (SetButtonPressed) важнее наведения.
	 */
	void SetHoverIndex(int32 ButtonIndex);
	int32 GetHoverIndex() const { return HoverIndex; }

	/** Наведение пальца на строку подменю (0..2), INDEX_NONE — нет. */
	void SetSubHoverIndex(int32 SubIndex);

	/** Обратный выезд: кружки улетают вверх в том же ритме, в каком появлялись. */
	void BeginClose();

	/*
	 * Янтарь и переезд ведёт актор: выбранная (последняя нажатая) кнопка горит
	 * и стоит наверху рельса, пока не нажмут другую; при открытии всё на местах.
	 * При сортировке остальные кружки сохраняют свой порядок и сдвигаются вниз.
	 */
	void SetHighlightIndex(int32 ButtonIndex);
	int32 GetHighlightIndex() const { return HighlightIndex; }

	/** Нажатие/выбор одной из 3 стеклянных полосок подменю справа от рельса (0..2, INDEX_NONE — нет). */
	void SetSubHighlightIndex(int32 SubIndex);
	int32 GetSubHighlightIndex() const { return SubHighlightIndex; }
	void SetSubItemPressed(int32 SubIndex, bool bPressedNow);

	/** Подменю 3-го уровня (справа от уровня 2): содержимое задаётся массивом строк и состоянием. */
	struct FSubMenuItemView
	{
		FString Label;
		FString RightValue;
		UTexture2D* Icon = nullptr;
		bool bToggledOn = false;
	};
	void SetSub3Items(const TArray<FSubMenuItemView>& Items, int32 ActiveRow, int32 ParentSub2Row);
	void SetSub3HighlightIndex(int32 Index);
	void SetSub3HoverIndex(int32 Index);
	void SetSub3ItemPressed(int32 Index, bool bPressedNow);
	/** Строка 3-го уровня, развёрнутая в панель кнопок Play / Preview / Delete (как в 4548.mp4). */
	void SetSub3ActionRow(int32 RowIndex);
	void SetSub3ActionHoverIndex(int32 ActionIndex /* -1, 0=Play, 1=Preview, 2=Delete */);

	/** Подменю 4-го уровня (Graphics / Music and Sound). */
	void SetSub4Items(const TArray<FSubMenuItemView>& Items, int32 ActiveRow, int32 ParentSub3Row);
	void SetSub4HighlightIndex(int32 Index);
	void SetSub4HoverIndex(int32 Index);
	void SetSub4ItemPressed(int32 Index, bool bPressedNow);

	/** Открытие/закрытие модального диалога (Logout / CreateParty / PartyCreated / PartyDetails / DisbandParty). */
	void SetDialogMode(ESaoMenuDialogMode InMode, const FString& InPartyName = TEXT(""));
	ESaoMenuDialogMode GetDialogMode() const { return DialogMode; }
	void SetConfirmDialogOpen(bool bOpen);
	bool IsConfirmDialogOpen() const { return DialogMode != ESaoMenuDialogMode::None; }
	void SetDialogHoverIndex(int32 Index);

	/** Показать красную гексагональную плашку «Not implemented» поверх меню. */
	void ShowAlertBanner(const FString& Message, float DurationSec = 2.2f);
	void HideAlertBanner();

	/** Состояние левых карточек Party и Map. */
	void SetPartyState(bool bInParty, const FString& PartyName);
	void SetMapQuestMode(bool bShowQuests);
	void SetMapZoom(float InZoom);
	void SetMapPlayerNormalized(const FVector2D& InNormPos, float InYawDeg);
	void SetMapBtnHoverIndex(int32 Index);
	void SetMapBtnPressed(int32 Index, bool bPressedNow);

	/** Подсветка кнопки SKILL TREE (Avatar) и элементов меню прокачки при наведении за 4 см. */
	void SetAvatarConfirmHovered(bool bHovered);
	void SetProgHoverKind(int32 InHoverClose, int32 InHoverUpgrade, int32 InHoverUpgradeAgi, int32 InHoverNodeId);

	// ------------------------------------------------------------ прогрессия
	/** Открыть/закрыть полноэкранное меню прокачки (рельс и подменю при этом скрыты). */
	void SetProgressionOpen(bool bOpen);
	bool IsProgressionOpen() const { return bProgressionOpen; }

	void SetProgressionModel(const FSaoProgressionViewModel& InModel);
	const FSaoProgressionViewModel& GetProgressionModel() const { return ProgModel; }

	void SetProgressionSelectedNode(int32 NodeId);
	int32 GetProgressionSelectedNode() const { return ProgSelectedNode; }

	void SetProgressionPressedNode(int32 NodeId, bool bPressedNow);

	/** Вспышка на узле после успешной прокачки (0..1, гаснет в NativeTick). */
	void TriggerProgressionUpgradeFlash();

	/** Данные окна Appraisal (предпросмотр предмета). */
	struct FSaoAppraisalView
	{
		FString Name;
		FString Subtitle;
		FString Col1[5];
		FString Col2[5];
		FString Description;
		FString SellValue;
		FString Skin;
	};

	/** Открыть/закрыть отдельное окно Appraisal; основное меню на это время скрыто. */
	void SetAppraisalOpen(bool bOpen);
	bool IsAppraisalOpen() const { return bAppraisalOpen; }
	void SetAppraisalView(const FSaoAppraisalView& InView);
	void SetAppraisalModelTexture(UTexture* InTexture);
	void SetAppraisalIconTexture(UTexture2D* InTexture);

	/** Имя игрока в шапке карточки аватара. */
	void SetAvatarDisplayName(const FString& InName);

	/** Мгновенно расставить кружки по местам (вызывается при открытии). */
	void SnapLayout();

	/** Сколько длится обратный выезд целиком, секунды. */
	static float CloseTotalTime();

	static constexpr int32 ButtonCount = 5;
	static constexpr int32 SubItemCount = 3;
	static constexpr int32 Sub3MaxCount = 8;
	static constexpr int32 Sub4MaxCount = 6;
	static constexpr int32 Sub3ActionCount = 3;
	static constexpr float Sub3ActionButtonDiameter = 46.0f;
	static constexpr int32 MapButtonCount = 3;
	static constexpr int32 ConfirmButtonCount = 2; // 0 = O (Confirm), 1 = X (Cancel)
	static constexpr int32 ProgNodeCount = 9;
	static constexpr int32 ProgStatRowCount = 7;

	// Окно аватара слева от рельса (по видео 4548.mp4: имя в шапке, 7 строк статов и нижняя плашка Player Attributes).
	static constexpr float AvatarCardW = 540.0f;
	static constexpr float AvatarCardH = 540.0f;
	static constexpr float AvatarCardCenterX = -310.0f;
	static constexpr float AvatarCardCenterY = -145.0f;
	static constexpr float AvatarPointerW = 24.0f;
	static constexpr float AvatarPointerH = 44.0f;
	static constexpr float AvatarConfirmBarW = 468.0f;
	static constexpr float AvatarConfirmBarH = 74.0f;
	static constexpr float AvatarConfirmDiameter = 52.0f;
	static constexpr float AvatarConfirmCenterX = AvatarCardCenterX;
	static constexpr float AvatarConfirmCenterY = AvatarCardCenterY + AvatarCardH * 0.5f - 60.0f; // 65.0f
	static constexpr int32 AvatarStatRowCount = 7;

	// Меню прокачки по референсу Player Growth: белая панель, Attribute Matrix, карточка статов слева.
	static constexpr float ProgPanelW = 1040.0f;
	static constexpr float ProgPanelH = 800.0f;
	static constexpr float ProgGraphCenterX = 0.0f;
	static constexpr float ProgGraphCenterY = 10.0f;
	static constexpr float ProgGraphScaleX = 1.85f;
	static constexpr float ProgGraphScaleY = 1.0f;
	static constexpr float ProgCloseDiameter = 76.0f;
	static constexpr float ProgCloseCenterX = -430.0f;
	static constexpr float ProgCloseCenterY = 340.0f;
	static constexpr float ProgUpgradeW = 250.0f;
	static constexpr float ProgUpgradeH = 62.0f;
	static constexpr float ProgUpgradeCenterX = -220.0f;
	static constexpr float ProgUpgradeCenterY = 340.0f;
	static constexpr float ProgUpgradeAgiCenterX = 250.0f;
	static constexpr float ProgUpgradeAgiCenterY = 340.0f;
	static constexpr float ProgSpCenterX = 0.0f;
	static constexpr float ProgSpCenterY = 340.0f;
	static constexpr float ProgSpDiameter = 84.0f;

	// Карточка статов слева от Player Growth.
	static constexpr float ProgCardW = 380.0f;
	static constexpr float ProgCardH = 520.0f;
	static constexpr float ProgCardCenterX = -750.0f;
	static constexpr float ProgCardCenterY = 20.0f;
	static constexpr float ProgCardStatPitch = 42.0f;
	static constexpr float ProgReturnCenterY = 232.0f;

	// Окно Appraisal (предпросмотр предмета) по центру перед игроком.
	static constexpr float AppraisalPanelW = 980.0f;
	static constexpr float AppraisalPanelH = 780.0f;
	static constexpr float AppraisalConfirmDiameter = 84.0f;
	static constexpr float AppraisalConfirmCenterX = 0.0f;
	static constexpr float AppraisalConfirmCenterY = 320.0f;

	static FVector2D ProgNodeCenterCanvas(int32 NodeId);
	static FVector2D AvatarConfirmCenterCanvas() { return FVector2D(AvatarConfirmCenterX, AvatarConfirmCenterY); }
	static FVector2D ProgCloseCenterCanvas() { return FVector2D(ProgCloseCenterX, ProgCloseCenterY); }
	static FVector2D ProgUpgradeCenterCanvas() { return FVector2D(ProgUpgradeCenterX, ProgUpgradeCenterY); }
	static FVector2D ProgUpgradeAgiCenterCanvas() { return FVector2D(ProgUpgradeAgiCenterX, ProgUpgradeAgiCenterY); }
	static FVector2D ProgSpCenterCanvas() { return FVector2D(ProgSpCenterX, ProgSpCenterY); }
	static FVector2D AppraisalConfirmCenterCanvas() { return FVector2D(AppraisalConfirmCenterX, AppraisalConfirmCenterY); }

	// Геометрия из Unity-билдера (Assets/Editor/BuildVRMenu.cs): холст 760x780, круг 120,
	// ось рельса сдвинута на +60 от центра холста. Шаг увеличен 129 -> 150 по просьбе quizy:
	// между кольцами было 4 px — почти вплотную.
	// CanvasW=1860 вмещает рельс (+60), карточку подменю (+295) и диалог подтверждения (+680).
	static constexpr float ButtonSize = 120.0f;
	static constexpr float ButtonPitch = 150.0f;
	static constexpr float ButtonOffsetX = 60.0f;
	static constexpr float CanvasW = 2800.0f;
	static constexpr float CanvasH = 860.0f;

	// Карточка подменю из 3 строк стык в стык справа от верхней (выбранной) кнопки рельса:
	// вторая строка (индекс 1) — ровно напротив центра верхнего кружка (-300 px).
	static constexpr float SubItemWidth = 290.0f;
	static constexpr float SubItemHeight = 68.0f;
	static constexpr float SubItemGap = 0.0f;
	static constexpr float SubItemPitch = SubItemHeight + SubItemGap; // 68 px
	static constexpr float SubItemOffsetX = 295.0f;                   // левый край: 150 px (25 px от кольца), правый: 440 px
	static constexpr float SubItemTopY = -300.0f - SubItemPitch;      // -368 px (центр 2-й строки = -300 px)
	static constexpr float SubBadgeDiameter = 48.0f;
	static constexpr float SubBadgeOffsetFromLeft = 40.0f;
	static constexpr float SubPointerWidth = 18.0f;
	static constexpr float SubPointerHeight = 28.0f;

	// Подменю 3-го и 4-го уровней (каскад вправо как на видео 4548.mp4).
	static constexpr float Sub3Width = 340.0f;
	static constexpr float Sub3OffsetX = 640.0f;
	static constexpr float Sub4Width = 400.0f;
	static constexpr float Sub4OffsetX = 1040.0f;

	// Карта справа от кнопок левой карточки Map: 3 кнопки снизу.
	static constexpr float MapCardW = 560.0f;
	static constexpr float MapCardH = 600.0f;
	static constexpr float MapCardCenterX = -310.0f;
	static constexpr float MapCardCenterY = -125.0f;
	static constexpr float MapButtonW = 160.0f;
	static constexpr float MapButtonH = 46.0f;
	static constexpr float MapButtonY = 126.0f;

	// Красная гексагональная плашка («This feature is currently not implemented»).
	static constexpr float AlertBannerW = 960.0f;
	static constexpr float AlertBannerH = 320.0f;

	FVector2D Sub3CenterCanvas(int32 Index) const;
	FVector2D Sub3ActionCenterCanvas(int32 ActionIndex /* 0=Play, 1=Preview, 2=Delete */) const;
	FVector2D Sub4CenterCanvas(int32 Index) const;
	static FVector2D MapButtonCenterCanvas(int32 Index);

	// Диалог подтверждения выхода (SAO-стиль: белая шапка, серое полупрозрачное тело, кнопки O / X).
	// Центр холста — прямо перед игроком: меню на время диалога скрыто, окно висит по центру взгляда.
	static constexpr float DialogWidth = 700.0f;
	static constexpr float DialogHeight = 460.0f;
	static constexpr float DialogOffsetX = 0.0f;    // центр по горизонтали
	static constexpr float DialogOffsetY = 0.0f;    // центр по вертикали (уровень глаз)
	static constexpr float DialogButtonSize = 128.0f;
	static constexpr float DialogButtonOffsetX = 150.0f;
	static constexpr float DialogButtonOffsetY = 150.0f;

	static FVector2D ConfirmButtonCenterCanvas(int32 ConfirmIndex)
	{
		const float Sign = (ConfirmIndex == 0) ? -1.0f : 1.0f;
		return FVector2D(DialogOffsetX + Sign * DialogButtonOffsetX, DialogOffsetY + DialogButtonOffsetY);
	}

	static FVector2D SubItemCenterCanvas(int32 SubIndex)
	{
		return FVector2D(SubItemOffsetX, SubItemTopY + SubIndex * SubItemPitch);
	}

	// Кольцо вокруг кнопки. Зазор от диска 8 px, между соседними кольцами — 20 px воздуха
	// (было 4 px, кольца почти касались). В мировые сантиметры переводит WidgetScale.
	static constexpr float DiscRadiusPx = 50.0f;                    // 100 px диаметра
	static constexpr float RingInnerPx = DiscRadiusPx + 8.0f;       // 58 px
	static constexpr float RingOuterPx = (ButtonPitch - 20.0f) * 0.5f;  // 65 px

private:
	void BuildTree();
	UTexture2D* MakeDiscTexture(int32 Size);
	UTexture2D* MakeSubItemTexture(int32 Width, int32 Height);
	UTexture2D* MakeSubCardFrameTexture(int32 Width, int32 Height);
	UTexture2D* MakePointerTriangleTexture(int32 Width, int32 Height);
	UTexture2D* MakeSolidCircleTexture(int32 Size);
	UTexture2D* MakeConfirmDialogBgTexture(int32 Width, int32 Height);
	UTexture2D* MakeConfirmCircleButtonTexture(int32 Size, bool bCross);
	UTexture2D* LoadIconTexture(int32 ButtonIndex);
	UTexture2D* LoadSubBadgeIconTexture(int32 ButtonIndex, int32 SubIndex);
	static FText GetSubItemLabelText(int32 ButtonIndex, int32 SubIndex);
	void ApplySubMenuContentForButton(int32 ButtonIndex);
	void BuildAvatarCard();
	void BuildLeftPartyAndMapCards();
	void BuildCascadeSubMenus();
	void BuildAlertBanner();
	void BuildProgressionPanel();
	void BuildAppraisalPanel();
	void RefreshProgressionTexts();
	void RefreshAvatarTexts();
	void RefreshPartyTexts();

	/** Позиция кружка на рельсе: выбранный уезжает наверх, остальные сдвигаются. */
	int32 SlotIndexFor(int32 ButtonIndex) const;
	int32 HighlightIndex = INDEX_NONE;
	int32 SubHighlightIndex = INDEX_NONE;
	int32 HoverIndex = INDEX_NONE;
	int32 SubHoverIndex = INDEX_NONE;
	int32 Sub3HighlightIndex = INDEX_NONE;
	int32 Sub3HoverIndex = INDEX_NONE;
	int32 Sub3ActionRow = INDEX_NONE;
	int32 Sub3ActionHoverIndex = INDEX_NONE;
	int32 Sub4HighlightIndex = INDEX_NONE;
	int32 Sub4HoverIndex = INDEX_NONE;
	int32 MapBtnHoverIndex = INDEX_NONE;
	int32 DialogHoverIndex = INDEX_NONE;
	bool bAvatarConfirmHovered = false;
	int32 ProgHoverNodeId = INDEX_NONE;
	bool bProgHoverClose = false;
	bool bProgHoverUpgrade = false;
	bool bProgHoverUpgradeAgi = false;

	UPROPERTY(Transient) TObjectPtr<UTexture2D> DiscIdleTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> SubItemGlassTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> SubCardFrameTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> SubPointerTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> SubBadgeCircleTexture;
	UPROPERTY(Transient) TArray<TObjectPtr<UTexture2D>> IconTextures;
	UPROPERTY(Transient) TArray<TObjectPtr<UTexture2D>> SubBadgeIconTextures;

	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> ButtonDiscs;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> ButtonIcons;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> ButtonSlots;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> SubItemPanels;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> SubItemSlots;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> SubBadgeDiscs;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> SubBadgeDiscSlots;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> SubBadgeIcons;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> SubBadgeIconSlots;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> SubItemLabels;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> SubItemLabelSlots;
	UPROPERTY(Transient) TObjectPtr<UImage> SubCardFrameImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> SubCardFrameSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> SubPointerImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> SubPointerSlot;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> ConfirmDialogBgTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> ConfirmAcceptTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> ConfirmCancelTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> ConfirmDialogBgImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ConfirmDialogBgSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ConfirmTitleText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ConfirmTitleSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ConfirmBodyText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ConfirmBodySlot;
	UPROPERTY(Transient) TObjectPtr<UImage> ConfirmAcceptImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ConfirmAcceptSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> ConfirmCancelImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ConfirmCancelSlot;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanel> RootCanvas;

	// --- окно аватара ---
	UPROPERTY(Transient) TObjectPtr<UTexture2D> AvatarCardTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> AvatarPointerTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> AvatarConfirmBarTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> AvatarCardImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AvatarCardSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> AvatarPointerImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AvatarPointerSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AvatarNameText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AvatarNameSlot;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> AvatarStatLabels;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> AvatarStatValues;
	UPROPERTY(Transient) TObjectPtr<UImage> AvatarConfirmBarImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AvatarConfirmBarSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> AvatarConfirmDisc;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AvatarConfirmDiscSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> AvatarConfirmIcon;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AvatarConfirmIconSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AvatarConfirmLabel;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AvatarConfirmLabelSlot;

	// --- левые карточки Party и Map/Quests ---
	UPROPERTY(Transient) TObjectPtr<UTexture2D> PartyCardTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> PartyCardImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> PartyCardSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> PartyPointerImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> PartyPointerSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PartyTitleText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> PartyTitleSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PartyBodyText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> PartyBodySlot;

	UPROPERTY(Transient) TObjectPtr<UTexture2D> MapCardTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> MapRadarTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> MapMarkerTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> MapCardImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> MapCardSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> MapPointerImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> MapPointerSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MapTitleText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> MapTitleSlot;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanel> MapClipCanvas;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> MapClipSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> MapRadarImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> MapRadarSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> MapMarkerImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> MapMarkerSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> QuestHeadersText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> QuestHeadersSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> QuestEmptyText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> QuestEmptySlot;
	UPROPERTY(Transient) TArray<TObjectPtr<UTexture2D>> MapBtnGlyphTextures;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> MapBtnBgImages;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> MapBtnBgSlots;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> MapBtnIcons;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> MapBtnIconSlots;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> MapBtnLabels;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> MapBtnLabelSlots;

	// --- подменю 3-го и 4-го уровней + курсор ---
	UPROPERTY(Transient) TObjectPtr<UTexture2D> SubCursorTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> SubCursorImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> SubCursorSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> SubTailImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> SubTailSlot;

	UPROPERTY(Transient) TArray<TObjectPtr<UTexture2D>> Sub3FrameTextures;
	UPROPERTY(Transient) TObjectPtr<UImage> Sub3FrameImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> Sub3FrameSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> Sub3PointerImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> Sub3PointerSlot;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> Sub3Panels;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> Sub3Slots;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> Sub3BadgeDiscs;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> Sub3BadgeDiscSlots;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> Sub3BadgeIcons;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> Sub3BadgeIconSlots;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> Sub3Labels;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> Sub3LabelSlots;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> Sub3ActionPlayTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> Sub3ActionPreviewTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> Sub3ActionDeleteTexture;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> Sub3ActionBgs;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> Sub3ActionBgSlots;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> Sub3ActionIcons;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> Sub3ActionIconSlots;

	UPROPERTY(Transient) TArray<TObjectPtr<UTexture2D>> Sub4FrameTextures;
	UPROPERTY(Transient) TObjectPtr<UImage> Sub4FrameImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> Sub4FrameSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> Sub4PointerImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> Sub4PointerSlot;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> Sub4Panels;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> Sub4Slots;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> Sub4BadgeDiscs;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> Sub4BadgeDiscSlots;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> Sub4BadgeIcons;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> Sub4BadgeIconSlots;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> Sub4Labels;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> Sub4LabelSlots;

	// --- поле ввода (Create Party) и красная плашка Not Implemented ---
	UPROPERTY(Transient) TObjectPtr<UTexture2D> DialogInputBoxTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> DialogInputBoxImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> DialogInputBoxSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> DialogInputText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> DialogInputSlot;

	UPROPERTY(Transient) TObjectPtr<UTexture2D> AlertBannerTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> AlertBannerImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AlertBannerSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AlertBannerText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AlertBannerTextSlot;

	// --- меню прокачки Player Growth ---
	UPROPERTY(Transient) TObjectPtr<UTexture2D> ProgPanelTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> ProgPanelImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgPanelSlot;
	UPROPERTY(Transient) TObjectPtr<USaoProgGraphLayerWidget> ProgGraphLayer;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgGraphSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProgTitleText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgTitleSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProgStrengthText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgStrengthSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProgAgilityText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgAgilitySlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProgMatrixText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgMatrixSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> ProgCloseImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgCloseSlot;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> ProgUpgradeTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> ProgUpgradeImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgUpgradeSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProgUpgradeLabel;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgUpgradeLabelSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> ProgUpgradeAgiImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgUpgradeAgiSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProgUpgradeAgiLabel;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgUpgradeAgiLabelSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> ProgSpBadgeImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgSpBadgeSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProgSpText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgSpSlot;

	// Левая карточка Player Growth.
	UPROPERTY(Transient) TObjectPtr<UTexture2D> ProgCardTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> ProgCardImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgCardSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProgCardNameText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgCardNameSlot;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> ProgStatLabels;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> ProgStatLabelSlots;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> ProgStatValues;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> ProgStatValueSlots;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> ProgReturnTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> ProgReturnImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgReturnSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProgReturnLabel;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgReturnLabelSlot;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> ProgNoPointTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> ProgNoPointImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgNoPointSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProgNoPointMark;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgNoPointMarkSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProgHintTitleText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgHintTitleSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ProgHintBodyText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> ProgHintBodySlot;
	UPROPERTY(Transient) TArray<TObjectPtr<UImage>> ProgNodeIcons;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> ProgNodeIconSlots;

	// --- окно Appraisal ---
	UPROPERTY(Transient) TObjectPtr<UTexture2D> AppraisalPanelTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> AppraisalPanelImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalPanelSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AppraisalTitleText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalTitleSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> AppraisalIconDisc;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalIconDiscSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> AppraisalIconImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalIconSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AppraisalNameText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalNameSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AppraisalSubtitleText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalSubtitleSlot;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> AppraisalCol1Texts;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> AppraisalCol1Slots;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> AppraisalCol2Texts;
	UPROPERTY(Transient) TArray<TObjectPtr<UCanvasPanelSlot>> AppraisalCol2Slots;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AppraisalDescText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalDescSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AppraisalSellText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalSellSlot;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AppraisalSkinText;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalSkinSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> AppraisalModelImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalModelSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> AppraisalConfirmImage;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalConfirmSlot;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> AppraisalConfirmTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> AppraisalDividerTexture;
	UPROPERTY(Transient) TObjectPtr<UImage> AppraisalHeaderDivider;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalHeaderDividerSlot;
	UPROPERTY(Transient) TObjectPtr<UImage> AppraisalNameDivider;
	UPROPERTY(Transient) TObjectPtr<UCanvasPanelSlot> AppraisalNameDividerSlot;
	UPROPERTY(Transient) TObjectPtr<UTexture> AppraisalModelTexture;

	FSaoProgressionViewModel ProgModel;
	int32 ProgSelectedNode = INDEX_NONE;
	int32 ProgPressedNode = INDEX_NONE;
	float ProgAlpha = 0.0f;
	float ProgTime = 0.0f;
	float ProgUpgradeFlash = 0.0f;
	float AvatarCardAlpha = 0.0f;
	bool bProgressionOpen = false;
	bool bAppraisalOpen = false;
	float AppraisalAlpha = 0.0f;
	FSaoAppraisalView AppraisalView;
	FString AvatarDisplayName = TEXT("quizy");

	float MenuTime = 0.0f;
	float SubMenuTime = 0.0f;
	float DialogTime = 0.0f;
	/** Общая видимость меню: гаснет, пока открыт диалог подтверждения выхода. */
	float MenuAlpha = 1.0f;
	ESaoMenuDialogMode DialogMode = ESaoMenuDialogMode::None;
	FString DialogPartyName;
	bool bInParty = false;
	FString PartyName;
	bool bMapShowQuests = false;
	float MapZoom = 1.0f;
	FVector2D MapPlayerNorm = FVector2D::ZeroVector;
	float MapPlayerYawDeg = 0.0f;
	float LeftCardAlpha = 0.0f;
	float PlaytimeSeconds = 0.0f;

	int32 Sub3Count = 0;
	int32 Sub3ParentSub2 = 0;
	float Sub3Time = 0.0f;
	bool bSub3Pressed[Sub3MaxCount] = { false };
	float Sub3PressAlpha[Sub3MaxCount] = { 0.0f };
	float Sub3ActionHoverAlpha[Sub3ActionCount] = { 0.0f, 0.0f, 0.0f };

	int32 Sub4Count = 0;
	int32 Sub4ParentSub3 = 0;
	float Sub4Time = 0.0f;
	bool bSub4Pressed[Sub4MaxCount] = { false };
	float Sub4PressAlpha[Sub4MaxCount] = { 0.0f };

	bool bMapBtnPressed[MapButtonCount] = { false, false, false };
	float MapBtnAlpha[MapButtonCount] = { 0.0f, 0.0f, 0.0f };

	float AlertDuration = 0.0f;
	float AlertElapsed = 0.0f;
	float AlertAlpha = 0.0f;
	bool bAlertVisible = false;

	bool bConfirmDialogOpen = false;
	float CloseAlpha = 1.0f;
	float CloseTime = 0.0f;
	bool bClosing = false;
	float HoldY[ButtonCount] = { -300.f, -150.f, 0.f, 150.f, 300.f };
	float PressAlpha[ButtonCount] = { 0.f, 0.f, 0.f, 0.f, 0.f };
	/** 1 — кнопка выбрана/нейтральна, kUnselectedAlpha — остальные при выбранной. */
	float DimAlpha[ButtonCount] = { 1.f, 1.f, 1.f, 1.f, 1.f };
	bool bPressed[ButtonCount] = { false, false, false, false, false };
	float SubPressAlpha[SubItemCount] = { 0.f, 0.f, 0.f };
	bool bSubPressed[SubItemCount] = { false, false, false };
	bool bTreeBuilt = false;
};