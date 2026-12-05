// Copyright Epic Games, Inc. All Rights Reserved.

#include "Menu/SaoVRMenuActor.h"

#include "Audio/SaoAudioSubsystem.h"

#include "Components/AudioComponent.h"
#include "Components/WidgetComponent.h"
#include "DrawDebugHelpers.h"
#include "Effects/SaoPostProcessComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/ForceFeedbackEffect.h"
#include "HAL/IConsoleManager.h"
#include "Haptics/HapticFeedbackEffect_Buffer.h"
#include "GameFramework/PlayerController.h"
#include "Health/HealthComponent.h"
#include "HUD/SaoHealthHudComponent.h"
#include "Inventory/SaoInventoryAbsorbEffect.h"
#include "Inventory/SaoInventoryComponent.h"
#include "Inventory/SaoInventoryTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Menu/SaoMenuAudio.h"
#include "Menu/SaoItemPreviewActor.h"
#include "Menu/SaoMenuWidget.h"
#include "Mirror/SaoMirrorActor.h"
#include "Misc/ConfigCacheIni.h"
#include "Net/SaoNet.h"
#include "Progression/SaoProgressionSubsystem.h"
#include "Skills/SaoScabbardActor.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoWeaponActor.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWaveProcedural.h"
#include "TimerManager.h"
#include "VRPlayerPawn.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoMenu, Log, All);

namespace
{
	constexpr float kMenuSFXVolume = 0.8f;
	constexpr float kClickSFXVolume = 0.7f;

	// Слоты после диалога Logout: окно аватара, меню прокачки, кнопки карты, 3/4 уровни подменю.
	constexpr int32 SlotAvatarConfirm = USaoMenuWidget::ButtonCount + USaoMenuWidget::SubItemCount + USaoMenuWidget::ConfirmButtonCount; // 10
	constexpr int32 SlotProgClose = SlotAvatarConfirm + 1;      // 11
	constexpr int32 SlotProgUpgrade = SlotAvatarConfirm + 2;    // 12
	constexpr int32 SlotProgNodeFirst = SlotAvatarConfirm + 3;  // 13..21
	constexpr int32 SlotMapFirst = SlotProgNodeFirst + USaoMenuWidget::ProgNodeCount; // 22..24
	constexpr int32 SlotSub3First = SlotMapFirst + USaoMenuWidget::MapButtonCount;   // 25..32
	constexpr int32 SlotSub4First = SlotSub3First + USaoMenuWidget::Sub3MaxCount;    // 33..38
	constexpr int32 SlotSub3ActionPlay = SlotSub4First + USaoMenuWidget::Sub4MaxCount; // 39
	constexpr int32 SlotSub3ActionPreview = SlotSub3ActionPlay + 1;                  // 40
	constexpr int32 SlotSub3ActionDelete = SlotSub3ActionPlay + 2;                   // 41
	constexpr int32 SlotAppraisalConfirm = SlotSub3ActionDelete + 1;                 // 42
	constexpr int32 SlotProgUpgradeAgi = SlotAppraisalConfirm + 1;                   // 43

	bool IsProgNodeSlot(int32 SlotIndex)
	{
		return SlotIndex >= SlotProgNodeFirst && SlotIndex < SlotProgNodeFirst + USaoMenuWidget::ProgNodeCount;
	}

	bool IsMapSlot(int32 SlotIndex)
	{
		return SlotIndex >= SlotMapFirst && SlotIndex < SlotMapFirst + USaoMenuWidget::MapButtonCount;
	}

	bool IsSub3Slot(int32 SlotIndex)
	{
		return SlotIndex >= SlotSub3First && SlotIndex < SlotSub3First + USaoMenuWidget::Sub3MaxCount;
	}

	bool IsSub4Slot(int32 SlotIndex)
	{
		return SlotIndex >= SlotSub4First && SlotIndex < SlotSub4First + USaoMenuWidget::Sub4MaxCount;
	}

	bool IsSub3ActionSlot(int32 SlotIndex)
	{
		return SlotIndex >= SlotSub3ActionPlay && SlotIndex <= SlotSub3ActionDelete;
	}

	UTexture2D* LoadPackIcon(const TCHAR* Name)
	{
		if (!Name)
		{
			return nullptr;
		}
		const FString Path = FString::Printf(TEXT("/Game/Menu/Textures/T_Pack_%s.T_Pack_%s"), Name, Name);
		return LoadObject<UTexture2D>(nullptr, *Path);
	}
}

ASaoVRMenuActor::ASaoVRMenuActor()
{
	PrimaryActorTick.bCanEverTick = true;

	WidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("MenuWidgetComponent"));
	SetRootComponent(WidgetComponent);
	WidgetComponent->SetWidgetSpace(EWidgetSpace::World);
	WidgetComponent->SetDrawSize(FVector2D(USaoMenuWidget::CanvasW, USaoMenuWidget::CanvasH));
	WidgetComponent->SetPivot(FVector2D(0.5f, 0.5f));
	WidgetComponent->SetTwoSided(true);
	WidgetComponent->SetBlendMode(EWidgetBlendMode::Transparent);
	WidgetComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WidgetComponent->SetGenerateOverlapEvents(false);
	WidgetComponent->SetVisibility(false);
}

void ASaoVRMenuActor::BeginPlay()
{
	Super::BeginPlay();

	OpenSound = LoadSound(TEXT("/Game/Menu/Sounds/SAO_MenuOpen.SAO_MenuOpen"));
	ClickSound = LoadSound(TEXT("/Game/Menu/Sounds/SAO_MenuClick.SAO_MenuClick"));

	// Звуки из видео-референса 4548.mp4 (загрузка напрямую из WAV через SaoMenuAudio).
	ErrorSoundPath = SaoMenuAudio::ContentWavPath(TEXT("Menu/Sounds/SAO_MenuError.wav"));
	ItemSpawnSoundPath = SaoMenuAudio::ContentWavPath(TEXT("Menu/Sounds/SAO_ItemSpawn.wav"));
	DialogOpenSoundPath = SaoMenuAudio::ContentWavPath(TEXT("Menu/Sounds/SAO_DialogOpen.wav"));
	DialogConfirmSoundPath = SaoMenuAudio::ContentWavPath(TEXT("Menu/Sounds/SAO_DialogConfirm.wav"));
	SaoMenuAudio::FSaoPcm DummyPcm;
	SaoMenuAudio::LoadWav(ErrorSoundPath, DummyPcm);
	SaoMenuAudio::LoadWav(ItemSpawnSoundPath, DummyPcm);
	SaoMenuAudio::LoadWav(DialogOpenSoundPath, DummyPcm);
	SaoMenuAudio::LoadWav(DialogConfirmSoundPath, DummyPcm);

	BuildHapticEffect();
	EnsureInventoryBound();

	if (WidgetComponent)
	{
		WidgetComponent->SetRelativeScale3D(FVector(WidgetScale));
		WidgetComponent->SetWidgetClass(USaoMenuWidget::StaticClass());
		WidgetComponent->InitWidget();
		MenuWidget = Cast<USaoMenuWidget>(WidgetComponent->GetUserWidgetObject());
		WidgetComponent->SetVisibility(false);
	}

	UE_LOG(LogSaoMenu, Log, TEXT("SaoVRMenuActor ready (widget=%s open=%s click=%s)"),
		MenuWidget ? TEXT("ok") : TEXT("missing"),
		OpenSound ? TEXT("ok") : TEXT("missing"),
		ClickSound ? TEXT("ok") : TEXT("missing"));
}

void ASaoVRMenuActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTimer);
	}
	Super::EndPlay(EndPlayReason);
}

USoundBase* ASaoVRMenuActor::LoadSound(const TCHAR* Path)
{
	return Path ? LoadObject<USoundBase>(nullptr, Path) : nullptr;
}

void ASaoVRMenuActor::PlaySoundIfAny(USoundBase* Sound, float Volume)
{
	if (Sound)
	{
		const float EffVol = FMath::Clamp(Volume * SfxVolumeScale, 0.0f, 1.5f);
		if (EffVol > 0.001f)
		{
			UGameplayStatics::PlaySoundAtLocation(this, Sound, GetActorLocation(), EffVol);
		}
	}
}

void ASaoVRMenuActor::PlayMenuWav(const FString& AbsPath, float BaseVolume)
{
	if (AbsPath.IsEmpty() || SfxVolumeScale <= 0.001f)
	{
		return;
	}
	if (USoundWaveProcedural* Wave = SaoMenuAudio::CreateWave(this, AbsPath))
	{
		LastDynamicWave = Wave;
		PlaySoundIfAny(Wave, BaseVolume);
	}
}

void ASaoVRMenuActor::OpenMenu(const FTransform& EyeTransform, const FString& TriggerName)
{
	const FVector EyeLocation = EyeTransform.GetLocation();
	const FVector Forward = EyeTransform.GetRotation().GetForwardVector();

	const FVector MenuLocation = EyeLocation + Forward * OpenDistanceCm + FVector(0.0f, 0.0f, EyeOffsetCm);
	ApplyOpen(MenuLocation, EyeLocation, TriggerName);
}

void ASaoVRMenuActor::OpenMenuAt(const FVector& SwipeStart, const FTransform& EyeTransform,
	const FString& TriggerName)
{
	const FVector EyeLocation = EyeTransform.GetLocation();

	// Панель встаёт ровно туда, где игрок начал свайп. Если точка почти под/над
	// глазами (горизонталь ~0), берём направление взгляда: иначе разворот панели
	// станет неопределённым. Дистанция зажата в [Min, Max] — это только страховка
	// от свайпа у самого лица, правильная точка остаётся правильной.
	FVector Flat = SwipeStart - EyeLocation;
	Flat.Z = 0.0f;
	float FlatDistance = Flat.Size();
	FVector Direction = FlatDistance > KINDA_SMALL_NUMBER
		? Flat / FlatDistance
		: EyeTransform.GetRotation().GetForwardVector();
	Direction.Z = 0.0f;
	Direction.Normalize();

	FlatDistance = FMath::Clamp(FlatDistance, MinSwipeOpenDistanceCm, MaxSwipeOpenDistanceCm);
	FVector MenuLocation = EyeLocation + Direction * FlatDistance;
	MenuLocation.Z = SwipeStart.Z;

	ApplyOpen(MenuLocation, EyeLocation, TriggerName);
}

void ASaoVRMenuActor::SetPlayerEyeLocation(const FVector& EyeLocation)
{
	if (!bMenuVisible || bClosing)
	{
		return;
	}
	LastEyeLocation = EyeLocation;
	bHasEyeLocation = true;
	UpdateDistanceClose();
}

void ASaoVRMenuActor::UpdateDistanceClose()
{
	if (!bMenuVisible || bClosing || !bHasEyeLocation)
	{
		return;
	}

	const float Distance = FVector::Dist2D(LastEyeLocation, GetActorLocation()) + DebugExtraDistanceCm;
	const float Limit = OpenEyeDistanceCm + CloseDistanceCm;
	if (Distance > Limit)
	{
		UE_LOG(LogSaoMenu, Log,
			TEXT("menu: player walked away (%.0f cm > %.0f cm at open + %.0f) — closing"),
			Distance, OpenEyeDistanceCm, CloseDistanceCm);
		CloseMenu(TEXT("player walked away"));
	}
}

void ASaoVRMenuActor::ApplyOpen(const FVector& MenuLocation, const FVector& EyeLocation,
	const FString& TriggerName)
{
	FRotator Facing = (EyeLocation - MenuLocation).Rotation();
	Facing.Pitch = 0.0f;
	Facing.Roll = 0.0f;

	SetActorLocationAndRotation(MenuLocation, Facing);

	bMenuVisible = true;
	bClosing = false;
	MenuTime = 0.0f;
	CloseTime = 0.0f;
	PressedIndex = INDEX_NONE;
	// Каждое открытие начинается без янтаря: он загорится на первом нажатии.
	HighlightIndex = INDEX_NONE;
	SubHighlightIndex = INDEX_NONE;
	Sub3HighlightIndex = INDEX_NONE;
	Sub3ActionRow = INDEX_NONE;
	Sub4HighlightIndex = INDEX_NONE;
	bSub3Open = false;
	bSub4Open = false;
	EnsureInventoryBound();
	HoverIndex = INDEX_NONE;
	SubHoverIndex = INDEX_NONE;
	HoverSlot = INDEX_NONE;
	bConfirmDialogOpen = false;
	bProgressionOpen = false;
	bAppraisalOpen = false;
	ProgSelectedNode = INDEX_NONE;

	OpenEyeDistanceCm = FVector::Dist2D(EyeLocation, MenuLocation);
	LastEyeLocation = EyeLocation;
	bHasEyeLocation = true;
	DebugExtraDistanceCm = 0.0f;

	if (WidgetComponent)
	{
		WidgetComponent->SetVisibility(true);
	}
	if (MenuWidget)
	{
		MenuWidget->SetCloseAlpha(1.0f);
		MenuWidget->SetMenuTime(0.0f);
		// Кружки стартуют со своих слотов: при открытии единственное движение — выезд.
		MenuWidget->SnapLayout();
		for (int32 i = 0; i < USaoMenuWidget::ButtonCount; ++i)
		{
			MenuWidget->SetButtonPressed(i, false);
		}
		for (int32 j = 0; j < USaoMenuWidget::SubItemCount; ++j)
		{
			MenuWidget->SetSubItemPressed(j, false);
		}
		RefreshProgression();
		RefreshAvatarIdentity();
		MenuWidget->SetPartyState(bInParty, TEXT("Party"));
		MenuWidget->SetMapQuestMode(bMapShowQuests);
		MenuWidget->SetMapZoom(MapZoom);
		UpdateMapPlayerPose();
	}

	PlaySoundIfAny(OpenSound, kMenuSFXVolume);
	UE_LOG(LogSaoMenu, Log, TEXT("Menu opened (%s) at (%.0f %.0f %.0f), %.0f cm from eyes"),
		*TriggerName, MenuLocation.X, MenuLocation.Y, MenuLocation.Z, OpenEyeDistanceCm);
}

