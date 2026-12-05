// Copyright Epic Games, Inc. All Rights Reserved.

#include "Menu/SaoVRMenuComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Engine/World.h"
#include "Menu/SaoMenuHandGestureComponent.h"
#include "Menu/SaoVRMenuActor.h"
#include "SaoVRLog.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoWeaponActor.h"
#include "TimerManager.h"
#include "VR/SaoVRHandsComponent.h"
#include "VRPlayerPawn.h"

USaoVRMenuComponent::USaoVRMenuComponent()
{
	// Пешка зовёт TickMenu/UpdateFingertips из своего Tick: работа меню должна идти
	// в прежнем порядке кадра (позиция глаз до рук, кончики — после упора в панель),
	// а собственный тик компонента этот порядок бы сломал.
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// Меню без шлема: V открывает/закрывает, 1..5 эмулируют палец на кнопке.
	MenuToggleKey = EKeys::V;
	MenuActorClass = ASaoVRMenuActor::StaticClass();

	// Жест живёт здесь, как раньше жил на пешке. CreateDefaultSubobject в конструкторе
	// гарантирует, что при спавне пешки компонент уже есть; RegisterComponent не нужен:
	// UActorComponent::PostInitProperties сам добавляет сабобжект в OwnedComponents
	// ближайшего AActor, а тот регистрирует его в RegisterAllComponents.
	MenuGesture = CreateDefaultSubobject<USaoMenuHandGestureComponent>(TEXT("MenuGesture"));
}

void USaoVRMenuComponent::Init(AVRPlayerPawn* InPawn)
{
	if (!InPawn)
	{
		return;
	}

	// Идемпотентно: после Live Coding BeginPlay может пройти второй раз, а вторая
	// подписка на свайп дала бы двойное открытие меню на один жест.
	if (bInitialized && Pawn == InPawn)
	{
		return;
	}
	Pawn = InPawn;

	if (MenuGesture)
	{
		// RemoveAll перед AddUObject: подписка остаётся ровно одна даже при повторном Init.
		MenuGesture->OnSwipeDown.RemoveAll(this);
		MenuGesture->OnSwipeDown.AddUObject(this, &USaoVRMenuComponent::HandleMenuSwipe);
	}

	UE_LOG(LogSaoVR, Log, TEXT("VR pawn: menu debug keys - [%s] toggle, [1..5] emulate fingertip"),
		*MenuToggleKey.ToString());
	UE_LOG(LogSaoVR, Log,
		TEXT("VR pawn: menu debug exec - SaoMenuSwipeTest (synthetic swipe), SaoMenuStatus"));

	// Жест меню: свайп считается по кончику указательного пальца ВИДИМОЙ кисти,
	// а не по OpenXR hand tracking (в PCVR с контроллерами он обычно недоступен).
	// Видимые кисти — PoseableMesh компонента рук, их создаёт Hands::Init,
	// поэтому пешка зовёт наш Init из BeginPlay уже после него.
	USceneComponent* HandLeftMesh = nullptr;
	USceneComponent* HandRightMesh = nullptr;
	if (USaoVRHandsComponent* Hands = Pawn->GetHands())
	{
		HandLeftMesh = Hands->GetPoseMesh(EControllerHand::Left);
		HandRightMesh = Hands->GetPoseMesh(EControllerHand::Right);
	}

	if (MenuGesture)
	{
		if (HandLeftMesh && HandRightMesh)
		{
			MenuGesture->SetFingertipSource(EControllerHand::Left, HandLeftMesh,
				FName(TEXT("index_03_l")));
			MenuGesture->SetFingertipSource(EControllerHand::Right, HandRightMesh,
				FName(TEXT("index_03_r")));
		}
		UE_LOG(LogSaoVR, Log,
			TEXT("VR pawn: menu swipe = index fingertip of the hand mesh (L=%s R=%s, hand tracker: %s)"),
			HandLeftMesh ? TEXT("ok") : TEXT("missing"),
			HandRightMesh ? TEXT("ok") : TEXT("missing"),
			MenuGesture->IsHandTrackingAvailable() ? TEXT("fallback") : TEXT("unavailable"));
	}

	bInitialized = true;
}

void USaoVRMenuComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		FTimerManager& TimerManager = World->GetTimerManager();
		TimerManager.ClearTimer(DemoCycleTimer);
		for (FTimerHandle& Handle : DemoStepTimers)
		{
			TimerManager.ClearTimer(Handle);
		}
		TimerManager.ClearTimer(DistanceTestTimer);
	}
	DemoStepTimers.Reset();
	Super::EndPlay(EndPlayReason);
}

// ==========================================================================
//  Кадр: позиция глаз (TickMenu) и кончики пальцев (UpdateFingertips)
// ==========================================================================

void USaoVRMenuComponent::TickMenu(float DeltaSeconds)
{
	// DeltaSeconds не нужен: свайп-жест тикает сам (USaoMenuHandGestureComponent),
	// а поза свайпа пересчитывается по событиям ввода (SetGripHeld/SetTriggerHeld).
	(void)DeltaSeconds;

	// Меню каждый кадр знает, где глаза: по этому считается «отошёл на 0.5 м».
	if (MenuActor && MenuActor->IsMenuVisible())
	{
		MenuActor->SetPlayerEyeLocation(GetMenuEyeTransform().GetLocation());
	}
}

void USaoVRMenuComponent::UpdateFingertips()
{
	// Меню: кончики пальцев для СЕНСОРНОГО нажатия (уже с учётом упора в панель).
	// Никаких лучей/лазера — только палец по кнопке.
	// Отдаём ПО РУКАМ: нажатие должно вибрировать в ту кисть, которой коснулись,
	// а раньше список был общий и вибрация всегда уходила в правую руку.
	if (MenuActor && MenuActor->IsMenuVisible() && MenuGesture)
	{
		for (int32 TipHandIdx = 0; TipHandIdx < 2; ++TipHandIdx)
		{
			const EControllerHand TipHand = (TipHandIdx == 0) ? EControllerHand::Left : EControllerHand::Right;

			MenuFingertipsBuffer.Reset();
			FVector TipLocation;
			if (MenuGesture->GetFingertipLocation(TipHand, TipLocation))
			{
				MenuFingertipsBuffer.Add(TipLocation);
			}
			// Пустой список тоже отдаём: если кисть перестала трекаться, меню
			// отпускает нажатие, а не держит кончик с прошлого кадра.
			MenuActor->SetFingertipsForHand(TipHand, MenuFingertipsBuffer);
		}
	}
}

bool USaoVRMenuComponent::IsMenuVisible() const
{
	return MenuActor && MenuActor->IsMenuVisible();
}

// ==========================================================================
//  Ввод: поза свайпа
// ==========================================================================

// Поза свайпа: пороги живут в InputAction (ActuationThreshold), здесь только
// склейка двух состояний — «грип зажат и триггер не тронут».
void USaoVRMenuComponent::SetGripHeld(bool bHeld)
{
	bMenuGripHeld = bHeld;
	UpdateMenuSwipePose();
}

void USaoVRMenuComponent::SetTriggerHeld(bool bHeld)
{
	bMenuTriggerHeld = bHeld;
	UpdateMenuSwipePose();
}

void USaoVRMenuComponent::UpdateMenuSwipePose()
{
	if (!MenuGesture)
	{
		return;
	}
	const bool bPoseReady = bMenuGripHeld && !bMenuTriggerHeld;
	MenuGesture->SetSwipePoseActive(bPoseReady);
	UE_LOG(LogSaoVR, Verbose, TEXT("VR pawn: swipe pose %s (grip=%d trigger=%d)"),
		bPoseReady ? TEXT("ready") : TEXT("off"), bMenuGripHeld ? 1 : 0, bMenuTriggerHeld ? 1 : 0);
}

// ==========================================================================
//  VR menu: gesture hook, debug keys, exec commands
// ==========================================================================

FTransform USaoVRMenuComponent::GetMenuEyeTransform() const
{
	if (Pawn)
	{
		if (UCameraComponent* Camera = Pawn->GetVRCamera())
		{
			return Camera->GetComponentTransform();
		}
		return Pawn->GetActorTransform();
	}
	return FTransform::Identity;
}