void ASaoVRMenuActor::CloseMenu(const FString& TriggerName)
{
	if (!bMenuVisible || bClosing)
	{
		return;
	}
	bClosing = true;
	CloseTime = 0.0f;
	bProgressionOpen = false;
	CloseAppraisal(false);
	bSub3Open = false;
	bSub4Open = false;
	HoverIndex = INDEX_NONE;
	SubHoverIndex = INDEX_NONE;
	HoverSlot = INDEX_NONE;
	ApplyHoverSlotToWidget(INDEX_NONE);
	if (MenuWidget)
	{
		MenuWidget->HideAlertBanner();
	}
	SetPressedIndex(INDEX_NONE);
	if (MenuWidget)
	{
		// Обратный выезд: тот же ритм, что у открытия, но наоборот.
		MenuWidget->BeginClose();
	}
	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfx(ESaoSound::MenuClose, 0.75f, 0.03f);
	}
	UE_LOG(LogSaoMenu, Log, TEXT("Menu closing (%s)"), *TriggerName);
}

void ASaoVRMenuActor::SetFingertips(const TArray<FVector>& InTips)
{
	// Старый путь без руки: сохраняем поведение один в один (вибрация в HapticHand),
	// чтобы отладка и внешние вызовы не сломались после перехода на кончики по рукам.
	Fingertips = InTips;
}

void ASaoVRMenuActor::SetFingertipsForHand(EControllerHand Hand, const TArray<FVector>& InTips)
{
	// Левая и правая кисть живут отдельно: кончик помнит, чем он нажат,
	// и вибрация уходит ровно в эту руку (раньше список был общий).
	TArray<FVector>& HandTips = (Hand == EControllerHand::Left) ? LeftHandTips : RightHandTips;
	HandTips = InTips;

	// Пешка кормит меню только по рукам. Если старый список остался от отладки,
	// он бы добавил лишний кончик и мог отобрать нажатие у настоящей руки —
	// чистим его на первом же вызове нового пути.
	Fingertips.Reset();
}

FVector ASaoVRMenuActor::CanvasToLocal(float CanvasX, float CanvasY) const
{
	// Корнем меню служит сам WidgetComponent, поэтому SetRelativeScale3D(WidgetScale)
	// задаёт масштаб АКТОРА. Значит локальные координаты надо передавать в пикселях канвы:
	// пиксель -> см уже делает масштаб актора, второй раз умножать нельзя.
	// Плоскость мирового виджета — локальные YZ (нормаль +X смотрит на игрока):
	//   +X канвы (вправо) -> -Y,  +Y канвы (вниз) -> -Z.
	return FVector(0.0f, -CanvasX, -CanvasY);
}

FVector ASaoVRMenuActor::GetButtonWorldCenter(int32 Index) const
{
	const float CanvasX = USaoMenuWidget::ButtonOffsetX;
	const float CanvasY = (Index - 2) * USaoMenuWidget::ButtonPitch;
	return GetTransform().TransformPosition(CanvasToLocal(CanvasX, CanvasY));
}

float ASaoVRMenuActor::GetPanelWallPushCm(const FVector& PointWorld) const
{
	if (!bMenuVisible || bClosing)
	{
		return 0.0f;
	}

	const FTransform Panel = GetActorTransform();
	const float Scale = FMath::Max(Panel.GetScale3D().X, KINDA_SMALL_NUMBER);
	const FVector Local = Panel.InverseTransformPosition(PointWorld); // пиксели канвы
	const float CanvasX = -Local.Y;
	const float CanvasY = -Local.Z;

	bool bSolid = false;
	if (bProgressionOpen)
	{
		// Меню прокачки — единая твёрдая панель.
		bSolid = (FMath::Abs(CanvasX) <= USaoMenuWidget::ProgPanelW * 0.5f + 10.0f) &&
			(FMath::Abs(CanvasY) <= USaoMenuWidget::ProgPanelH * 0.5f + 10.0f);
	}
	else if (bConfirmDialogOpen && HighlightIndex != INDEX_NONE)
	{
		const float DialogHalfW = USaoMenuWidget::DialogWidth * 0.5f + 20.0f;
		const float DialogHalfH = USaoMenuWidget::DialogHeight * 0.5f + 20.0f;
		bSolid = (FMath::Abs(CanvasX - USaoMenuWidget::DialogOffsetX) <= DialogHalfW) &&
			(FMath::Abs(CanvasY - USaoMenuWidget::DialogOffsetY) <= DialogHalfH);
	}
	else
	{
		const float HalfW = USaoMenuWidget::ButtonSize * 0.5f + 20.0f;
		const float HalfH = 2.0f * USaoMenuWidget::ButtonPitch + USaoMenuWidget::ButtonSize * 0.5f + 20.0f;
		bSolid = (FMath::Abs(CanvasX - USaoMenuWidget::ButtonOffsetX) <= HalfW) &&
			(FMath::Abs(CanvasY) <= HalfH);

		if (!bSolid && HighlightIndex != INDEX_NONE)
		{
			const float SubHalfW = USaoMenuWidget::SubItemWidth * 0.5f + 20.0f;
			const float SubTop = USaoMenuWidget::SubItemTopY - USaoMenuWidget::SubItemHeight * 0.5f - 20.0f;
			const float SubBottom = USaoMenuWidget::SubItemTopY +
				(USaoMenuWidget::SubItemCount - 1) * USaoMenuWidget::SubItemPitch +
				USaoMenuWidget::SubItemHeight * 0.5f + 20.0f;
			bSolid = (FMath::Abs(CanvasX - USaoMenuWidget::SubItemOffsetX) <= SubHalfW) &&
				(CanvasY >= SubTop && CanvasY <= SubBottom);
		}

		if (!bSolid && bSub3Open && MenuWidget)
		{
			const int32 N3 = GetActiveSub3Count();
			if (N3 > 0)
			{
				const float TopY = MenuWidget->Sub3CenterCanvas(0).Y - USaoMenuWidget::SubItemHeight * 0.5f - 15.0f;
				const float BotY = MenuWidget->Sub3CenterCanvas(N3 - 1).Y + USaoMenuWidget::SubItemHeight * 0.5f + 15.0f;
				bSolid = (FMath::Abs(CanvasX - USaoMenuWidget::Sub3OffsetX) <= USaoMenuWidget::Sub3Width * 0.5f + 15.0f) &&
					(CanvasY >= TopY && CanvasY <= BotY);
			}
		}

		if (!bSolid && bSub4Open && MenuWidget)
		{
			const int32 N4 = GetActiveSub4Count();
			if (N4 > 0)
			{
				const float TopY = MenuWidget->Sub4CenterCanvas(0).Y - USaoMenuWidget::SubItemHeight * 0.5f - 15.0f;
				const float BotY = MenuWidget->Sub4CenterCanvas(N4 - 1).Y + USaoMenuWidget::SubItemHeight * 0.5f + 15.0f;
				bSolid = (FMath::Abs(CanvasX - USaoMenuWidget::Sub4OffsetX) <= USaoMenuWidget::Sub4Width * 0.5f + 15.0f) &&
					(CanvasY >= TopY && CanvasY <= BotY);
			}
		}

		if (!bSolid && HighlightIndex == 0)
		{
			// Окно аватара и кнопка SKILL TREE под ним тоже твёрдые.
			bSolid = (FMath::Abs(CanvasX - USaoMenuWidget::AvatarCardCenterX) <= USaoMenuWidget::AvatarCardW * 0.5f + 10.0f) &&
				(FMath::Abs(CanvasY - USaoMenuWidget::AvatarCardCenterY) <= USaoMenuWidget::AvatarCardH * 0.5f + 10.0f);
			if (!bSolid)
			{
				const FVector2D Confirm = USaoMenuWidget::AvatarConfirmCenterCanvas();
				bSolid = (FMath::Abs(CanvasX - Confirm.X) <= USaoMenuWidget::AvatarConfirmBarW * 0.5f + 10.0f) &&
					(FMath::Abs(CanvasY - Confirm.Y) <= USaoMenuWidget::AvatarConfirmBarH * 0.5f + 10.0f);
			}
		}
		else if (!bSolid && HighlightIndex == 1)
		{
			bSolid = (FMath::Abs(CanvasX - USaoMenuWidget::AvatarCardCenterX) <= 290.0f) &&
				(FMath::Abs(CanvasY - (-205.0f)) <= 230.0f);
		}
		else if (!bSolid && HighlightIndex == 3)
		{
			bSolid = (FMath::Abs(CanvasX - USaoMenuWidget::MapCardCenterX) <= USaoMenuWidget::MapCardW * 0.5f + 10.0f) &&
				(FMath::Abs(CanvasY - USaoMenuWidget::MapCardCenterY) <= USaoMenuWidget::MapCardH * 0.5f + 10.0f);
		}
	}

	if (!bSolid)
	{
		return 0.0f;
	}

	// Локальный X — расстояние от плоскости панели в пикселях, игрок на +X.
	const float WallPx = PanelWallCm / Scale;
	if (Local.X >= WallPx)
	{
		return 0.0f;
	}
	return (WallPx - Local.X) * Scale;
}

void ASaoVRMenuActor::SaoMenuDebugGeo()
{
	bDebugGeo = !bDebugGeo;
	UE_LOG(LogSaoMenu, Log, TEXT("Debug geometry %s"), bDebugGeo ? TEXT("ON") : TEXT("OFF"));
}

void ASaoVRMenuActor::DrawDebugGeometry() const
{
#if ENABLE_DRAW_DEBUG
	// Зелёные — принятая раскладка (канва +X -> -Y), красные — зеркальная (+X -> +Y).
	// Если на скриншоте зелёные шары сидят на кружках, мапинг верный.
	for (int32 i = 0; i < USaoMenuWidget::ButtonCount; ++i)
	{
		const float CanvasY = (i - 2) * USaoMenuWidget::ButtonPitch;
		const FVector Green = CanvasToLocal(USaoMenuWidget::ButtonOffsetX, CanvasY);
		const FVector Red = CanvasToLocal(-USaoMenuWidget::ButtonOffsetX, CanvasY);
		DrawDebugSphere(GetWorld(), GetTransform().TransformPosition(Green), 3.0f, 12,
			FColor::Green, false, 0.0f, 0, 1.5f);
		DrawDebugSphere(GetWorld(), GetTransform().TransformPosition(Red), 3.0f, 12,
			FColor::Red, false, 0.0f, 0, 1.5f);
	}
#endif
}

void ASaoVRMenuActor::SetPressedIndex(int32 NewIndex, EControllerHand Hand)
{
	if (PressedIndex == NewIndex)
	{
		return;
	}

	const int32 SubFirst = USaoMenuWidget::ButtonCount;
	const int32 SubLast = SubFirst + USaoMenuWidget::SubItemCount - 1;
	const int32 DialogFirst = SubFirst + USaoMenuWidget::SubItemCount;
	const int32 DialogLast = DialogFirst + USaoMenuWidget::ConfirmButtonCount - 1;

	// Гейты по открытому слою: пока открыт диалог или меню прокачки, скрытые
	// элементы не должны принимать ни тач, ни упор.
	if (bProgressionOpen)
	{
		const bool bAllowed = NewIndex == INDEX_NONE || NewIndex == SlotProgClose ||
			NewIndex == SlotProgUpgrade || NewIndex == SlotProgUpgradeAgi || IsProgNodeSlot(NewIndex);
		if (!bAllowed)
		{
			return;
		}
	}
	else if (bAppraisalOpen)
	{
		const bool bAllowed = NewIndex == INDEX_NONE || NewIndex == SlotAppraisalConfirm;
		if (!bAllowed)
		{
			return;
		}
	}
	else if (bConfirmDialogOpen)
	{
		const bool bAllowed = NewIndex == INDEX_NONE ||
			(NewIndex >= DialogFirst && NewIndex <= DialogLast);
		if (!bAllowed)
		{
			return;
		}
	}
	else if (NewIndex >= SlotAvatarConfirm)
	{
		// Разделяем слоты уровней: AvatarConfirm, Prog, MapButtons, Sub3, Sub4.
		bool bAllowedExtra = false;
		if (NewIndex == SlotAvatarConfirm && HighlightIndex == 0)
		{
			bAllowedExtra = true;
		}
		else if (IsMapSlot(NewIndex) && HighlightIndex == 3 && !bMapShowQuests)
		{
			bAllowedExtra = true;
		}
		else if (IsSub3Slot(NewIndex) && bSub3Open)
		{
			bAllowedExtra = (NewIndex - SlotSub3First) < GetActiveSub3Count();
		}
		else if (IsSub3ActionSlot(NewIndex) && bSub3Open && IsItemActionListActive() && Sub3ActionRow != INDEX_NONE)
		{
			bAllowedExtra = true;
		}
		else if (IsSub4Slot(NewIndex) && bSub4Open)
		{
			bAllowedExtra = (NewIndex - SlotSub4First) < GetActiveSub4Count();
		}
		if (!bAllowedExtra)
		{
			return;
		}
	}

	PressedIndex = NewIndex;
	if (NewIndex == INDEX_NONE)
	{
		RefreshHighlight();
		return;
	}

	const TCHAR* HandName = (Hand == EControllerHand::Left) ? TEXT("left") : TEXT("right");
	if (NewIndex < USaoMenuWidget::ButtonCount)
	{
		// Янтарь остаётся на нажатом кружке, пока не нажмут другой (quizy):
		// отпускание пальца цвет НЕ гасит — гасит только новое нажатие.
		if (HighlightIndex != NewIndex)
		{
			SubHighlightIndex = INDEX_NONE;
			Sub3HighlightIndex = INDEX_NONE;
			Sub3ActionRow = INDEX_NONE;
			Sub4HighlightIndex = INDEX_NONE;
			bSub3Open = false;
			bSub4Open = false;
			bConfirmDialogOpen = false;
			if (MenuWidget)
			{
				MenuWidget->SetDialogMode(ESaoMenuDialogMode::None);
				MenuWidget->HideAlertBanner();
			}
		}
		HighlightIndex = NewIndex;
		PlaySoundIfAny(ClickSound, kClickSFXVolume);
		PlayPressHaptic(Hand);
		UE_LOG(LogSaoMenu, Log, TEXT("Finger press on button %d (%s hand)"), NewIndex + 1, HandName);
	}
	else if (NewIndex <= SubLast)
	{
		const int32 SubIdx = NewIndex - SubFirst;
		SubHighlightIndex = SubIdx;
		Sub3HighlightIndex = INDEX_NONE;
		Sub3ActionRow = INDEX_NONE;
		Sub4HighlightIndex = INDEX_NONE;
		bSub4Open = false;
		if (MenuWidget)
		{
			MenuWidget->HideAlertBanner();
		}

		// Действия 2-го уровня по разделам из видео 4548.mp4:
		if (HighlightIndex == 0) // Avatar
		{
			if (SubIdx == 0 || SubIdx == 1) // Equipment или Items -> уровень 3
			{
				bSub3Open = true;
				PlaySoundIfAny(ClickSound, kClickSFXVolume);
			}
			else // Skills -> красная плашка Not Implemented (4548.mp4 t=64.95s)
			{
				bSub3Open = false;
				ShowNotImplementedAlert();
			}
		}
		else if (HighlightIndex == 1) // Social
		{
			if (SubIdx == 0) // Party -> уровень 3
			{
				bSub3Open = true;
				PlaySoundIfAny(ClickSound, kClickSFXVolume);
			}
			else // Friends / Guild -> красная плашка
			{
				bSub3Open = false;
				ShowNotImplementedAlert();
			}
		}
		else if (HighlightIndex == 2) // Chat -> красная плашка на всех строках
		{
			bSub3Open = false;
			ShowNotImplementedAlert();
		}
		else if (HighlightIndex == 3) // Map
		{
			bSub3Open = false;
			if (SubIdx == 0) // Quests
			{
				bMapShowQuests = true;
				PlaySoundIfAny(ClickSound, kClickSFXVolume);
			}
			else if (SubIdx == 1) // Field Map
			{
				bMapShowQuests = false;
				PlaySoundIfAny(ClickSound, kClickSFXVolume);
			}
			else // Dungeon Map -> красная плашка
			{
				ShowNotImplementedAlert();
			}
		}
		else if (HighlightIndex == 4) // Settings
		{
			if (SubIdx == 0) // Options -> уровень 3
			{
				bSub3Open = true;
				PlaySoundIfAny(ClickSound, kClickSFXVolume);
			}
			else if (SubIdx == 1) // Help -> красная плашка
			{
				bSub3Open = false;
				ShowNotImplementedAlert();
			}
			else if (SubIdx == 2) // Log Out (Save) -> диалог Logout
			{
				bSub3Open = false;
				bConfirmDialogOpen = true;
				if (MenuWidget)
				{
					MenuWidget->SetDialogMode(ESaoMenuDialogMode::Logout);
				}
				PlayMenuWav(DialogConfirmSoundPath, kClickSFXVolume);
			}
		}
		PlayPressHaptic(Hand);
		UE_LOG(LogSaoMenu, Log, TEXT("Finger press on submenu %d (%s hand)"), SubIdx + 1, HandName);
	}
	else if (NewIndex <= DialogLast)
	{
		const int32 ConfirmIdx = NewIndex - DialogFirst;
		PlayPressHaptic(Hand);
		const ESaoMenuDialogMode Mode = MenuWidget ? MenuWidget->GetDialogMode() : ESaoMenuDialogMode::Logout;
		if (Mode == ESaoMenuDialogMode::Logout)
		{
			PlaySoundIfAny(ClickSound, kClickSFXVolume);
			if (ConfirmIdx == 0)
			{
				UE_LOG(LogSaoMenu, Log, TEXT("Confirm logout (%s hand)"), HandName);
				bConfirmDialogOpen = false;
				if (MenuWidget) { MenuWidget->SetDialogMode(ESaoMenuDialogMode::None); }
				if (UWorld* World = GetWorld())
				{
					UKismetSystemLibrary::QuitGame(World, World->GetFirstPlayerController(),
						EQuitPreference::Quit, false);
				}
			}
			else
			{
				UE_LOG(LogSaoMenu, Log, TEXT("Cancel logout (%s hand)"), HandName);
				bConfirmDialogOpen = false;
				if (MenuWidget) { MenuWidget->SetDialogMode(ESaoMenuDialogMode::None); }
				SubHighlightIndex = INDEX_NONE;
				PlayMenuWav(DialogOpenSoundPath, kClickSFXVolume);
			}
		}
		else if (Mode == ESaoMenuDialogMode::CreateParty)
		{
			if (ConfirmIdx == 0)
			{
				bInParty = true;
				if (MenuWidget)
				{
					MenuWidget->SetPartyState(true, TEXT("Party"));
					MenuWidget->SetDialogMode(ESaoMenuDialogMode::PartyCreatedInfo);
				}
				PlayMenuWav(DialogConfirmSoundPath, kClickSFXVolume);
				UE_LOG(LogSaoMenu, Log, TEXT("Party created (%s hand)"), HandName);
			}
			else
			{
				bConfirmDialogOpen = false;
				if (MenuWidget) { MenuWidget->SetDialogMode(ESaoMenuDialogMode::None); }
				PlayMenuWav(DialogOpenSoundPath, kClickSFXVolume);
			}
		}
		else if (Mode == ESaoMenuDialogMode::DisbandParty)
		{
			if (ConfirmIdx == 0)
			{
				bInParty = false;
				Sub3HighlightIndex = INDEX_NONE;
				if (MenuWidget)
				{
					MenuWidget->SetPartyState(false, TEXT(""));
					MenuWidget->SetDialogMode(ESaoMenuDialogMode::None);
				}
				bConfirmDialogOpen = false;
				PlayMenuWav(DialogConfirmSoundPath, kClickSFXVolume);
				UE_LOG(LogSaoMenu, Log, TEXT("Party disbanded (%s hand)"), HandName);
			}
			else
			{
				bConfirmDialogOpen = false;
				if (MenuWidget) { MenuWidget->SetDialogMode(ESaoMenuDialogMode::None); }
				PlayMenuWav(DialogOpenSoundPath, kClickSFXVolume);
			}
		}
		else // PartyCreatedInfo или PartyDetails — закрыть окно
		{
			bConfirmDialogOpen = false;
			if (MenuWidget) { MenuWidget->SetDialogMode(ESaoMenuDialogMode::None); }
			PlayMenuWav(DialogOpenSoundPath, kClickSFXVolume);
		}
	}
	else if (IsMapSlot(NewIndex))
	{
		const int32 MapBtn = NewIndex - SlotMapFirst;
		if (MapBtn == 0) { MapZoom = FMath::Min(MapZoom + 0.5f, 3.0f); }
		else if (MapBtn == 1) { MapZoom = 1.0f; }
		else if (MapBtn == 2) { MapZoom = FMath::Max(MapZoom - 0.5f, 1.0f); }
		if (MenuWidget)
		{
			MenuWidget->SetMapZoom(MapZoom);
		}
		PlaySoundIfAny(ClickSound, kClickSFXVolume);
		PlayPressHaptic(Hand);
		UE_LOG(LogSaoMenu, Log, TEXT("Map zoom button %d -> zoom=%.1f (%s hand)"), MapBtn, MapZoom, HandName);
	}
	else if (IsSub3Slot(NewIndex))
	{
		const int32 Sub3Idx = NewIndex - SlotSub3First;
		Sub3HighlightIndex = Sub3Idx;
		Sub4HighlightIndex = INDEX_NONE;
		PlayPressHaptic(Hand);
		if (MenuWidget) { MenuWidget->HideAlertBanner(); }

		if (IsItemActionListActive())
		{
			bSub4Open = false;
			Sub3ActionRow = (Sub3ActionRow == Sub3Idx) ? INDEX_NONE : Sub3Idx;
			PlaySoundIfAny(ClickSound, kClickSFXVolume);
			UE_LOG(LogSaoMenu, Log, TEXT("Sub3 action row %s: %d (%s hand)"),
				(Sub3ActionRow != INDEX_NONE ? TEXT("opened") : TEXT("closed")), Sub3Idx + 1, HandName);
		}
		else if (HighlightIndex == 1 && SubHighlightIndex == 0) // Social -> Party
		{
			bSub4Open = false;
			if (!bInParty && Sub3Idx == 0) // Create Party
			{
				bConfirmDialogOpen = true;
				if (MenuWidget) { MenuWidget->SetDialogMode(ESaoMenuDialogMode::CreateParty); }
				PlayMenuWav(DialogConfirmSoundPath, kClickSFXVolume);
			}
			else if (bInParty)
			{
				if (Sub3Idx == 0) // View Party Members
				{
					bConfirmDialogOpen = true;
					if (MenuWidget) { MenuWidget->SetDialogMode(ESaoMenuDialogMode::PartyDetails); }
					PlayMenuWav(DialogOpenSoundPath, kClickSFXVolume);
				}
				else if (Sub3Idx == 1) // Invite Player -> Not implemented
				{
					ShowNotImplementedAlert();
				}
				else if (Sub3Idx == 2) // Disband Party
				{
					bConfirmDialogOpen = true;
					if (MenuWidget) { MenuWidget->SetDialogMode(ESaoMenuDialogMode::DisbandParty); }
					PlayMenuWav(DialogConfirmSoundPath, kClickSFXVolume);
				}
			}
		}
		else if (HighlightIndex == 4 && SubHighlightIndex == 0) // Settings -> Options
		{
			if (Sub3Idx == 0 || Sub3Idx == 2) // Graphics / Music and Sound -> уровень 4
			{
				bSub4Open = true;
				PlaySoundIfAny(ClickSound, kClickSFXVolume);
			}
			else // Gameplay / Language -> красная плашка
			{
				bSub4Open = false;
				ShowNotImplementedAlert();
			}
		}
		UE_LOG(LogSaoMenu, Log, TEXT("Finger press on sub3 %d (%s hand)"), Sub3Idx + 1, HandName);
	}
	else if (IsSub3ActionSlot(NewIndex))
	{
		PlayPressHaptic(Hand);
		if (MenuWidget) { MenuWidget->HideAlertBanner(); }
		ExecuteSub3ItemAction(NewIndex - SlotSub3ActionPlay, Hand);
	}
	else if (IsSub4Slot(NewIndex))
	{
		const int32 Sub4Idx = NewIndex - SlotSub4First;
		Sub4HighlightIndex = Sub4Idx;
		PlayPressHaptic(Hand);
		if (Sub3HighlightIndex == 0) // Graphics
		{
			ApplyGraphicSettingToggle(Sub4Idx);
		}
		else if (Sub3HighlightIndex == 2) // Music and Sound
		{
			ApplySoundSettingCycle(Sub4Idx);
		}
		PlayMenuWav(DialogConfirmSoundPath, kClickSFXVolume);
		UE_LOG(LogSaoMenu, Log, TEXT("Finger press on sub4 %d (%s hand)"), Sub4Idx + 1, HandName);
	}
	else if (NewIndex == SlotAvatarConfirm)
	{
		PlaySoundIfAny(ClickSound, kClickSFXVolume);
		PlayPressHaptic(Hand);
		bProgressionOpen = true;
		ProgSelectedNode = INDEX_NONE;
		UE_LOG(LogSaoMenu, Log, TEXT("Skill tree opened (%s hand)"), HandName);
	}
	else if (NewIndex == SlotAppraisalConfirm)
	{
		PlaySoundIfAny(ClickSound, kClickSFXVolume);
		PlayPressHaptic(Hand);
		CloseAppraisal(true);
		UE_LOG(LogSaoMenu, Log, TEXT("Appraisal confirmed (%s hand), back to inventory"), HandName);
	}
	else if (NewIndex == SlotProgClose)
	{
		PlaySoundIfAny(ClickSound, kClickSFXVolume);
		PlayPressHaptic(Hand);
		bProgressionOpen = false;
		UE_LOG(LogSaoMenu, Log, TEXT("Skill tree closed (%s hand)"), HandName);
	}
	else if (NewIndex == SlotProgUpgrade)
	{
		PlaySoundIfAny(ClickSound, kClickSFXVolume);
		PlayPressHaptic(Hand);
		UpgradeProgressionNode(2, Hand);
	}
	else if (NewIndex == SlotProgUpgradeAgi)
	{
		PlaySoundIfAny(ClickSound, kClickSFXVolume);
		PlayPressHaptic(Hand);
		UpgradeProgressionNode(4, Hand);
	}
	else if (IsProgNodeSlot(NewIndex))
	{
		const int32 NodeId = NewIndex - SlotProgNodeFirst;
		ProgSelectedNode = NodeId;
		PlaySoundIfAny(ClickSound, kClickSFXVolume);
		PlayPressHaptic(Hand);
		UE_LOG(LogSaoMenu, Log, TEXT("Progression node %d selected (%s hand)"), NodeId, HandName);
	}

	RefreshHighlight();
}