ASaoVRMenuActor* USaoVRMenuComponent::EnsureMenuActor()
{
	if (MenuActor)
	{
		return MenuActor;
	}

	UWorld* World = GetWorld();
	AActor* Owner = GetOwner();
	if (!World || !Owner)
	{
		return nullptr;
	}

	if (!MenuActorClass)
	{
		MenuActorClass = ASaoVRMenuActor::StaticClass();
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = Owner;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	MenuActor = World->SpawnActor<ASaoVRMenuActor>(MenuActorClass, Owner->GetActorTransform(), SpawnParams);
	return MenuActor;
}

void USaoVRMenuComponent::HandleMenuSwipe(EControllerHand Hand, FVector SwipeStart)
{
	// Меч в ЭТОЙ руке — свайп меню игнорируем: взмах клинком и жест меню
	// выглядят одинаково, а в бою меню поверх схватки открывать нельзя.
	// Проверяем именно свою руку (GetHeldHand): вторая, свободная, меню по-прежнему
	// открывает — блокируем не игрока целиком, а только руку с оружием.
	if (Pawn)
	{
		if (const USaoSkillComponent* Skills = Pawn->GetSkillComponent())
		{
			if (const ASaoWeaponActor* HeldWeapon = Skills->GetWeapon())
			{
				if (HeldWeapon->IsHeld() && HeldWeapon->GetHeldHand() == Hand)
				{
					UE_LOG(LogSaoVR, Log, TEXT("menu: swipe ignored вЂ” sword is held in the %s hand"),
						Hand == EControllerHand::Left ? TEXT("left") : TEXT("right"));
					return;
				}
			}
		}
	}

	const FString Trigger = FString::Printf(TEXT("hand swipe (%s index finger)"),
		Hand == EControllerHand::Left ? TEXT("left") : TEXT("right"));

	// Свайп ВСЕГДА открывает меню заново (quizy): если оно уже открыто — старое
	// тут же переезжает в точку нового свайпа (ApplyOpen сбрасывает анимацию
	// закрытия и раскладывает кнопки по местам). Закрытие свайпом не работает:
	// меню закрывается только когда игрок отошёл на 0.5 м.
	if (MenuActor && MenuActor->IsMenuVisible() && !MenuActor->IsMenuClosing())
	{
		UE_LOG(LogSaoVR, Log, TEXT("menu: swipe while open вЂ” reopening at the new point"));
	}

	OpenMenuAt(SwipeStart, Trigger);
}

void USaoVRMenuComponent::OpenMenuAt(const FVector& SwipeStart, const FString& TriggerName)
{
	if (ASaoVRMenuActor* Menu = EnsureMenuActor())
	{
		Menu->OpenMenuAt(SwipeStart, GetMenuEyeTransform(), TriggerName);
	}
	else
	{
		UE_LOG(LogSaoVR, Error, TEXT("menu: failed to spawn ASaoVRMenuActor"));
	}
}

void USaoVRMenuComponent::OpenMenu(const FString& TriggerName)
{
	if (ASaoVRMenuActor* Menu = EnsureMenuActor())
	{
		Menu->OpenMenu(GetMenuEyeTransform(), TriggerName);
	}
	else
	{
		UE_LOG(LogSaoVR, Error, TEXT("menu: failed to spawn ASaoVRMenuActor"));
	}
}

void USaoVRMenuComponent::CloseMenu(const FString& TriggerName)
{
	if (MenuActor)
	{
		MenuActor->CloseMenu(TriggerName);
	}
}

void USaoVRMenuComponent::ToggleMenu(const FString& TriggerName)
{
	if (!MenuActor || !MenuActor->IsMenuVisible() || MenuActor->IsMenuClosing())
	{
		OpenMenu(TriggerName);
	}
	else
	{
		CloseMenu(TriggerName);
	}
}

void USaoVRMenuComponent::HandleDebugToggleKey()
{
	UE_LOG(LogSaoVR, Log, TEXT("menu debug key [%s] pressed"), *MenuToggleKey.ToString());
	ToggleMenu(TEXT("debug key"));
}

void USaoVRMenuComponent::HandleDebugTouchKey(FKey Key)
{
	int32 ButtonNumber = 0;
	if (Key == EKeys::One) { ButtonNumber = 1; }
	else if (Key == EKeys::Two) { ButtonNumber = 2; }
	else if (Key == EKeys::Three) { ButtonNumber = 3; }
	else if (Key == EKeys::Four) { ButtonNumber = 4; }
	else if (Key == EKeys::Five) { ButtonNumber = 5; }

	if (ButtonNumber == 0)
	{
		return;
	}

	if (MenuActor)
	{
		MenuActor->DebugTouchButton(ButtonNumber);
	}
	else
	{
		UE_LOG(LogSaoVR, Warning, TEXT("menu debug touch: the menu has not been opened yet"));
	}
}

void USaoVRMenuComponent::SaoMenuToggle()
{
	ToggleMenu(TEXT("console command"));
}

void USaoVRMenuComponent::SaoMenuOpen()
{
	OpenMenu(TEXT("console command"));
}

void USaoVRMenuComponent::SaoMenuClose()
{
	CloseMenu(TEXT("console command"));
}

void USaoVRMenuComponent::SaoMenuGestureDebug(bool bActive)
{
	if (!MenuGesture)
	{
		UE_LOG(LogSaoVR, Warning, TEXT("SaoMenuGestureDebug: РєРѕРјРїРѕРЅРµРЅС‚ Р¶РµСЃС‚Р° РЅРµ СЃРѕР·РґР°РЅ"));
		return;
	}

	// Позу задаём напрямую: в PlaytestRig нет доставки OculusTouch_*_Grip_Axis,
	// поэтому проверить свайп иначе нельзя. На реальных контроллерах путь прежний.
	MenuGesture->SetSwipePoseActive(bActive);
	UE_LOG(LogSaoVR, Display, TEXT("SaoMenuGestureDebug: pose=%s"),
		bActive ? TEXT("grip") : TEXT("off"));
}

void USaoVRMenuComponent::SaoMenuTouch(int32 ButtonNumber)
{
	if (MenuActor)
	{
		MenuActor->DebugTouchButton(ButtonNumber);
	}
	else
	{
		UE_LOG(LogSaoVR, Warning, TEXT("SaoMenuTouch: open the menu first"));
	}
}

void USaoVRMenuComponent::SaoMenuSubTouch(int32 SubNumber)
{
	if (MenuActor) { MenuActor->DebugTouchSubItem(SubNumber); }
}

void USaoVRMenuComponent::SaoMenuSub3Touch(int32 Sub3Number)
{
	if (MenuActor) { MenuActor->DebugTouchSub3Item(Sub3Number); }
}

void USaoVRMenuComponent::SaoMenuSub3Action(int32 Action)
{
	if (MenuActor) { MenuActor->DebugTouchSub3Action(Action); }
}

void USaoVRMenuComponent::SaoMenuSub4Touch(int32 Sub4Number)
{
	if (MenuActor) { MenuActor->DebugTouchSub4Item(Sub4Number); }
}

void USaoVRMenuComponent::SaoMenuDialogAction(int32 Action)
{
	if (MenuActor) { MenuActor->DebugTouchDialogAction(Action); }
}

void USaoVRMenuComponent::SaoMenuMapZoom(int32 BtnIndex)
{
	if (MenuActor) { MenuActor->DebugTouchMapButton(BtnIndex); }
}

void USaoVRMenuComponent::SaoMenuAvatarConfirm()
{
	if (MenuActor)
	{
		MenuActor->DebugTouchAvatarConfirm();
	}
	else
	{
		UE_LOG(LogSaoVR, Warning, TEXT("SaoMenuAvatarConfirm: open the menu first"));
	}
}

void USaoVRMenuComponent::SaoMenuProgNode(int32 NodeId)
{
	if (MenuActor)
	{
		MenuActor->DebugTouchProgNode(NodeId);
	}
	else
	{
		UE_LOG(LogSaoVR, Warning, TEXT("SaoMenuProgNode: open the menu first"));
	}
}

void USaoVRMenuComponent::SaoMenuProgAction(int32 Action)
{
	if (MenuActor)
	{
		MenuActor->DebugTouchProgAction(Action);
	}
	else
	{
		UE_LOG(LogSaoVR, Warning, TEXT("SaoMenuProgAction: open the menu first"));
	}
}

void USaoVRMenuComponent::SaoMenuAppraisalConfirm()
{
	if (MenuActor)
	{
		MenuActor->DebugTouchAppraisalConfirm();
	}
	else
	{
		UE_LOG(LogSaoVR, Warning, TEXT("SaoMenuAppraisalConfirm: open the menu first"));
	}
}

void USaoVRMenuComponent::SaoMenuDistance(float DistanceCm)
{
	if (!MenuActor)
	{
		EnsureMenuActor();
	}
	if (MenuActor)
	{
		MenuActor->OpenDistanceCm = FMath::Clamp(DistanceCm, 30.0f, 500.0f);
		UE_LOG(LogSaoVR, Log, TEXT("menu distance set to %.0f cm"), MenuActor->OpenDistanceCm);
	}
}

// ==========================================================================
//  Отладка жеста меню без шлема
// ==========================================================================

void USaoVRMenuComponent::SaoMenuSwipeTest()
{
	if (!MenuGesture)
	{
		UE_LOG(LogSaoVR, Error, TEXT("menu swipe test: gesture component is missing"));
		return;
	}

	const bool bVisible = MenuActor && MenuActor->IsMenuVisible();
	UE_LOG(LogSaoVR, Log, TEXT("menu swipe test: synthetic 25 cm down, menu now %s"),
		bVisible ? TEXT("visible (СЃРІР°Р№Рї РѕС‚РєСЂС‹С‚С‹Р№ РЅРµ Р·Р°РєСЂС‹РІР°РµС‚ вЂ” СЌС‚Рѕ РїСЂРѕРІРµСЂРєР° РїСЂР°РІРёР»Р°)") : TEXT("hidden (СЃРІР°Р№Рї РґРѕР»Р¶РµРЅ РѕС‚РєСЂС‹С‚СЊ)"));
	MenuGesture->DebugRunSwipeTest();
}

void USaoVRMenuComponent::SaoMenuStatus()
{
	UE_LOG(LogSaoVR, Log, TEXT("menu status: visible=%d closing=%d"),
		(MenuActor && MenuActor->IsMenuVisible()) ? 1 : 0,
		(MenuActor && MenuActor->IsMenuClosing()) ? 1 : 0);

	if (MenuActor && MenuActor->IsMenuVisible())
	{
		const float Distance = FVector::Dist2D(GetMenuEyeTransform().GetLocation(),
			MenuActor->GetActorLocation());
		UE_LOG(LogSaoVR, Log,
			TEXT("menu distance: now %.0f cm, opened at %.0f cm, closes at +%.0f cm"),
			Distance, MenuActor->GetOpenEyeDistanceCm(), MenuActor->CloseDistanceCm);
		UE_LOG(LogSaoVR, Log, TEXT("menu hover: button=%d sub=%d slot=%d"),
			MenuActor->GetHoverIndex(), MenuActor->GetSubHoverIndex(), MenuActor->GetHoverSlot());
	}

	UE_LOG(LogSaoVR, Log, TEXT("menu gesture: %s"),
		MenuGesture ? *MenuGesture->DescribeState() : TEXT("component missing"));
}

void USaoVRMenuComponent::SaoMenuCloseDistance(float DistanceCm)
{
	if (!MenuActor)
	{
		EnsureMenuActor();
	}
	if (MenuActor)
	{
		MenuActor->CloseDistanceCm = FMath::Clamp(DistanceCm, 10.0f, 500.0f);
		UE_LOG(LogSaoVR, Log, TEXT("menu close distance set to %.0f cm"), MenuActor->CloseDistanceCm);
	}
}

void USaoVRMenuComponent::SaoMenuDistanceTest()
{
	if (!MenuActor || !MenuActor->IsMenuVisible())
	{
		UE_LOG(LogSaoVR, Warning,
			TEXT("menu distance test: open the menu first (SaoMenuSwipeTest)"));
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Имитируем отход: меню считает расстояние до глаз плюс CloseDistanceCm + 10 см.
	// Так проверяется именно правило закрытия, без телепорта пешки.
	MenuActor->DebugExtraDistanceCm = MenuActor->CloseDistanceCm + 10.0f;
	UE_LOG(LogSaoVR, Log, TEXT("menu distance test: simulating %.0f cm away"),
		MenuActor->DebugExtraDistanceCm);

	World->GetTimerManager().ClearTimer(DistanceTestTimer);
	World->GetTimerManager().SetTimer(DistanceTestTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (!MenuActor)
		{
			return;
		}
		MenuActor->DebugExtraDistanceCm = 0.0f;
		UE_LOG(LogSaoVR, Log, TEXT("menu distance test: %s"),
			MenuActor->IsMenuVisible() ? TEXT("FAIL (РјРµРЅСЋ РЅРµ Р·Р°РєСЂС‹Р»РѕСЃСЊ)") : TEXT("PASS (РјРµРЅСЋ Р·Р°РєСЂС‹Р»РѕСЃСЊ)"));
	}), 0.6f, false);
}