void ASaoVRMenuActor::RefreshHighlight()
{
	if (!MenuWidget)
	{
		return;
	}
	MenuWidget->SetHighlightIndex(HighlightIndex);
	MenuWidget->SetSubHighlightIndex(SubHighlightIndex);
	MenuWidget->SetConfirmDialogOpen(bConfirmDialogOpen);
	MenuWidget->SetProgressionOpen(bProgressionOpen);
	MenuWidget->SetAppraisalOpen(bAppraisalOpen);
	MenuWidget->SetPartyState(bInParty, TEXT("Party"));
	MenuWidget->SetMapQuestMode(bMapShowQuests);
	MenuWidget->SetMapZoom(MapZoom);
	for (int32 i = 0; i < USaoMenuWidget::ButtonCount; ++i)
	{
		MenuWidget->SetButtonPressed(i, i == HighlightIndex);
	}
	for (int32 j = 0; j < USaoMenuWidget::SubItemCount; ++j)
	{
		MenuWidget->SetSubItemPressed(j, j == SubHighlightIndex);
	}
	RebuildSub3Menu();
	RebuildSub4Menu();
	for (int32 j = 0; j < USaoMenuWidget::Sub3MaxCount; ++j)
	{
		MenuWidget->SetSub3ItemPressed(j, j == Sub3HighlightIndex && Sub3ActionRow == INDEX_NONE);
	}
	MenuWidget->SetSub3ActionRow(Sub3ActionRow);
	for (int32 j = 0; j < USaoMenuWidget::Sub4MaxCount; ++j)
	{
		MenuWidget->SetSub4ItemPressed(j, j == Sub4HighlightIndex);
	}
	RefreshProgression();
}

int32 ASaoVRMenuActor::GetActiveSub3Count() const
{
	if (!bSub3Open || HighlightIndex == INDEX_NONE || SubHighlightIndex == INDEX_NONE)
	{
		return 0;
	}
	if (IsItemActionListActive()) { return Sub3Entries.Num(); }
	if (HighlightIndex == 1 && SubHighlightIndex == 0) { return bInParty ? 3 : 1; } // Party
	if (HighlightIndex == 4 && SubHighlightIndex == 0) { return 4; } // Options
	return 0;
}

int32 ASaoVRMenuActor::GetActiveSub4Count() const
{
	if (!bSub3Open || !bSub4Open || HighlightIndex != 4 || SubHighlightIndex != 0)
	{
		return 0;
	}
	if (Sub3HighlightIndex == 0) { return 6; } // Graphics
	if (Sub3HighlightIndex == 2) { return 4; } // Music and Sound
	return 0;
}

void ASaoVRMenuActor::EnsureInventoryBound()
{
	if (bInventoryDelegateBound)
	{
		return;
	}
	AVRPlayerPawn* Pawn = Cast<AVRPlayerPawn>(GetOwner());
	USaoInventoryComponent* Inventory = Pawn ? Pawn->GetInventory() : nullptr;
	if (IsValid(Inventory))
	{
		Inventory->OnInventoryChanged.AddUObject(this, &ASaoVRMenuActor::HandleInventoryChanged);
		bInventoryDelegateBound = true;
	}
}

void ASaoVRMenuActor::HandleInventoryChanged()
{
	if (bMenuVisible && bSub3Open && IsItemActionListActive())
	{
		Sub3ActionRow = INDEX_NONE;
		RefreshHighlight();
	}
}

void ASaoVRMenuActor::RebuildSub3Menu()
{
	if (!MenuWidget)
	{
		return;
	}
	EnsureInventoryBound();
	Sub3Entries.Reset();
	TArray<USaoMenuWidget::FSubMenuItemView> Rows;
	AVRPlayerPawn* Pawn = Cast<AVRPlayerPawn>(GetOwner());
	USaoInventoryComponent* Inventory = Pawn ? Pawn->GetInventory() : nullptr;

	if (bSub3Open && HighlightIndex == 0 && SubHighlightIndex == 0) // Avatar -> Equipment
	{
		UTexture2D* SwordIcon = LoadPackIcon(TEXT("knife"));
		if (IsValid(Inventory))
		{
			for (const FSaoInventoryItemRecord& Rec : Inventory->GetItems())
			{
				if (Rec.bIsWeapon && Rows.Num() < USaoMenuWidget::Sub3MaxCount)
				{
					const FString Name = Rec.DisplayName.IsEmpty() ? TEXT("Stored Weapon") : Rec.DisplayName.ToString();
					const FString Lbl = FString::Printf(TEXT("%s [1]"), *Name);
					Sub3Entries.Add({ true, Rec.ItemId, true, TEXT(""), Lbl });
					Rows.Add({ Lbl, TEXT(""), SwordIcon, false });
				}
			}
		}
		static const TCHAR* SwordKeys[5] = {
			TEXT("AnnealBlade"), TEXT("Elucidator"), TEXT("DarkRepulser"), TEXT("LambentLight"), TEXT("Stiletto")
		};
		static const TCHAR* SwordLabels[5] = {
			TEXT("Anneal Blade [1]"), TEXT("Elucidator [1]"), TEXT("Dark Repulser [1]"),
			TEXT("Lambent Light [1]"), TEXT("Stiletto [1]")
		};
		for (int32 i = 0; i < 5 && Rows.Num() < USaoMenuWidget::Sub3MaxCount; ++i)
		{
			if (!DeletedMenuPresets.Contains(SwordKeys[i]))
			{
				Sub3Entries.Add({ false, FGuid(), true, SwordKeys[i], SwordLabels[i] });
				Rows.Add({ SwordLabels[i], TEXT(""), SwordIcon, false });
			}
		}
	}
	else if (bSub3Open && HighlightIndex == 0 && SubHighlightIndex == 1) // Avatar -> Items
	{
		UTexture2D* BagIcon = LoadPackIcon(TEXT("bag"));
		if (IsValid(Inventory))
		{
			for (const FSaoInventoryItemRecord& Rec : Inventory->GetItems())
			{
				if (!Rec.bIsWeapon && Rows.Num() < USaoMenuWidget::Sub3MaxCount)
				{
					const FString Name = Rec.DisplayName.IsEmpty() ? TEXT("Stored Item") : Rec.DisplayName.ToString();
					const FString Lbl = FString::Printf(TEXT("%s [1]"), *Name);
					Sub3Entries.Add({ true, Rec.ItemId, false, TEXT(""), Lbl });
					Rows.Add({ Lbl, TEXT(""), BagIcon, false });
				}
			}
		}
		if (!DeletedMenuPresets.Contains(TEXT("HandMirror")) && Rows.Num() < USaoMenuWidget::Sub3MaxCount)
		{
			Sub3Entries.Add({ false, FGuid(), false, TEXT("HandMirror"), TEXT("Hand Mirror [1]") });
			Rows.Add({ TEXT("Hand Mirror [1]"), TEXT(""), LoadPackIcon(TEXT("person")), false });
		}
		if (PotionCount > 0 && !DeletedMenuPresets.Contains(TEXT("Potion")) && Rows.Num() < USaoMenuWidget::Sub3MaxCount)
		{
			const FString PotLabel = FString::Printf(TEXT("Potion [%d]"), PotionCount);
			Sub3Entries.Add({ false, FGuid(), false, TEXT("Potion"), PotLabel });
			Rows.Add({ PotLabel, TEXT(""), BagIcon, false });
		}
	}
	else if (bSub3Open && HighlightIndex == 1 && SubHighlightIndex == 0) // Social -> Party
	{
		if (!bInParty)
		{
			Rows.Add({ TEXT("Create Party"), TEXT(""), LoadPackIcon(TEXT("plus")), false });
		}
		else
		{
			Rows.Add({ TEXT("View Party Members"), TEXT(""), LoadPackIcon(TEXT("users")), false });
			Rows.Add({ TEXT("Invite Player"), TEXT(""), LoadPackIcon(TEXT("user-add")), false });
			Rows.Add({ TEXT("Disband Party"), TEXT(""), LoadPackIcon(TEXT("close-circle")), false });
		}
	}
	else if (bSub3Open && HighlightIndex == 4 && SubHighlightIndex == 0) // Settings -> Options
	{
		UTexture2D* Wrench = LoadPackIcon(TEXT("tools"));
		Rows.Add({ TEXT("Graphics"), TEXT(""), Wrench, false });
		Rows.Add({ TEXT("Gameplay"), TEXT(""), Wrench, false });
		Rows.Add({ TEXT("Music and Sound"), TEXT(""), Wrench, false });
		Rows.Add({ TEXT("Language"), TEXT(""), LoadPackIcon(TEXT("circle")), false });
	}

	if (Sub3ActionRow >= Rows.Num() || !IsItemActionListActive())
	{
		Sub3ActionRow = INDEX_NONE;
	}
	MenuWidget->SetSub3Items(Rows, Sub3HighlightIndex, FMath::Max(SubHighlightIndex, 0));
	MenuWidget->SetSub3ActionRow(Sub3ActionRow);
}

void ASaoVRMenuActor::RebuildSub4Menu()
{
	if (!MenuWidget)
	{
		return;
	}
	TArray<USaoMenuWidget::FSubMenuItemView> Rows;
	if (bSub3Open && bSub4Open && HighlightIndex == 4 && SubHighlightIndex == 0)
	{
		UTexture2D* Dot = LoadPackIcon(TEXT("circle"));
		if (Sub3HighlightIndex == 0) // Graphics
		{
			Rows.Add({ TEXT("HUD enabled"), bOptHudEnabled ? TEXT("ON") : TEXT("OFF"), Dot, bOptHudEnabled });
			Rows.Add({ TEXT("Realtime Shadows"), bOptRealtimeShadows ? TEXT("ON") : TEXT("OFF"), Dot, bOptRealtimeShadows });
			Rows.Add({ TEXT("Post Processing"), bOptPostProcessing ? TEXT("ON") : TEXT("OFF"), Dot, bOptPostProcessing });
			Rows.Add({ TEXT("Foliage Density"), bOptHighFoliage ? TEXT("HIGH") : TEXT("LOW"), Dot, bOptHighFoliage });
			Rows.Add({ TEXT("Tree Distance"), bOptFarTrees ? TEXT("FAR") : TEXT("NEAR"), Dot, bOptFarTrees });
			Rows.Add({ TEXT("Shadow Resolution"), bOptHighShadows ? TEXT("HIGH") : TEXT("LOW"), Dot, bOptHighShadows });
		}
		else if (Sub3HighlightIndex == 2) // Music and Sound
		{
			auto Pct = [](float V) { return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V * 100.0f)); };
			Rows.Add({ TEXT("SFX Volume"), Pct(SfxVolumeScale), Dot, SfxVolumeScale > 0.01f });
			Rows.Add({ TEXT("Item Gimmick"), Pct(ItemVolumeScale), Dot, ItemVolumeScale > 0.01f });
			Rows.Add({ TEXT("Music Volume"), Pct(MusicVolumeScale), Dot, MusicVolumeScale > 0.01f });
			Rows.Add({ TEXT("Ambience Volume"), Pct(AmbienceVolumeScale), Dot, AmbienceVolumeScale > 0.01f });
		}
	}
	MenuWidget->SetSub4Items(Rows, Sub4HighlightIndex, FMath::Max(Sub3HighlightIndex, 0));
}

void ASaoVRMenuActor::EquipSwordPreset(const FString& PresetName, bool bSummonWithNiagara)
{
	AVRPlayerPawn* Pawn = Cast<AVRPlayerPawn>(GetOwner());
	USaoSkillComponent* Skills = Pawn ? Pawn->GetSkillComponent() : nullptr;
	ASaoWeaponActor* Weapon = Skills ? Skills->GetWeapon() : nullptr;
	if (!Weapon)
	{
		return;
	}

	TArray<FString> Lines;
	GConfig->GetSection(TEXT("SaoVR.Weapons"), Lines, GGameIni);
	for (const FString& Line : Lines)
	{
		FString Key, Value;
		if (!Line.Split(TEXT("="), &Key, &Value))
		{
			continue;
		}
		if (!Key.TrimStartAndEnd().Equals(PresetName, ESearchCase::IgnoreCase))
		{
			continue;
		}
		FString MeshPath, DamageStr;
		if (!Value.Split(TEXT("|"), &MeshPath, &DamageStr))
		{
			continue;
		}
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *MeshPath.TrimStartAndEnd()))
		{
			Weapon->SetWeaponMesh(Mesh);
			Weapon->SetDamagePerHit(FCString::Atof(*DamageStr));
			if (ASaoScabbardActor* Scabbard = Skills->GetScabbard())
			{
				if (Scabbard->IsOccupied() || Scabbard->IsSheathing())
				{
					Scabbard->UnsheathWeapon(/*bPlaySound=*/false);
				}
			}
			if (bSummonWithNiagara)
			{
				if (!Weapon->IsHeld())
				{
					const FTransform Place(GetActorRotation(), GetActorLocation() + GetActorForwardVector() * 25.0f);
					Weapon->SetActorTransform(Place, false, nullptr, ETeleportType::TeleportPhysics);
					Weapon->SetFreePhysics(true);
				}
				ASaoInventoryAbsorbEffect::SpawnForItem(Weapon, this, Weapon->GetActorLocation());
			}
			PlayMenuWav(ItemSpawnSoundPath, kMenuSFXVolume);
			UE_LOG(LogSaoMenu, Log, TEXT("Equipment materialized: %s (damage=%.1f)"), *PresetName, Weapon->GetDamagePerHit());
			return;
		}
	}
}

void ASaoVRMenuActor::ExecuteSub3ItemAction(int32 ActionIndex, EControllerHand Hand)
{
	const TCHAR* HandName = (Hand == EControllerHand::Left) ? TEXT("left") : TEXT("right");
	if (!Sub3Entries.IsValidIndex(Sub3ActionRow))
	{
		Sub3ActionRow = INDEX_NONE;
		return;
	}

	const FSaoMenuItemEntry Entry = Sub3Entries[Sub3ActionRow];
	AVRPlayerPawn* Pawn = Cast<AVRPlayerPawn>(GetOwner());
	USaoInventoryComponent* Inventory = Pawn ? Pawn->GetInventory() : nullptr;

	if (ActionIndex == 0)
	{
		const FTransform Place(GetActorRotation(), GetActorLocation() + GetActorForwardVector() * 25.0f);
		if (Entry.bFromInventory && IsValid(Inventory))
		{
			AActor* Retrieved = nullptr;
			if (Inventory->TryRetrieve(Entry.InventoryId, Place, Retrieved) && IsValid(Retrieved))
			{
				ASaoInventoryAbsorbEffect::SpawnForItem(Retrieved, this, Retrieved->GetActorLocation());
				PlayMenuWav(ItemSpawnSoundPath, kMenuSFXVolume);
				UE_LOG(LogSaoMenu, Log, TEXT("Inventory item summoned: %s (%s hand)"), *Entry.Label, HandName);
			}
		}
		else if (Entry.bIsWeapon)
		{
			EquipSwordPreset(Entry.PresetKey, /*bSummonWithNiagara=*/true);
		}
		else if (Entry.PresetKey.Equals(TEXT("HandMirror")))
		{
			if (Pawn)
			{
				Pawn->SaoMirrorSpawn();
				if (UWorld* World = GetWorld())
				{
					if (AActor* Mirror = UGameplayStatics::GetActorOfClass(World, ASaoMirrorActor::StaticClass()))
					{
						ASaoInventoryAbsorbEffect::SpawnForItem(Mirror, this, Mirror->GetActorLocation());
					}
				}
			}
			PlayMenuWav(ItemSpawnSoundPath, kMenuSFXVolume);
			UE_LOG(LogSaoMenu, Log, TEXT("Item materialized: Hand Mirror (%s hand)"), HandName);
		}
		else if (Entry.PresetKey.Equals(TEXT("Potion")))
		{
			if (PotionCount > 0)
			{
				--PotionCount;
				if (Pawn)
				{
					if (UHealthComponent* Hp = Pawn->GetHealthComponent())
					{
						Hp->Heal(50.0f);
					}
				}
				PlayMenuWav(ItemSpawnSoundPath, kMenuSFXVolume);
				UE_LOG(LogSaoMenu, Log, TEXT("Potion consumed, remaining=%d (%s hand)"), PotionCount, HandName);
			}
			else
			{
				ShowNotImplementedAlert(TEXT("Out of potions!"));
			}
		}
		Sub3ActionRow = INDEX_NONE;
	}
	else if (ActionIndex == 1)
	{
		// Предпросмотр: отдельное окно Appraisal, основное меню прячется.
		PlaySoundIfAny(ClickSound, kClickSFXVolume);
		OpenAppraisal(Entry);
		UE_LOG(LogSaoMenu, Log, TEXT("Item preview requested: %s (%s hand)"), *Entry.Label, HandName);
	}
	else
	{
		// Крестик (Delete): удаляем предмет из инвентаря или скрываем пресет.
		if (Entry.bFromInventory && IsValid(Inventory))
		{
			const FTransform HiddenPlace(FRotator::ZeroRotator, GetActorLocation() - FVector(0.0f, 0.0f, 500.0f));
			AActor* RemovedActor = nullptr;
			if (Inventory->TryRetrieve(Entry.InventoryId, HiddenPlace, RemovedActor) && IsValid(RemovedActor))
			{
				RemovedActor->Destroy();
			}
		}
		else if (!Entry.PresetKey.IsEmpty())
		{
			DeletedMenuPresets.Add(Entry.PresetKey);
			if (Entry.PresetKey.Equals(TEXT("Potion")))
			{
				PotionCount = 0;
			}
		}
		PlayMenuWav(DialogOpenSoundPath, kClickSFXVolume);
		UE_LOG(LogSaoMenu, Log, TEXT("Item deleted: %s (%s hand)"), *Entry.Label, HandName);
		Sub3ActionRow = INDEX_NONE;
		Sub3HighlightIndex = INDEX_NONE;
	}
}

bool ASaoVRMenuActor::ResolveItemPreviewMesh(const FSaoMenuItemEntry& Entry, UStaticMesh*& OutMesh, float& OutDamage) const
{
	OutMesh = nullptr;
	OutDamage = 0.0f;

	AVRPlayerPawn* Pawn = Cast<AVRPlayerPawn>(GetOwner());
	USaoInventoryComponent* Inventory = Pawn ? Pawn->GetInventory() : nullptr;
	if (Entry.bFromInventory && IsValid(Inventory))
	{
		for (const FSaoInventoryItemRecord& Rec : Inventory->GetItems())
		{
			if (Rec.ItemId != Entry.InventoryId)
			{
				continue;
			}
			OutDamage = Rec.WeaponDamage;
			if (!Rec.PreviewMesh.IsNull())
			{
				OutMesh = Rec.PreviewMesh.LoadSynchronous();
			}
			if (!OutMesh && Rec.Meshes.Num() > 0 && !Rec.Meshes[0].StaticMesh.IsNull())
			{
				OutMesh = Rec.Meshes[0].StaticMesh.LoadSynchronous();
			}
			return OutMesh != nullptr;
		}
	}

	if (!Entry.PresetKey.IsEmpty())
	{
		TArray<FString> Lines;
		GConfig->GetSection(TEXT("SaoVR.Weapons"), Lines, GGameIni);
		for (const FString& Line : Lines)
		{
			FString Key, Value;
			if (!Line.Split(TEXT("="), &Key, &Value))
			{
				continue;
			}
			if (!Key.TrimStartAndEnd().Equals(Entry.PresetKey, ESearchCase::IgnoreCase))
			{
				continue;
			}
			FString MeshPath, DamageStr;
			if (!Value.Split(TEXT("|"), &MeshPath, &DamageStr))
			{
				break;
			}
			OutDamage = FCString::Atof(*DamageStr);
			OutMesh = LoadObject<UStaticMesh>(nullptr, *MeshPath.TrimStartAndEnd());
			return OutMesh != nullptr;
		}
	}
	return false;
}

void ASaoVRMenuActor::OpenAppraisal(const FSaoMenuItemEntry& Entry)
{
	if (!MenuWidget)
	{
		return;
	}

	// Имя без хвоста « [1]» — в окне оно без счётчика.
	FString CleanName = Entry.Label;
	int32 Bracket = INDEX_NONE;
	if (CleanName.FindLastChar(TEXT('['), Bracket) && Bracket > 0)
	{
		CleanName = CleanName.Left(Bracket).TrimEnd();
	}

	UStaticMesh* PreviewMesh = nullptr;
	float WeaponDamage = 0.0f;
	ResolveItemPreviewMesh(Entry, PreviewMesh, WeaponDamage);

	USaoMenuWidget::FSaoAppraisalView View;
	View.Name = Entry.bIsWeapon ? FString::Printf(TEXT("%s +0"), *CleanName) : CleanName;
	View.Subtitle = Entry.bIsWeapon ? TEXT("One Handed / Short Sword") : TEXT("Consumable / Item");
	const int32 AttackLow = FMath::Max(1, FMath::RoundToInt(WeaponDamage));
	View.Col1[0] = TEXT("Range: 0.74m - Average");
	View.Col2[0] = TEXT("Type: Slash");
	View.Col1[1] = FString::Printf(TEXT("Attack: %d-%d"), AttackLow, AttackLow + 7);
	View.Col2[1] = TEXT("Unbreakable");
	View.Col1[2] = TEXT("Weight: 3");
	View.Col2[2] = TEXT("Required Level: 1");
	View.Col1[3] = TEXT("Strength: 0");
	View.Col2[3] = TEXT("Agility: 0");
	View.Col1[4] = TEXT("Tradable");
	View.Col2[4] = TEXT("");
	View.Description = Entry.bIsWeapon
		? TEXT("While rather cheaply made, it starts the beginning of any swordsman's story and is perfect for any new swordsmen.")
		: TEXT("A simple item stored in your inventory. Appraise it to inspect its properties before use.");
	View.SellValue = FString::Printf(TEXT("Sell Value: %d"), Entry.bIsWeapon ? FMath::Max(10, AttackLow * 6) : 40);
	View.Skin = TEXT("Skin: Normal");
	MenuWidget->SetAppraisalView(View);
	MenuWidget->SetAppraisalIconTexture(LoadPackIcon(Entry.bIsWeapon ? TEXT("knife") : TEXT("bag")));

	if (ItemPreviewActor)
	{
		ItemPreviewActor->Destroy();
		ItemPreviewActor = nullptr;
	}
	if (PreviewMesh)
	{
		if (UWorld* World = GetWorld())
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const FTransform Place(FRotator::ZeroRotator, GetActorLocation() + FVector(0.0f, 0.0f, -120000.0f));
			ItemPreviewActor = World->SpawnActor<ASaoItemPreviewActor>(ASaoItemPreviewActor::StaticClass(), Place, Params);
			if (ItemPreviewActor)
			{
				ItemPreviewActor->ShowMesh(PreviewMesh);
				MenuWidget->SetAppraisalModelTexture(ItemPreviewActor->GetRenderTexture());
			}
		}
	}
	else
	{
		MenuWidget->SetAppraisalModelTexture(nullptr);
	}

	bAppraisalOpen = true;
	RefreshHighlight();
	UE_LOG(LogSaoMenu, Log, TEXT("Appraisal opened: %s (mesh=%s, damage=%.1f)"),
		*View.Name, PreviewMesh ? TEXT("yes") : TEXT("no"), WeaponDamage);
}

void ASaoVRMenuActor::CloseAppraisal(bool bConfirmed)
{
	if (ItemPreviewActor)
	{
		ItemPreviewActor->Destroy();
		ItemPreviewActor = nullptr;
	}
	bAppraisalOpen = false;
	if (MenuWidget)
	{
		MenuWidget->SetAppraisalModelTexture(nullptr);
		MenuWidget->SetAppraisalOpen(false);
	}
	if (bMenuVisible && !bClosing)
	{
		RefreshHighlight();
	}
	UE_LOG(LogSaoMenu, Log, TEXT("Appraisal closed (%s), back to inventory"), bConfirmed ? TEXT("confirmed") : TEXT("cancelled"));
}

void ASaoVRMenuActor::UpgradeProgressionNode(int32 NodeId, EControllerHand Hand)
{
	if (!MenuWidget || !bProgressionOpen)
	{
		return;
	}
	ProgSelectedNode = FMath::Clamp(NodeId, 0, USaoMenuWidget::ProgNodeCount - 1);
	MenuWidget->SetProgressionSelectedNode(ProgSelectedNode);

	const TCHAR* HandName = (Hand == EControllerHand::Left) ? TEXT("left") : TEXT("right");
	if (USaoProgressionSubsystem* Prog = GetProgression())
	{
		FString Message;
		if (Prog->TryUpgradeNode(ProgSelectedNode, &Message))
		{
			UE_LOG(LogSaoMenu, Log, TEXT("Progression upgrade node=%d (%s hand): %s"),
				ProgSelectedNode, HandName, *Message);
			MenuWidget->TriggerProgressionUpgradeFlash();
			RefreshProgression();
		}
		else
		{
			UE_LOG(LogSaoMenu, Warning, TEXT("Progression upgrade rejected node=%d: %s"),
				ProgSelectedNode, *Message);
		}
	}
}

void ASaoVRMenuActor::ApplyGraphicSettingToggle(int32 OptionRow)
{
	AVRPlayerPawn* Pawn = Cast<AVRPlayerPawn>(GetOwner());
	auto SetCVarInt = [](const TCHAR* Name, int32 Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Var->Set(Value, ECVF_SetByGameSetting);
		}
	};
	auto SetCVarFloat = [](const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Var->Set(Value, ECVF_SetByGameSetting);
		}
	};

	switch (OptionRow)
	{
	case 0:
		bOptHudEnabled = !bOptHudEnabled;
		if (Pawn && Pawn->GetHud()) { Pawn->GetHud()->SetHudEnabled(bOptHudEnabled); }
		break;
	case 1:
		bOptRealtimeShadows = !bOptRealtimeShadows;
		SetCVarInt(TEXT("r.ShadowQuality"), bOptRealtimeShadows ? 3 : 0);
		break;
	case 2:
		bOptPostProcessing = !bOptPostProcessing;
		if (Pawn && Pawn->GetPostProcess())
		{
			Pawn->GetPostProcess()->SetCelShadingEnabled(bOptPostProcessing);
			Pawn->GetPostProcess()->SetOutlineEnabled(bOptPostProcessing);
		}
		break;
	case 3:
		bOptHighFoliage = !bOptHighFoliage;
		SetCVarFloat(TEXT("foliage.DensityScale"), bOptHighFoliage ? 1.0f : 0.35f);
		break;
	case 4:
		bOptFarTrees = !bOptFarTrees;
		SetCVarFloat(TEXT("foliage.LODDistanceScale"), bOptFarTrees ? 1.0f : 0.55f);
		break;
	case 5:
		bOptHighShadows = !bOptHighShadows;
		SetCVarInt(TEXT("r.Shadow.MaxResolution"), bOptHighShadows ? 1024 : 512);
		break;
	default:
		break;
	}
}

void ASaoVRMenuActor::ApplySoundSettingCycle(int32 OptionRow)
{
	auto NextStep = [](float& Val)
	{
		if (Val > 0.85f) { Val = 0.75f; }
		else if (Val > 0.60f) { Val = 0.50f; }
		else if (Val > 0.35f) { Val = 0.25f; }
		else if (Val > 0.10f) { Val = 0.0f; }
		else { Val = 1.0f; }
	};
	switch (OptionRow)
	{
	case 0: NextStep(SfxVolumeScale); break;
	case 1: NextStep(ItemVolumeScale); break;
	case 2: NextStep(MusicVolumeScale); break;
	case 3: NextStep(AmbienceVolumeScale); break;
	default: break;
	}
}