// ==========================================================================
//  Демо-цикл меню без шлема (для записи видео)
// ==========================================================================

void USaoVRMenuComponent::StartFlatPreviewDemo()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Без шлема жест-свайп проверить нечем, поэтому включаем демо-цикл специально
	// для записи видео: меню раскрывается само, все кружки по очереди «нажимаются»,
	// затем меню сворачивается и раскрывается заново.
	// Цикл повторяется, а первый проход начинается с задержкой — так окно PIE успевает
	// выйти на передний план, и запись не зависит от момента старта.
	struct FDemoStep
	{
		float Time = 0.0f;    // секунды от начала прохода
		int32 Kind = 0;       // 0 = открыть, 1 = нажать кружок, 2 = свернуть
		int32 Button = 0;     // 1..5 для нажатия
	};
	// Время шага считается от начала прохода. Шаг с Time <= 0 выполняется сразу:
	// SetTimer с нулевой задержкой менеджер таймеров молча игнорирует, и первое
	// «открыть» раньше вообще не срабатывало.
	// Kind: 0 открыть, 1 нажать, 2 свернуть, 3 навести палец (Button 0 — убрать палец).
	static const FDemoStep DemoSteps[] = {
		{0.0f, 0, 0},
		{2.00f, 3, 1}, {2.55f, 1, 1}, {3.10f, 3, 0},
		{3.30f, 3, 2}, {3.85f, 1, 2}, {4.40f, 3, 0},
		{4.60f, 3, 3}, {5.15f, 1, 3}, {5.70f, 3, 0},
		{5.90f, 3, 4}, {6.45f, 1, 4}, {7.00f, 3, 0},
		{7.20f, 3, 5}, {7.75f, 1, 5}, {8.30f, 3, 0},
		{9.30f, 2, 0},
	};

	auto RunStep = [this](const FDemoStep& Step)
	{
		if (!MenuActor && Step.Kind != 0)
		{
			return;
		}

		switch (Step.Kind)
		{
		case 0:
			if (ASaoVRMenuActor* Menu = EnsureMenuActor())
			{
				Menu->OpenMenu(GetMenuEyeTransform(), TEXT("flat preview demo"));
			}
			break;
		case 1:
			MenuActor->DebugTouchButton(Step.Button);
			break;
		case 3:
			if (Step.Button == 0)
			{
				MenuActor->ClearDebugHover();
			}
			else
			{
				MenuActor->DebugHoverButton(Step.Button);
			}
			break;
		default:
			MenuActor->CloseMenu(TEXT("flat preview demo"));
			break;
		}
	};

	World->GetTimerManager().ClearTimer(DemoCycleTimer);
	for (FTimerHandle& Handle : DemoStepTimers)
	{
		World->GetTimerManager().ClearTimer(Handle);
	}
	DemoStepTimers.Reset();

	World->GetTimerManager().SetTimer(DemoCycleTimer, FTimerDelegate::CreateWeakLambda(this, [this, RunStep]()
	{
		UWorld* CurrentWorld = GetWorld();
		if (!CurrentWorld)
		{
			return;
		}
		FTimerManager& TimerManager = CurrentWorld->GetTimerManager();
		for (FTimerHandle& Handle : DemoStepTimers)
		{
			TimerManager.ClearTimer(Handle);
		}
		DemoStepTimers.Reset();
		DemoStepTimers.Reserve(UE_ARRAY_COUNT(DemoSteps));

		for (const FDemoStep& Step : DemoSteps)
		{
			if (Step.Time <= 0.0f)
			{
				RunStep(Step);
				continue;
			}

			FTimerHandle& DemoHandle = DemoStepTimers.AddDefaulted_GetRef();
			const FDemoStep Captured = Step;
			TimerManager.SetTimer(DemoHandle,
				FTimerDelegate::CreateWeakLambda(this, [RunStep, Captured]()
				{
					RunStep(Captured);
				}), Captured.Time, false);
		}
	}), 12.0f, true, 8.0f);
}