void ASaoVRMenuActor::ShowNotImplementedAlert(const FString& CustomMsg)
{
	PlayMenuWav(ErrorSoundPath, kMenuSFXVolume);
	if (MenuWidget)
	{
		MenuWidget->ShowAlertBanner(CustomMsg, 2.2f);
	}
	UE_LOG(LogSaoMenu, Log, TEXT("Alert banner shown: %s"), CustomMsg.IsEmpty() ? TEXT("not implemented") : *CustomMsg);
}

void ASaoVRMenuActor::UpdateMapPlayerPose()
{
	if (!MenuWidget)
	{
		return;
	}
	if (const AVRPlayerPawn* Pawn = Cast<AVRPlayerPawn>(GetOwner()))
	{
		const FVector Loc = Pawn->GetActorLocation();
		const FVector2D Norm(
			FMath::Clamp(Loc.X / 25000.0f, -0.75f, 0.75f),
			FMath::Clamp(Loc.Y / 25000.0f, -0.75f, 0.75f));
		MenuWidget->SetMapPlayerNormalized(Norm, Pawn->GetActorRotation().Yaw);
	}
}

void ASaoVRMenuActor::ApplyHoverSlotToWidget(int32 NewHoverSlot)
{
	HoverSlot = NewHoverSlot;
	HoverIndex = (NewHoverSlot >= 0 && NewHoverSlot < USaoMenuWidget::ButtonCount) ? NewHoverSlot : INDEX_NONE;
	SubHoverIndex = (NewHoverSlot >= USaoMenuWidget::ButtonCount && NewHoverSlot < USaoMenuWidget::ButtonCount + USaoMenuWidget::SubItemCount)
		? (NewHoverSlot - USaoMenuWidget::ButtonCount) : INDEX_NONE;

	if (!MenuWidget)
	{
		return;
	}
	MenuWidget->SetHoverIndex(HoverIndex);
	MenuWidget->SetSubHoverIndex(SubHoverIndex);

	const int32 DialogFirst = USaoMenuWidget::ButtonCount + USaoMenuWidget::SubItemCount;
	const int32 DialogHover = (NewHoverSlot >= DialogFirst && NewHoverSlot < DialogFirst + USaoMenuWidget::ConfirmButtonCount)
		? (NewHoverSlot - DialogFirst) : INDEX_NONE;
	MenuWidget->SetDialogHoverIndex(DialogHover);

	MenuWidget->SetMapBtnHoverIndex(IsMapSlot(NewHoverSlot) ? (NewHoverSlot - SlotMapFirst) : INDEX_NONE);
	MenuWidget->SetSub3HoverIndex(IsSub3Slot(NewHoverSlot) ? (NewHoverSlot - SlotSub3First) : INDEX_NONE);
	MenuWidget->SetSub3ActionHoverIndex(IsSub3ActionSlot(NewHoverSlot) ? (NewHoverSlot - SlotSub3ActionPlay) : INDEX_NONE);
	MenuWidget->SetSub4HoverIndex(IsSub4Slot(NewHoverSlot) ? (NewHoverSlot - SlotSub4First) : INDEX_NONE);
	MenuWidget->SetAvatarConfirmHovered(NewHoverSlot == SlotAvatarConfirm);
	MenuWidget->SetProgHoverKind(
		(NewHoverSlot == SlotProgClose) ? 1 : 0,
		(NewHoverSlot == SlotProgUpgrade) ? 1 : 0,
		(NewHoverSlot == SlotProgUpgradeAgi) ? 1 : 0,
		IsProgNodeSlot(NewHoverSlot) ? (NewHoverSlot - SlotProgNodeFirst) : INDEX_NONE);
}

USaoProgressionSubsystem* ASaoVRMenuActor::GetProgression() const
{
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		return GameInstance->GetSubsystem<USaoProgressionSubsystem>();
	}
	return nullptr;
}

void ASaoVRMenuActor::RefreshProgression()
{
	if (!MenuWidget)
	{
		return;
	}
	if (USaoProgressionSubsystem* Prog = GetProgression())
	{
		MenuWidget->SetProgressionModel(Prog->BuildViewModel());
	}
	MenuWidget->SetProgressionOpen(bProgressionOpen);
	MenuWidget->SetProgressionSelectedNode(ProgSelectedNode);

	const bool bNodePressed = (PressedIndex != INDEX_NONE && IsProgNodeSlot(PressedIndex));
	MenuWidget->SetProgressionPressedNode(
		bNodePressed ? PressedIndex - SlotProgNodeFirst : INDEX_NONE, bNodePressed);
}

void ASaoVRMenuActor::RefreshAvatarIdentity()
{
	if (!MenuWidget)
	{
		return;
	}
	FString Name = TEXT("quizy");
	if (AVRPlayerPawn* Pawn = Cast<AVRPlayerPawn>(GetOwner()))
	{
		if (USaoHealthHudComponent* Hud = Pawn->GetHud())
		{
			Name = Hud->GetPlayerDisplayName();
		}
	}
	MenuWidget->SetAvatarDisplayName(Name);
}

void ASaoVRMenuActor::BuildHapticEffect()
{
	// Эффект создаётся в рантайме: одиночный импульс 0.25 амплитуды за 0.04 с
	// (Unity VRMenuPokeInput: hapticAmplitude 0.25, hapticDuration 0.04).
	// Буфер амплитуд понимают и геймпады, и XR-контроллеры (OpenXR/Oculus).
	UHapticFeedbackEffect_Buffer* Effect = NewObject<UHapticFeedbackEffect_Buffer>(this, TEXT("MenuPressHaptic"));
	if (!Effect)
	{
		return;
	}

	constexpr int32 SampleRate = 500;
	const int32 NumSamples = FMath::Max(2, FMath::RoundToInt(FMath::Max(HapticDuration, 0.01f) * SampleRate));
	Effect->SampleRate = SampleRate;
	Effect->Amplitudes.Empty(NumSamples);
	for (int32 i = 0; i < NumSamples; ++i)
	{
		// мягкий спад от HapticAmplitude к нулю
		const float T = static_cast<float>(i) / static_cast<float>(NumSamples - 1);
		const float Amplitude = HapticAmplitude * (1.0f - T);
		Effect->Amplitudes.Add(static_cast<uint8>(FMath::Clamp(Amplitude, 0.0f, 1.0f) * 255.0f));
	}

	HapticEffect = Effect;
}

void ASaoVRMenuActor::PlayPressHaptic(EControllerHand Hand)
{
	// Владелец меню — пешка игрока, который его открыл. «Игрок 0» на listen server
	// означает хоста, и вибрация уходила бы не нажавшему. Вибрация — локальный
	// эффект, поэтому нелокальный PC не годится и подменяется локальным.
	APlayerController* PC = SaoNet::GetOwningPlayerController(this);
	if (!PC || !PC->IsLocalController())
	{
		PC = SaoNet::GetLocalPlayerController(this);
	}
	if (!PC || !HapticEffect)
	{
		return;
	}
	// PlayHapticEffect идёт в текущее XR-устройство ЭТОЙ руки: вибрирует та кисть,
	// которой нажали (раньше был жёсткий Right, и левая рука жала «в пустоту»).
	// Без шлема просто no-op.
	PC->PlayHapticEffect(HapticEffect, Hand, 1.0f, false);
}

bool ASaoVRMenuActor::EvaluateSlotHit(int32 SlotIndex, const FVector& TipWorld, const FVector& Normal,
	const FTransform& Panel, float Scale, float RadiusCm, float& OutPlaneDist, float& OutScore,
	float MaxPlaneDist) const
{
	// MaxPlaneDist < 0 — обычный путь касания (порог отпускания). Для наведения
	// актор передаёт HoverDistanceCm (4 см): кнопка загорается, ещё до касания.
	const float MaxPlane = (MaxPlaneDist > 0.0f) ? MaxPlaneDist : ReleaseDistanceCm;

	if (SlotIndex < USaoMenuWidget::ButtonCount)
	{
		const FVector Center = GetButtonWorldCenter(SlotIndex);
		const FVector Delta = TipWorld - Center;
		const float PlaneDist = FMath::Abs(FVector::DotProduct(Delta, Normal));
		if (PlaneDist > MaxPlane)
		{
			return false;
		}
		const float Radial = (Delta - Normal * FVector::DotProduct(Delta, Normal)).Size();
		if (Radial > RadiusCm)
		{
			return false;
		}
		OutPlaneDist = PlaneDist;
		OutScore = Radial + PlaneDist;
		return true;
	}

	if (SlotIndex < USaoMenuWidget::ButtonCount + USaoMenuWidget::SubItemCount)
	{
		const int32 SubIdx = SlotIndex - USaoMenuWidget::ButtonCount;
		const FVector Local = Panel.InverseTransformPosition(TipWorld);
		const float PlaneDist = FMath::Abs(Local.X) * Scale;
		if (PlaneDist > MaxPlane)
		{
			return false;
		}

		const float CanvasX = -Local.Y;
		const float CanvasY = -Local.Z;
		const FVector2D SubCenter = USaoMenuWidget::SubItemCenterCanvas(SubIdx);
		const float HalfW = USaoMenuWidget::SubItemWidth * 0.5f * 0.96f;
		const float HalfH = USaoMenuWidget::SubItemHeight * 0.5f * 0.92f;
		const float Dx = FMath::Abs(CanvasX - SubCenter.X);
		const float Dy = FMath::Abs(CanvasY - SubCenter.Y);
		if (Dx > HalfW || Dy > HalfH)
		{
			return false;
		}

		OutPlaneDist = PlaneDist;
		OutScore = PlaneDist + (Dx + Dy) * 0.1f * Scale;
		return true;
	}

	if (SlotIndex >= SlotAvatarConfirm)
	{
		const FVector Local = Panel.InverseTransformPosition(TipWorld);
		const float PlaneDist = FMath::Abs(Local.X) * Scale;
		if (PlaneDist > MaxPlane)
		{
			return false;
		}
		const float CanvasX = -Local.Y;
		const float CanvasY = -Local.Z;

		if (SlotIndex == SlotProgClose || SlotIndex == SlotAppraisalConfirm || IsProgNodeSlot(SlotIndex))
		{
			FVector2D Center;
			float RadiusPx = 0.0f;
			if (SlotIndex == SlotProgClose)
			{
				Center = USaoMenuWidget::ProgCloseCenterCanvas();
				RadiusPx = USaoMenuWidget::ProgCloseDiameter * 0.5f * 0.95f;
			}
			else if (SlotIndex == SlotAppraisalConfirm)
			{
				Center = USaoMenuWidget::AppraisalConfirmCenterCanvas();
				RadiusPx = USaoMenuWidget::AppraisalConfirmDiameter * 0.5f * 0.95f;
			}
			else
			{
				const int32 NodeId = SlotIndex - SlotProgNodeFirst;
				Center = USaoMenuWidget::ProgNodeCenterCanvas(NodeId);
				const TArray<FSaoProgressionNodeDef>& Defs = USaoProgressionSubsystem::GetNodeDefs();
				RadiusPx = Defs.IsValidIndex(NodeId) ? Defs[NodeId].RadiusPx * 1.05f : 38.0f;
			}
			const float RadialPx = FMath::Sqrt(FMath::Square(CanvasX - Center.X) + FMath::Square(CanvasY - Center.Y));
			if (RadialPx > RadiusPx)
			{
				return false;
			}
			OutPlaneDist = PlaneDist;
			OutScore = PlaneDist + RadialPx * Scale;
			return true;
		}

		if (SlotIndex == SlotAvatarConfirm || SlotIndex == SlotProgUpgrade || SlotIndex == SlotProgUpgradeAgi)
		{
			const bool bAvatarBtn = (SlotIndex == SlotAvatarConfirm);
			const FVector2D Center = bAvatarBtn ? USaoMenuWidget::AvatarConfirmCenterCanvas()
				: (SlotIndex == SlotProgUpgradeAgi ? USaoMenuWidget::ProgUpgradeAgiCenterCanvas() : USaoMenuWidget::ProgUpgradeCenterCanvas());
			const float HalfW = (bAvatarBtn ? USaoMenuWidget::AvatarConfirmBarW : USaoMenuWidget::ProgUpgradeW) * 0.5f * 0.96f;
			const float HalfH = (bAvatarBtn ? USaoMenuWidget::AvatarConfirmBarH : USaoMenuWidget::ProgUpgradeH) * 0.5f * 0.92f;
			const float Dx = FMath::Abs(CanvasX - Center.X);
			const float Dy = FMath::Abs(CanvasY - Center.Y);
			if (Dx > HalfW || Dy > HalfH)
			{
				return false;
			}
			OutPlaneDist = PlaneDist;
			OutScore = PlaneDist + (Dx + Dy) * 0.2f * Scale;
			return true;
		}

		if (IsMapSlot(SlotIndex))
		{
			const FVector2D Center = USaoMenuWidget::MapButtonCenterCanvas(SlotIndex - SlotMapFirst);
			const float Dx = FMath::Abs(CanvasX - Center.X);
			const float Dy = FMath::Abs(CanvasY - Center.Y);
			if (Dx > USaoMenuWidget::MapButtonW * 0.5f || Dy > USaoMenuWidget::MapButtonH * 0.5f)
			{
				return false;
			}
			OutPlaneDist = PlaneDist;
			OutScore = PlaneDist + (Dx + Dy) * 0.15f * Scale;
			return true;
		}

		if (IsSub3Slot(SlotIndex) && MenuWidget)
		{
			const int32 Sub3Idx = SlotIndex - SlotSub3First;
			if (Sub3Idx >= GetActiveSub3Count())
			{
				return false;
			}
			const FVector2D Center = MenuWidget->Sub3CenterCanvas(Sub3Idx);
			const float Dx = FMath::Abs(CanvasX - Center.X);
			const float Dy = FMath::Abs(CanvasY - Center.Y);
			if (Dx > USaoMenuWidget::Sub3Width * 0.5f * 0.96f || Dy > USaoMenuWidget::SubItemHeight * 0.5f * 0.92f)
			{
				return false;
			}
			OutPlaneDist = PlaneDist;
			OutScore = PlaneDist + (Dx + Dy) * 0.1f * Scale;
			return true;
		}

		if (IsSub3ActionSlot(SlotIndex) && MenuWidget)
		{
			if (!bSub3Open || !IsItemActionListActive() || Sub3ActionRow == INDEX_NONE)
			{
				return false;
			}
			const int32 ActionIdx = SlotIndex - SlotSub3ActionPlay;
			const FVector2D Center = MenuWidget->Sub3ActionCenterCanvas(ActionIdx);
			const float RadialPx = FMath::Sqrt(FMath::Square(CanvasX - Center.X) + FMath::Square(CanvasY - Center.Y));
			if (RadialPx > USaoMenuWidget::Sub3ActionButtonDiameter * 0.5f * 1.15f)
			{
				return false;
			}
			OutPlaneDist = PlaneDist;
			OutScore = PlaneDist + RadialPx * Scale;
			return true;
		}

		if (IsSub4Slot(SlotIndex) && MenuWidget)
		{
			const int32 Sub4Idx = SlotIndex - SlotSub4First;
			if (Sub4Idx >= GetActiveSub4Count())
			{
				return false;
			}
			const FVector2D Center = MenuWidget->Sub4CenterCanvas(Sub4Idx);
			const float Dx = FMath::Abs(CanvasX - Center.X);
			const float Dy = FMath::Abs(CanvasY - Center.Y);
			if (Dx > USaoMenuWidget::Sub4Width * 0.5f * 0.96f || Dy > USaoMenuWidget::SubItemHeight * 0.5f * 0.92f)
			{
				return false;
			}
			OutPlaneDist = PlaneDist;
			OutScore = PlaneDist + (Dx + Dy) * 0.1f * Scale;
			return true;
		}

		return false;
	}

	const int32 ConfirmIdx = SlotIndex - USaoMenuWidget::ButtonCount - USaoMenuWidget::SubItemCount;
	const FVector Local = Panel.InverseTransformPosition(TipWorld);
	const float PlaneDist = FMath::Abs(Local.X) * Scale;
	if (PlaneDist > MaxPlane)
	{
		return false;
	}
	const float CanvasX = -Local.Y;
	const float CanvasY = -Local.Z;
	const bool bSingleBtn = MenuWidget && (MenuWidget->GetDialogMode() == ESaoMenuDialogMode::PartyCreatedInfo || MenuWidget->GetDialogMode() == ESaoMenuDialogMode::PartyDetails);
	const FVector2D BtnCenter = (bSingleBtn && ConfirmIdx == 0)
		? FVector2D(USaoMenuWidget::DialogOffsetX, USaoMenuWidget::DialogOffsetY + USaoMenuWidget::DialogButtonOffsetY)
		: USaoMenuWidget::ConfirmButtonCenterCanvas(ConfirmIdx);
	const float BtnRadiusPx = USaoMenuWidget::DialogButtonSize * 0.5f * 0.95f;
	const float RadialPx = FMath::Sqrt(FMath::Square(CanvasX - BtnCenter.X) + FMath::Square(CanvasY - BtnCenter.Y));
	if (RadialPx > BtnRadiusPx)
	{
		return false;
	}
	OutPlaneDist = PlaneDist;
	OutScore = PlaneDist + RadialPx * Scale;
	return true;
}

float ASaoVRMenuActor::DistanceToSlot(int32 SlotIndex, const FVector& TipWorld, const FTransform& Panel, float Scale) const
{
	if (SlotIndex < USaoMenuWidget::ButtonCount)
	{
		return (TipWorld - GetButtonWorldCenter(SlotIndex)).Size();
	}

	if (SlotIndex < USaoMenuWidget::ButtonCount + USaoMenuWidget::SubItemCount)
	{
		const int32 SubIdx = SlotIndex - USaoMenuWidget::ButtonCount;
		const FVector Local = Panel.InverseTransformPosition(TipWorld);
		const float PlaneDist = FMath::Abs(Local.X) * Scale;
		const float CanvasX = -Local.Y;
		const float CanvasY = -Local.Z;
		const FVector2D SubCenter = USaoMenuWidget::SubItemCenterCanvas(SubIdx);
		const float ExcessX = FMath::Max(0.0f, FMath::Abs(CanvasX - SubCenter.X) - USaoMenuWidget::SubItemWidth * 0.5f) * Scale;
		const float ExcessY = FMath::Max(0.0f, FMath::Abs(CanvasY - SubCenter.Y) - USaoMenuWidget::SubItemHeight * 0.5f) * Scale;
		return FMath::Sqrt(PlaneDist * PlaneDist + ExcessX * ExcessX + ExcessY * ExcessY);
	}

	if (SlotIndex >= SlotAvatarConfirm)
	{
		const FVector Local = Panel.InverseTransformPosition(TipWorld);
		const float PlaneDist = FMath::Abs(Local.X) * Scale;
		const float CanvasX = -Local.Y;
		const float CanvasY = -Local.Z;

		if (SlotIndex == SlotProgClose || SlotIndex == SlotAppraisalConfirm || IsProgNodeSlot(SlotIndex))
		{
			FVector2D Center;
			float RadiusPx = 0.0f;
			if (SlotIndex == SlotProgClose)
			{
				Center = USaoMenuWidget::ProgCloseCenterCanvas();
				RadiusPx = USaoMenuWidget::ProgCloseDiameter * 0.5f;
			}
			else if (SlotIndex == SlotAppraisalConfirm)
			{
				Center = USaoMenuWidget::AppraisalConfirmCenterCanvas();
				RadiusPx = USaoMenuWidget::AppraisalConfirmDiameter * 0.5f;
			}
			else
			{
				const int32 NodeId = SlotIndex - SlotProgNodeFirst;
				Center = USaoMenuWidget::ProgNodeCenterCanvas(NodeId);
				const TArray<FSaoProgressionNodeDef>& Defs = USaoProgressionSubsystem::GetNodeDefs();
				RadiusPx = Defs.IsValidIndex(NodeId) ? Defs[NodeId].RadiusPx : 38.0f;
			}
			const float RadialCm = FMath::Sqrt(FMath::Square(CanvasX - Center.X) + FMath::Square(CanvasY - Center.Y)) * Scale;
			return FMath::Sqrt(PlaneDist * PlaneDist + RadialCm * RadialCm);
		}

		if (SlotIndex == SlotAvatarConfirm || SlotIndex == SlotProgUpgrade || SlotIndex == SlotProgUpgradeAgi)
		{
			const bool bAvatarBtn = (SlotIndex == SlotAvatarConfirm);
			const FVector2D Center = bAvatarBtn ? USaoMenuWidget::AvatarConfirmCenterCanvas()
				: (SlotIndex == SlotProgUpgradeAgi ? USaoMenuWidget::ProgUpgradeAgiCenterCanvas() : USaoMenuWidget::ProgUpgradeCenterCanvas());
			const float HalfW = (bAvatarBtn ? USaoMenuWidget::AvatarConfirmBarW : USaoMenuWidget::ProgUpgradeW) * 0.5f;
			const float HalfH = (bAvatarBtn ? USaoMenuWidget::AvatarConfirmBarH : USaoMenuWidget::ProgUpgradeH) * 0.5f;
			const float ExcessX = FMath::Max(0.0f, FMath::Abs(CanvasX - Center.X) - HalfW) * Scale;
			const float ExcessY = FMath::Max(0.0f, FMath::Abs(CanvasY - Center.Y) - HalfH) * Scale;
			return FMath::Sqrt(PlaneDist * PlaneDist + ExcessX * ExcessX + ExcessY * ExcessY);
		}

		if (IsMapSlot(SlotIndex))
		{
			const FVector2D Center = USaoMenuWidget::MapButtonCenterCanvas(SlotIndex - SlotMapFirst);
			const float ExcessX = FMath::Max(0.0f, FMath::Abs(CanvasX - Center.X) - USaoMenuWidget::MapButtonW * 0.5f) * Scale;
			const float ExcessY = FMath::Max(0.0f, FMath::Abs(CanvasY - Center.Y) - USaoMenuWidget::MapButtonH * 0.5f) * Scale;
			return FMath::Sqrt(PlaneDist * PlaneDist + ExcessX * ExcessX + ExcessY * ExcessY);
		}

		if (IsSub3Slot(SlotIndex) && MenuWidget)
		{
			const FVector2D Center = MenuWidget->Sub3CenterCanvas(SlotIndex - SlotSub3First);
			const float ExcessX = FMath::Max(0.0f, FMath::Abs(CanvasX - Center.X) - USaoMenuWidget::Sub3Width * 0.5f) * Scale;
			const float ExcessY = FMath::Max(0.0f, FMath::Abs(CanvasY - Center.Y) - USaoMenuWidget::SubItemHeight * 0.5f) * Scale;
			return FMath::Sqrt(PlaneDist * PlaneDist + ExcessX * ExcessX + ExcessY * ExcessY);
		}

		if (IsSub3ActionSlot(SlotIndex) && MenuWidget)
		{
			const int32 ActionIdx = SlotIndex - SlotSub3ActionPlay;
			const FVector2D Center = MenuWidget->Sub3ActionCenterCanvas(ActionIdx);
			const float RadialCm = FMath::Sqrt(FMath::Square(CanvasX - Center.X) + FMath::Square(CanvasY - Center.Y)) * Scale;
			return FMath::Sqrt(PlaneDist * PlaneDist + RadialCm * RadialCm);
		}

		if (IsSub4Slot(SlotIndex) && MenuWidget)
		{
			const FVector2D Center = MenuWidget->Sub4CenterCanvas(SlotIndex - SlotSub4First);
			const float ExcessX = FMath::Max(0.0f, FMath::Abs(CanvasX - Center.X) - USaoMenuWidget::Sub4Width * 0.5f) * Scale;
			const float ExcessY = FMath::Max(0.0f, FMath::Abs(CanvasY - Center.Y) - USaoMenuWidget::SubItemHeight * 0.5f) * Scale;
			return FMath::Sqrt(PlaneDist * PlaneDist + ExcessX * ExcessX + ExcessY * ExcessY);
		}

		return TNumericLimits<float>::Max();
	}

	const int32 ConfirmIdx = SlotIndex - USaoMenuWidget::ButtonCount - USaoMenuWidget::SubItemCount;
	const FVector Local = Panel.InverseTransformPosition(TipWorld);
	const float PlaneDist = FMath::Abs(Local.X) * Scale;
	const float CanvasX = -Local.Y;
	const float CanvasY = -Local.Z;
	const FVector2D BtnCenter = USaoMenuWidget::ConfirmButtonCenterCanvas(ConfirmIdx);
	const float RadialCm = FMath::Sqrt(FMath::Square(CanvasX - BtnCenter.X) + FMath::Square(CanvasY - BtnCenter.Y)) * Scale;
	return FMath::Sqrt(PlaneDist * PlaneDist + RadialCm * RadialCm);
}

void ASaoVRMenuActor::UpdatePoke(float DeltaSeconds)
{
	// До конца выезда пальцем не попасть — кнопки ещё в движении.
	if (MenuTime < 0.42f)
	{
		return;
	}

	const FVector Normal = GetActorForwardVector();
	const FTransform Panel = GetActorTransform();
	const float Scale = FMath::Max(Panel.GetScale3D().X, KINDA_SMALL_NUMBER);
	const float RadiusCm = USaoMenuWidget::ButtonSize * 0.5f * WidgetScale * RadiusFactor;
	TArray<int32, TInlineAllocator<36>> ActiveSlots;
	ActiveSlots.Reserve(36);
	if (bProgressionOpen && HighlightIndex != INDEX_NONE)
	{
		// Открыт Player Growth: работают узлы, X и две кнопки улучшения.
		ActiveSlots.Add(SlotProgClose);
		ActiveSlots.Add(SlotProgUpgrade);
		ActiveSlots.Add(SlotProgUpgradeAgi);
		for (int32 NodeId = 0; NodeId < USaoMenuWidget::ProgNodeCount; ++NodeId)
		{
			ActiveSlots.Add(SlotProgNodeFirst + NodeId);
		}
	}
	else if (bAppraisalOpen && HighlightIndex != INDEX_NONE)
	{
		// Окно Appraisal: только синяя кнопка подтверждения.
		ActiveSlots.Add(SlotAppraisalConfirm);
	}
	else if (bConfirmDialogOpen && HighlightIndex != INDEX_NONE)
	{
		// Меню скрыто: работают только кнопки диалога (O / X).
		const bool bSingleBtn = MenuWidget && (MenuWidget->GetDialogMode() == ESaoMenuDialogMode::PartyCreatedInfo || MenuWidget->GetDialogMode() == ESaoMenuDialogMode::PartyDetails);
		ActiveSlots.Add(USaoMenuWidget::ButtonCount + USaoMenuWidget::SubItemCount);
		if (!bSingleBtn)
		{
			ActiveSlots.Add(USaoMenuWidget::ButtonCount + USaoMenuWidget::SubItemCount + 1);
		}
	}
	else
	{
		for (int32 i = 0; i < USaoMenuWidget::ButtonCount; ++i)
		{
			ActiveSlots.Add(i);
		}
		if (HighlightIndex != INDEX_NONE)
		{
			for (int32 j = 0; j < USaoMenuWidget::SubItemCount; ++j)
			{
				ActiveSlots.Add(USaoMenuWidget::ButtonCount + j);
			}
		}
		if (HighlightIndex == 0)
		{
			ActiveSlots.Add(SlotAvatarConfirm);
		}
		if (HighlightIndex == 3 && !bMapShowQuests)
		{
			for (int32 b = 0; b < USaoMenuWidget::MapButtonCount; ++b)
			{
				ActiveSlots.Add(SlotMapFirst + b);
			}
		}
		const int32 N3 = GetActiveSub3Count();
		for (int32 k = 0; k < N3; ++k)
		{
			if (IsItemActionListActive() && k == Sub3ActionRow)
			{
				continue;
			}
			ActiveSlots.Add(SlotSub3First + k);
		}
		if (bSub3Open && IsItemActionListActive() && Sub3ActionRow >= 0 && Sub3ActionRow < N3)
		{
			ActiveSlots.Add(SlotSub3ActionPlay);
			ActiveSlots.Add(SlotSub3ActionPreview);
			ActiveSlots.Add(SlotSub3ActionDelete);
		}
		const int32 N4 = GetActiveSub4Count();
		for (int32 k = 0; k < N4; ++k)
		{
			ActiveSlots.Add(SlotSub4First + k);
		}
	}

	// Один перебор на все кончики: списки рук плюс старый список без руки.
	// Рука нужна, чтобы вибрация нажатия ушла в ту же кисть, которой коснулись.
	const TArray<FVector>* const TipLists[] = { &LeftHandTips, &RightHandTips, &Fingertips };
	const EControllerHand ListHands[] = { EControllerHand::Left, EControllerHand::Right, HapticHand };
	const int32 ListCount = static_cast<int32>(UE_ARRAY_COUNT(TipLists));

	int32 BestIndex = INDEX_NONE;
	int32 BestList = INDEX_NONE;
	float BestDist = TNumericLimits<float>::Max();

	for (const int32 SlotIndex : ActiveSlots)
	{
		for (int32 ListIdx = 0; ListIdx < ListCount; ++ListIdx)
		{
			for (const FVector& Tip : *TipLists[ListIdx])
			{
				float PlaneDist = 0.0f;
				float Score = 0.0f;
				if (!EvaluateSlotHit(SlotIndex, Tip, Normal, Panel, Scale, RadiusCm, PlaneDist, Score))
				{
					continue;
				}
				if (Score < BestDist)
				{
					BestDist = Score;
					BestIndex = SlotIndex;
					BestList = ListIdx;
				}
			}
		}
	}

	// Гистерезис: удерживаем нажатие, пока палец не ушёл дальше ReleaseDistanceCm.
	// Кисть перестала трекаться (все списки пусты) — нажатие отпускаем: раньше
	// пустой список просто выключал проверку, и контакт залипал навсегда.
	if (PressedIndex != INDEX_NONE && BestIndex != PressedIndex)
	{
		float Closest = TNumericLimits<float>::Max();
		for (int32 ListIdx = 0; ListIdx < ListCount; ++ListIdx)
		{
			for (const FVector& Tip : *TipLists[ListIdx])
			{
				Closest = FMath::Min(Closest, DistanceToSlot(PressedIndex, Tip, Panel, Scale));
			}
		}
		if (Closest > ReleaseDistanceCm)
		{
			SetPressedIndex(INDEX_NONE);
		}
	}
	else if (PressedIndex == INDEX_NONE && BestIndex != INDEX_NONE)
	{
		// Нажатие начинается только при реальном касании (PressDistanceCm).
		// Вибрирует та рука, чей кончик коснулся ЭТОЙ кнопки: считаем только кончики
		// в рабочем радиусе кнопки, иначе висящая сбоку вторая кисть отобрала бы
		// вибрацию у руки, которая на самом деле нажала.
		float ClosestPlane = TNumericLimits<float>::Max();
		int32 PressList = BestList;
		for (int32 ListIdx = 0; ListIdx < ListCount; ++ListIdx)
		{
			for (const FVector& Tip : *TipLists[ListIdx])
			{
				float PlaneDist = 0.0f;
				float Score = 0.0f;
				if (!EvaluateSlotHit(BestIndex, Tip, Normal, Panel, Scale, RadiusCm, PlaneDist, Score))
				{
					continue;
				}
				if (PlaneDist < ClosestPlane)
				{
					ClosestPlane = PlaneDist;
					PressList = ListIdx;
				}
			}
		}
		if (ClosestPlane <= PressDistanceCm)
		{
			SetPressedIndex(BestIndex, ListHands[PressList]);
		}
	}

	// --- Наведение: палец в HoverDistanceCm (4 см) от плоскости панели уже
	// зажигает янтарь на ВСЕХ активных кнопках/подменю, не дожидаясь касания.
	int32 NewHoverSlot = INDEX_NONE;
	if (PressedIndex != INDEX_NONE)
	{
		NewHoverSlot = PressedIndex;
	}
	else
	{
		float BestHoverScore = TNumericLimits<float>::Max();
		for (const int32 SlotIndex : ActiveSlots)
		{
			for (int32 ListIdx = 0; ListIdx < ListCount; ++ListIdx)
			{
				for (const FVector& Tip : *TipLists[ListIdx])
				{
					float PlaneDist = 0.0f;
					float Score = 0.0f;
					if (!EvaluateSlotHit(SlotIndex, Tip, Normal, Panel, Scale, RadiusCm,
						PlaneDist, Score, HoverDistanceCm))
					{
						continue;
					}
					if (Score < BestHoverScore)
					{
						BestHoverScore = Score;
						NewHoverSlot = SlotIndex;
					}
				}
			}
		}
	}

	if (NewHoverSlot != HoverSlot)
	{
		ApplyHoverSlotToWidget(NewHoverSlot);
	}
}

void ASaoVRMenuActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bMenuVisible || !MenuWidget)
	{
		return;
	}

	if (bDebugGeo)
	{
		DrawDebugGeometry();
	}

	if (bClosing)
	{
		// Обратный выезд живёт в виджете: тот же ритм, что у открытия, но наоборот.
		CloseTime += DeltaSeconds;
		if (CloseTime >= USaoMenuWidget::CloseTotalTime())
		{
			bMenuVisible = false;
			bClosing = false;
			SetPressedIndex(INDEX_NONE);
			if (WidgetComponent)
			{
				WidgetComponent->SetVisibility(false);
			}
			UE_LOG(LogSaoMenu, Log, TEXT("Menu closed"));
		}
		return;
	}

	MenuTime += DeltaSeconds;
	MenuWidget->SetMenuTime(MenuTime);
	if (HighlightIndex == 3 && !bMapShowQuests)
	{
		UpdateMapPlayerPose();
	}
	UpdatePoke(DeltaSeconds);
}

void ASaoVRMenuActor::DebugTouchButton(int32 ButtonIndex)
{
	if (!MenuWidget || bConfirmDialogOpen || bProgressionOpen)
	{
		return;
	}
	const int32 Index = FMath::Clamp(ButtonIndex, 1, USaoMenuWidget::ButtonCount) - 1;
	SetPressedIndex(Index, HapticHand);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTimer);
		World->GetTimerManager().SetTimer(ReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			SetPressedIndex(INDEX_NONE);
		}), 0.45f, false);
	}
}

void ASaoVRMenuActor::DebugTouchSubItem(int32 SubIndex)
{
	if (!MenuWidget || HighlightIndex == INDEX_NONE || bConfirmDialogOpen || bProgressionOpen)
	{
		return;
	}
	const int32 Index = USaoMenuWidget::ButtonCount + (FMath::Clamp(SubIndex, 1, USaoMenuWidget::SubItemCount) - 1);
	SetPressedIndex(Index, HapticHand);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTimer);
		World->GetTimerManager().SetTimer(ReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			SetPressedIndex(INDEX_NONE);
		}), 0.45f, false);
	}
}

void ASaoVRMenuActor::DebugTouchSub3Item(int32 Sub3Index)
{
	const int32 N3 = GetActiveSub3Count();
	if (!MenuWidget || !bSub3Open || N3 <= 0 || bConfirmDialogOpen || bProgressionOpen)
	{
		return;
	}
	const int32 Index = SlotSub3First + (FMath::Clamp(Sub3Index, 1, N3) - 1);
	SetPressedIndex(Index, HapticHand);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTimer);
		World->GetTimerManager().SetTimer(ReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			SetPressedIndex(INDEX_NONE);
		}), 0.45f, false);
	}
}

void ASaoVRMenuActor::DebugTouchSub3Action(int32 Action)
{
	const int32 N3 = GetActiveSub3Count();
	if (!MenuWidget || !bSub3Open || !IsItemActionListActive() || Sub3ActionRow < 0 || Sub3ActionRow >= N3 || bConfirmDialogOpen || bProgressionOpen)
	{
		return;
	}
	const int32 Clamped = FMath::Clamp(Action, 0, USaoMenuWidget::Sub3ActionCount - 1);
	SetPressedIndex(SlotSub3ActionPlay + Clamped, HapticHand);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTimer);
		World->GetTimerManager().SetTimer(ReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			SetPressedIndex(INDEX_NONE);
		}), 0.45f, false);
	}
}

void ASaoVRMenuActor::DebugTouchSub4Item(int32 Sub4Index)
{
	const int32 N4 = GetActiveSub4Count();
	if (!MenuWidget || !bSub4Open || N4 <= 0 || bConfirmDialogOpen || bProgressionOpen)
	{
		return;
	}
	const int32 Index = SlotSub4First + (FMath::Clamp(Sub4Index, 1, N4) - 1);
	SetPressedIndex(Index, HapticHand);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTimer);
		World->GetTimerManager().SetTimer(ReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			SetPressedIndex(INDEX_NONE);
		}), 0.45f, false);
	}
}

void ASaoVRMenuActor::DebugTouchDialogAction(int32 Action)
{
	if (!MenuWidget || !bConfirmDialogOpen || bProgressionOpen)
	{
		return;
	}
	const int32 DialogFirst = USaoMenuWidget::ButtonCount + USaoMenuWidget::SubItemCount;
	SetPressedIndex(DialogFirst + (Action == 0 ? 0 : 1), HapticHand);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTimer);
		World->GetTimerManager().SetTimer(ReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			SetPressedIndex(INDEX_NONE);
		}), 0.45f, false);
	}
}

void ASaoVRMenuActor::DebugTouchMapButton(int32 MapBtnIndex)
{
	if (!MenuWidget || HighlightIndex != 3 || bMapShowQuests || bConfirmDialogOpen || bProgressionOpen)
	{
		return;
	}
	const int32 Index = SlotMapFirst + FMath::Clamp(MapBtnIndex, 0, USaoMenuWidget::MapButtonCount - 1);
	SetPressedIndex(Index, HapticHand);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTimer);
		World->GetTimerManager().SetTimer(ReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			SetPressedIndex(INDEX_NONE);
		}), 0.45f, false);
	}
}

void ASaoVRMenuActor::DebugTouchAvatarConfirm()
{
	if (!MenuWidget || HighlightIndex != 0 || bProgressionOpen || bConfirmDialogOpen)
	{
		UE_LOG(LogSaoMenu, Warning, TEXT("SaoMenuAvatarConfirm: select the Avatar section first"));
		return;
	}
	SetPressedIndex(SlotAvatarConfirm, HapticHand);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTimer);
		World->GetTimerManager().SetTimer(ReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			SetPressedIndex(INDEX_NONE);
		}), 0.45f, false);
	}
}

void ASaoVRMenuActor::DebugTouchProgNode(int32 NodeId)
{
	if (!MenuWidget || !bProgressionOpen)
	{
		UE_LOG(LogSaoMenu, Warning, TEXT("SaoMenuProgNode: open the skill tree first"));
		return;
	}
	const int32 Clamped = FMath::Clamp(NodeId, 0, USaoMenuWidget::ProgNodeCount - 1);
	SetPressedIndex(SlotProgNodeFirst + Clamped, HapticHand);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTimer);
		World->GetTimerManager().SetTimer(ReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			SetPressedIndex(INDEX_NONE);
		}), 0.45f, false);
	}
}

void ASaoVRMenuActor::DebugTouchProgAction(int32 Action)
{
	if (!MenuWidget || !bProgressionOpen)
	{
		UE_LOG(LogSaoMenu, Warning, TEXT("SaoMenuProgAction: open the skill tree first"));
		return;
	}
	SetPressedIndex(Action == 0 ? SlotProgClose : (Action == 2 ? SlotProgUpgradeAgi : SlotProgUpgrade), HapticHand);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTimer);
		World->GetTimerManager().SetTimer(ReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			SetPressedIndex(INDEX_NONE);
		}), 0.45f, false);
	}
}

void ASaoVRMenuActor::DebugTouchAppraisalConfirm()
{
	if (!MenuWidget || !bAppraisalOpen)
	{
		UE_LOG(LogSaoMenu, Warning, TEXT("SaoMenuAppraisalConfirm: open Appraisal first"));
		return;
	}
	SetPressedIndex(SlotAppraisalConfirm, HapticHand);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReleaseTimer);
		World->GetTimerManager().SetTimer(ReleaseTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			SetPressedIndex(INDEX_NONE);
		}), 0.45f, false);
	}
}

void ASaoVRMenuActor::DebugHoverButton(int32 ButtonIndex)
{
	if (!MenuWidget)
	{
		return;
	}
	// «Показать кнопку выбранной»: подсветка теперь = янтарь последнего нажатия,
	// поэтому отладка просто ставит его на нужный кружок.
	HighlightIndex = FMath::Clamp(ButtonIndex, 1, USaoMenuWidget::ButtonCount) - 1;
	RefreshHighlight();
}

void ASaoVRMenuActor::ClearDebugHover()
{
	HighlightIndex = INDEX_NONE;
	RefreshHighlight();
}