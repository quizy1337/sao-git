// Copyright Epic Games, Inc. All Rights Reserved.

#include "VR/SaoVRInputComponent.h"

#include "SaoVRLog.h"
#include "VRPlayerPawn.h"
#include "Menu/SaoVRMenuComponent.h"
#include "VR/SaoVRHandsComponent.h"

#include "Components/InputComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputDeveloperSettings.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputTriggers.h"

namespace
{
	/**
	 * Порог активации для осевого действия: UInputTriggerDown переводит действие в
	 * активное состояние только когда |ось| >= порога. Порог живёт в триггере
	 * (UInputTrigger::ActuationThreshold), у самого UInputAction такого поля нет.
	 * Без явного триггера по умолчанию работает Down с порогом 0.5 — это значит,
	 * что Triggered приходит только при отклонении больше половины (мелкое движение
	 * стика не видно вообще), а между событиями значение «повисает». Для локомоции
	 * порог ставим 0: тогда Triggered приходит каждый кадр с реальным значением оси
	 * (плавная скорость от наклона), а Completed — ровно когда стик лёг в ноль.
	 */
	void AddDownTrigger(UInputAction* Action, float Threshold)
	{
		UInputTriggerDown* Trigger = NewObject<UInputTriggerDown>(Action);
		Trigger->ActuationThreshold = Threshold;
		Action->Triggers.Add(Trigger);
	}

	/**
	 * UE 5.8, OpenXR: пока в проекте задан хотя бы один Default Mapping Context,
	 * плагин OpenXR собирает action-сеты только из них (BuildEnhancedActions) и
	 * вообще не публикует сырые XR-клавиши. Созданный в рантайме IMC в таком
	 * режиме стиков не получит никогда — проверить и честно сказать в лог.
	 */
	bool IsOpenXREnhancedInputPathActive()
	{
		const UEnhancedInputDeveloperSettings* Settings = GetDefault<UEnhancedInputDeveloperSettings>();
		return Settings
			&& Settings->bEnableDefaultMappingContexts
			&& Settings->DefaultMappingContexts.Num() > 0;
	}
}

USaoVRInputComponent::USaoVRInputComponent()
{
	// Тикает пешка: компонент только принимает события и хранит состояние стиков.
	PrimaryComponentTick.bCanEverTick = false;
}

void USaoVRInputComponent::Init(AVRPlayerPawn* InPawn)
{
	// Владелец — запасной путь: SetupPlayerInputComponent может прийти раньше
	// BeginPlay пешки (PawnClientRestart), и тогда Init ещё не вызван.
	Pawn = InPawn ? InPawn : Cast<AVRPlayerPawn>(GetOwner());
}

void USaoVRInputComponent::EnsurePawn()
{
	if (!Pawn)
	{
		Pawn = Cast<AVRPlayerPawn>(GetOwner());
	}
}

void USaoVRInputComponent::EnsureMapping()
{
	if (VRMapping)
	{
		return;
	}

	// Без ассетов: IMC и действия создаются в памяти. Клавиши — OpenXR (Oculus Touch).
	VRMapping = NewObject<UInputMappingContext>(this, TEXT("IMC_VR_Runtime"));

	MoveForwardAction = NewObject<UInputAction>(VRMapping, TEXT("IA_MoveForward"));
	MoveForwardAction->ValueType = EInputActionValueType::Axis1D;
	AddDownTrigger(MoveForwardAction, 0.0f);
	VRMapping->MapKey(MoveForwardAction, EKeys::OculusTouch_Left_Thumbstick_Y);

	MoveRightAction = NewObject<UInputAction>(VRMapping, TEXT("IA_MoveRight"));
	MoveRightAction->ValueType = EInputActionValueType::Axis1D;
	AddDownTrigger(MoveRightAction, 0.0f);
	VRMapping->MapKey(MoveRightAction, EKeys::OculusTouch_Left_Thumbstick_X);

	TurnAction = NewObject<UInputAction>(VRMapping, TEXT("IA_Turn"));
	TurnAction->ValueType = EInputActionValueType::Axis1D;
	AddDownTrigger(TurnAction, 0.0f);
	VRMapping->MapKey(TurnAction, EKeys::OculusTouch_Right_Thumbstick_X);

	// Поза свайпа меню: грип зажат (порог 0.6), триггер не тронут (порог 0.25).
	// Порог в Enhanced Input живёт не в самом действии, а в триггере: UInputTriggerDown
	// с ActuationThreshold = «действие считается активированным только выше порога».
	// Поэтому в коде нет сравнений с «сырыми» осями — движок сам решает, когда
	// действие стало активным, а пешка только слушает Started/Completed.
	MenuGripAction = NewObject<UInputAction>(VRMapping, TEXT("IA_MenuGrip"));
	MenuGripAction->ValueType = EInputActionValueType::Axis1D;
	AddDownTrigger(MenuGripAction, 0.6f);
	VRMapping->MapKey(MenuGripAction, EKeys::OculusTouch_Left_Grip_Axis);
	VRMapping->MapKey(MenuGripAction, EKeys::OculusTouch_Right_Grip_Axis);

	MenuTriggerAction = NewObject<UInputAction>(VRMapping, TEXT("IA_MenuTrigger"));
	MenuTriggerAction->ValueType = EInputActionValueType::Axis1D;
	AddDownTrigger(MenuTriggerAction, 0.25f);
	VRMapping->MapKey(MenuTriggerAction, EKeys::OculusTouch_Left_Trigger_Axis);
	VRMapping->MapKey(MenuTriggerAction, EKeys::OculusTouch_Right_Trigger_Axis);

	// ---------------------------------------------------------- поза кистей
	// Порт шаблонного IMC_Hands (VR Template) в runtime-IMC: те же IA_Hand_* и те же
	// клавиши, но без ассетов ввода. Порог 0, чтобы поза была аналоговой (как у
	// локомотива): Triggered приходит каждый кадр с реальным значением оси,
	// Completed — ровно когда ось легла в ноль. У шаблона порог по умолчанию 0.5,
	// из-за чего кисть прыгала из покоя сразу в половину сжатия.
	// PICO-клавиши не дублируем: они объявлены плагином PICOController, а не
	// InputCore, а на Quest через Link/OpenXR работают OculusTouch-клавиши.
	auto MakeHandAction = [this](const TCHAR* Name)
	{
		UInputAction* Action = NewObject<UInputAction>(VRMapping, Name);
		Action->ValueType = EInputActionValueType::Axis1D;
		AddDownTrigger(Action, 0.0f);
		return Action;
	};

	// Грип → сгиб среднего/безымянного/мизинца. У шаблона PoseAlphaGrasp — это
	// полный кулак (гнёт и указательный), поэтому грип ведём в позу Point: у неё
	// указательный выпрямлен, а три пальца согнуты — ровно требуемая изоляция.
	HandGraspLeftAction = MakeHandAction(TEXT("IA_Hand_Grasp_Left"));
	VRMapping->MapKey(HandGraspLeftAction, EKeys::OculusTouch_Left_Grip_Axis);
	VRMapping->MapKey(HandGraspLeftAction, EKeys::ValveIndex_Left_Grip_Axis);
	VRMapping->MapKey(HandGraspLeftAction, EKeys::Vive_Left_Grip_Click);

	HandGraspRightAction = MakeHandAction(TEXT("IA_Hand_Grasp_Right"));
	VRMapping->MapKey(HandGraspRightAction, EKeys::OculusTouch_Right_Grip_Axis);
	VRMapping->MapKey(HandGraspRightAction, EKeys::ValveIndex_Right_Grip_Axis);
	VRMapping->MapKey(HandGraspRightAction, EKeys::Vive_Right_Grip_Click);

	// Триггер → сгиб ТОЛЬКО указательного (PoseAlphaIndexCurl, слой поверх позы).
	HandIndexCurlLeftAction = MakeHandAction(TEXT("IA_Hand_IndexCurl_Left"));
	VRMapping->MapKey(HandIndexCurlLeftAction, EKeys::OculusTouch_Left_Trigger_Axis);
	VRMapping->MapKey(HandIndexCurlLeftAction, EKeys::ValveIndex_Left_Trigger_Axis);
	VRMapping->MapKey(HandIndexCurlLeftAction, EKeys::Vive_Left_Trigger_Axis);

	HandIndexCurlRightAction = MakeHandAction(TEXT("IA_Hand_IndexCurl_Right"));
	VRMapping->MapKey(HandIndexCurlRightAction, EKeys::OculusTouch_Right_Trigger_Axis);
	VRMapping->MapKey(HandIndexCurlRightAction, EKeys::ValveIndex_Right_Trigger_Axis);
	VRMapping->MapKey(HandIndexCurlRightAction, EKeys::Vive_Right_Trigger_Axis);

	// Касание кнопок/стика → поза «большой палец вверх» (PoseAlphaThumbUp).
	// В шаблоне инверсия: 0 при касании, 1 когда палец отпущен.
	HandThumbUpLeftAction = MakeHandAction(TEXT("IA_Hand_ThumbUp_Left"));
	VRMapping->MapKey(HandThumbUpLeftAction, EKeys::OculusTouch_Left_X_Touch);
	VRMapping->MapKey(HandThumbUpLeftAction, EKeys::OculusTouch_Left_Y_Touch);
	VRMapping->MapKey(HandThumbUpLeftAction, EKeys::OculusTouch_Left_Thumbstick_Touch);
	VRMapping->MapKey(HandThumbUpLeftAction, EKeys::ValveIndex_Left_Trackpad_Touch);
	VRMapping->MapKey(HandThumbUpLeftAction, EKeys::Vive_Left_Trackpad_Touch);

	HandThumbUpRightAction = MakeHandAction(TEXT("IA_Hand_ThumbUp_Right"));
	VRMapping->MapKey(HandThumbUpRightAction, EKeys::OculusTouch_Right_A_Touch);
	VRMapping->MapKey(HandThumbUpRightAction, EKeys::OculusTouch_Right_B_Touch);
	VRMapping->MapKey(HandThumbUpRightAction, EKeys::OculusTouch_Right_Thumbstick_Touch);
	VRMapping->MapKey(HandThumbUpRightAction, EKeys::ValveIndex_Right_Trackpad_Touch);
	VRMapping->MapKey(HandThumbUpRightAction, EKeys::Vive_Right_Trackpad_Touch);

	// Клавиатурный дубль тех же действий: ходьбу и поворот можно проверить в PIE
	// без шлема (и на десктопе игра остаётся управляемой). S/A/Q — с негативом.
	auto MapKeyWithOptionalNegate = [this](UInputAction* Action, const FKey& Key, bool bNegate)
	{
		FEnhancedActionKeyMapping& Mapping = VRMapping->MapKey(Action, Key);
		if (bNegate)
		{
			Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(VRMapping));
		}
	};
	MapKeyWithOptionalNegate(MoveForwardAction, EKeys::W, false);
	MapKeyWithOptionalNegate(MoveForwardAction, EKeys::S, true);
	MapKeyWithOptionalNegate(MoveRightAction, EKeys::D, false);
	MapKeyWithOptionalNegate(MoveRightAction, EKeys::A, true);
	MapKeyWithOptionalNegate(TurnAction, EKeys::E, false);
	MapKeyWithOptionalNegate(TurnAction, EKeys::Q, true);

	UE_LOG(LogSaoVR, Log,
		TEXT("VR pawn: input mapping '%s' created: left stick = walk (X/Y), right stick X = turn, WASD/QE = keyboard fallback"),
		*VRMapping->GetName());
}

void USaoVRInputComponent::AddMappingContextToLocalPlayer()
{
	if (!Pawn || !VRMapping)
	{
		return;
	}

	APlayerController* PC = Cast<APlayerController>(Pawn->GetController());
	if (!PC)
	{
		return;
	}

	ULocalPlayer* LP = PC->GetLocalPlayer();
	if (!LP)
	{
		return;
	}

	UEnhancedInputLocalPlayerSubsystem* Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	if (!Subsystem)
	{
		return;
	}

	// Шаблонный IMC_Default (если его всё-таки кто-то подключил) снимаем:
	// его IA_Move висит на ПРАВОМ стике через модификатор XAxisPositiveOnly
	// (только вперёд), с нашей раскладкой это лишний источник ввода.
	UInputMappingContext* TemplateContext = LoadObject<UInputMappingContext>(nullptr,
		TEXT("/Game/XRFramework/Input/IMC_Default.IMC_Default"));
	int32 FoundTemplatePriority = 0;
	if (TemplateContext && Subsystem->HasMappingContext(TemplateContext, FoundTemplatePriority))
	{
		Subsystem->RemoveMappingContext(TemplateContext);
		UE_LOG(LogSaoVR, Log, TEXT("VR pawn: С€Р°Р±Р»РѕРЅРЅС‹Р№ IMC_Default СЃРЅСЏС‚ (РµРіРѕ IA_Move РЅР° РїСЂР°РІРѕРј СЃС‚РёРєРµ)"));
	}

	Subsystem->AddMappingContext(VRMapping, /*Priority=*/10);
	UE_LOG(LogSaoVR, Log, TEXT("VR pawn: mapping context '%s' added to local player (priority 10)"),
		*VRMapping->GetName());

	// Честная диагностика пути XR-ввода: на enhanced-пути runtime-IMC
	// стиков не получит, и это видно по логу, а не по «не работает».
	if (IsOpenXREnhancedInputPathActive())
	{
		UE_LOG(LogSaoVR, Warning,
			TEXT("VR pawn: OpenXR РЅР° enhanced-РїСѓС‚Рё (Default Mapping Contexts РЅРµ РїСѓСЃС‚) вЂ” runtime-IMC СЃС‚РёРєРё РќР• РїРѕР»СѓС‡РёС‚. "
			     "РќСѓР¶РЅРѕ РѕС‡РёСЃС‚РёС‚СЊ DefaultMappingContexts РІ Config/DefaultInput.ini (РєРѕРјРјРµРЅС‚Р°СЂРёР№ РІ СЃРµРєС†РёРё EnhancedInputDeveloperSettings)"));
	}
	else
	{
		UE_LOG(LogSaoVR, Log,
			TEXT("VR pawn: OpenXR РЅР° legacy-РїСѓС‚Рё (СЃС‹СЂС‹Рµ XR-РєР»Р°РІРёС€Рё) вЂ” СЃС‚РёРєРё РёРґСѓС‚ РІ runtime-IMC"));
	}
}

void USaoVRInputComponent::SetupInput(UInputComponent* PlayerInputComponent)
{
	EnsurePawn();
	EnsureMapping();

	if (!PlayerInputComponent)
	{
		return;
	}

	AddMappingContextToLocalPlayer();
	BindActions(PlayerInputComponent);
}

void USaoVRInputComponent::ResetInputState()
{
	ForwardInput = 0.0f;
	RightInput = 0.0f;
	TurnInput = 0.0f;

	// Флаги свайпа живут в меню: сбрасываем через его же API, чтобы поза
	// «грип зажат, триггер не тронут» пересчиталась тем же путём, что и всегда.
	if (USaoVRMenuComponent* Menu = Pawn ? Pawn->GetMenu() : nullptr)
	{
		Menu->SetGripHeld(false);
		Menu->SetTriggerHeld(false);
	}

	// Сбрасываем оси грипа и курка, чтобы предохранитель скиллов не залипал после смерти/блокировки ввода.
	if (USaoVRHandsComponent* Hands = Pawn ? Pawn->GetHands() : nullptr)
	{
		Hands->SetGripAlpha(EControllerHand::Left, 0.0f);
		Hands->SetGripAlpha(EControllerHand::Right, 0.0f);
		Hands->SetIndexCurl(EControllerHand::Left, 0.0f);
		Hands->SetIndexCurl(EControllerHand::Right, 0.0f);
	}
}

void USaoVRInputComponent::BindActions(UInputComponent* PlayerInputComponent)
{
	UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!EIC)
	{
		UE_LOG(LogSaoVR, Error, TEXT("VR pawn: input component is not EnhancedInputComponent"));
		return;
	}

	EIC->BindAction(MoveForwardAction, ETriggerEvent::Triggered, this, &USaoVRInputComponent::OnMoveForward);
	EIC->BindAction(MoveForwardAction, ETriggerEvent::Completed, this, &USaoVRInputComponent::OnMoveForward);
	EIC->BindAction(MoveRightAction, ETriggerEvent::Triggered, this, &USaoVRInputComponent::OnMoveRight);
	EIC->BindAction(MoveRightAction, ETriggerEvent::Completed, this, &USaoVRInputComponent::OnMoveRight);
	EIC->BindAction(TurnAction, ETriggerEvent::Triggered, this, &USaoVRInputComponent::OnTurn);
	// Completed обязателен: без него последнее значение оси остаётся в силе
	// после отпускания стика, и пешка продолжает крутиться «по льду».
	EIC->BindAction(TurnAction, ETriggerEvent::Completed, this, &USaoVRInputComponent::OnTurn);

	// Свайп меню: Started/Completed приходят по пересечению порога активации,
	// то есть «грип зажат» и «триггер тронут» считает сам Enhanced Input.
	EIC->BindAction(MenuGripAction, ETriggerEvent::Started, this, &USaoVRInputComponent::OnMenuGripStarted);
	EIC->BindAction(MenuGripAction, ETriggerEvent::Completed, this, &USaoVRInputComponent::OnMenuGripCompleted);
	EIC->BindAction(MenuTriggerAction, ETriggerEvent::Started, this, &USaoVRInputComponent::OnMenuTriggerStarted);
	EIC->BindAction(MenuTriggerAction, ETriggerEvent::Completed, this, &USaoVRInputComponent::OnMenuTriggerCompleted);

	// Поза кистей: порт нод SetPoseAlpha* из шаблонного BP_XRPawn, но с изоляцией
	// пальцев по требованию: грип гнёт средний/безымянный/мизинец (поза Point,
	// указательный прямой), триггер гнёт только указательный (IndexCurl).
	// Обе оси аналоговые: Triggered каждый кадр, Completed/Canceled — в ноль.
	auto BindHandAxisAction = [this, EIC](UInputAction* Action, EControllerHand Hand)
	{
		if (!Action)
		{
			return;
		}
		EIC->BindAction(Action, ETriggerEvent::Triggered, this,
			&USaoVRInputComponent::OnHandIndexCurlAxis, Hand);
		EIC->BindAction(Action, ETriggerEvent::Completed, this,
			&USaoVRInputComponent::OnHandIndexCurlAxis, Hand);
		EIC->BindAction(Action, ETriggerEvent::Canceled, this,
			&USaoVRInputComponent::OnHandIndexCurlAxis, Hand);
	};

	auto BindHandTouchAction = [this, EIC](UInputAction* Action, EControllerHand Hand)
	{
		if (!Action)
		{
			return;
		}
		EIC->BindAction(Action, ETriggerEvent::Started, this,
			&USaoVRInputComponent::OnHandThumbUp, Hand, 0.0f);
		EIC->BindAction(Action, ETriggerEvent::Canceled, this,
			&USaoVRInputComponent::OnHandThumbUp, Hand, 0.0f);
		EIC->BindAction(Action, ETriggerEvent::Completed, this,
			&USaoVRInputComponent::OnHandThumbUp, Hand, 1.0f);
	};

	BindHandAxisAction(HandIndexCurlLeftAction, EControllerHand::Left);
	BindHandAxisAction(HandIndexCurlRightAction, EControllerHand::Right);
	BindHandTouchAction(HandThumbUpLeftAction, EControllerHand::Left);
	BindHandTouchAction(HandThumbUpRightAction, EControllerHand::Right);

	// Грип не идёт в AnimBP: три пальца гнутся процедурно на видимой кисти.
	if (HandGraspLeftAction)
	{
		EIC->BindAction(HandGraspLeftAction, ETriggerEvent::Triggered, this,
			&USaoVRInputComponent::OnHandGripAxis, EControllerHand::Left);
		EIC->BindAction(HandGraspLeftAction, ETriggerEvent::Completed, this,
			&USaoVRInputComponent::OnHandGripReset, EControllerHand::Left);
		EIC->BindAction(HandGraspLeftAction, ETriggerEvent::Canceled, this,
			&USaoVRInputComponent::OnHandGripReset, EControllerHand::Left);
	}
	if (HandGraspRightAction)
	{
		EIC->BindAction(HandGraspRightAction, ETriggerEvent::Triggered, this,
			&USaoVRInputComponent::OnHandGripAxis, EControllerHand::Right);
		EIC->BindAction(HandGraspRightAction, ETriggerEvent::Completed, this,
			&USaoVRInputComponent::OnHandGripReset, EControllerHand::Right);
		EIC->BindAction(HandGraspRightAction, ETriggerEvent::Canceled, this,
			&USaoVRInputComponent::OnHandGripReset, EControllerHand::Right);
	}

	// Шаблонные IA_Move/IA_Turn больше не биндим: они Axis1D с модификатором
	// XAxisPositiveOnly и живут за счёт Default Mapping Contexts, а этот путь
	// в проекте отключён (см. Config/DefaultInput.ini). Наши действия выше.
	UE_LOG(LogSaoVR, Log,
		TEXT("VR pawn: actions bound (EnhancedInput): move F/R, turn, menu grip/trigger, hands grip(3 fingers)/trigger(index)/thumb"));

	// Клавиатурный путь меню: работает и в PIE без шлема, и на десктопе.
	if (USaoVRMenuComponent* Menu = Pawn ? Pawn->GetMenu() : nullptr)
	{
		if (Menu->AreDebugMenuKeysEnabled())
		{
			PlayerInputComponent->BindKey(Menu->GetMenuToggleKey(), IE_Pressed,
				Menu, &USaoVRMenuComponent::HandleDebugToggleKey);
			for (const FKey& Key : { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five })
			{
				PlayerInputComponent->BindKey(Key, IE_Pressed,
					Menu, &USaoVRMenuComponent::HandleDebugTouchKey);
			}
		}
	}

	// Прыжок — кнопка A правого контроллера (EKeys::OculusTouch_Right_A_Click,
	// InputCoreTypes.cpp). На legacy-пути XR (Config/DefaultInput.ini) кнопки
	// приходят обычными нажатиями клавиш, поэтому хватает BindKey, как у
	// отладочных клавиш выше. Space — тот же обработчик для проверки в PIE без шлема.
	// Когда ввод переедет на ассетные IMC, прыжок переедет туда же одной строкой.
	if (AVRPlayerPawn* RawPawn = Pawn.Get())
	{
		PlayerInputComponent->BindKey(EKeys::OculusTouch_Right_A_Click, IE_Pressed,
			RawPawn, &AVRPlayerPawn::HandleJumpKey);
		PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Pressed,
			RawPawn, &AVRPlayerPawn::HandleJumpKey);
	}
}

void USaoVRInputComponent::OnMoveForward(const FInputActionValue& Value)
{
	const float Axis = Value.Get<float>();
	ForwardInput = FMath::Abs(Axis) > StickDeadZone ? Axis : 0.0f;

	// Диагностика: видно в логе, доходит ли ось до пешки.
	static float LastForwardLogged = 0.0f;
	if (FMath::Abs(Axis - LastForwardLogged) > 0.2f)
	{
		LastForwardLogged = Axis;
		UE_LOG(LogSaoVR, Log, TEXT("input: move axis %.2f"), Axis);
	}
}

void USaoVRInputComponent::OnMoveRight(const FInputActionValue& Value)
{
	const float Axis = Value.Get<float>();
	RightInput = FMath::Abs(Axis) > StickDeadZone ? Axis : 0.0f;

	static float LastRightLogged = 0.0f;
	if (FMath::Abs(Axis - LastRightLogged) > 0.2f)
	{
		LastRightLogged = Axis;
		UE_LOG(LogSaoVR, Log, TEXT("input: strafe axis %.2f"), Axis);
	}
}

void USaoVRInputComponent::OnTurn(const FInputActionValue& Value)
{
	const float Axis = Value.Get<float>();
	TurnInput = FMath::Abs(Axis) > StickDeadZone ? Axis : 0.0f;

	static float LastTurnLogged = 0.0f;
	if (FMath::Abs(Axis - LastTurnLogged) > 0.2f)
	{
		LastTurnLogged = Axis;
		UE_LOG(LogSaoVR, Log, TEXT("input: turn axis %.2f"), Axis);
	}
}

void USaoVRInputComponent::OnMenuGripStarted(const FInputActionValue& Value)
{
	if (USaoVRMenuComponent* Menu = Pawn ? Pawn->GetMenu() : nullptr)
	{
		Menu->SetGripHeld(true);
	}
}

void USaoVRInputComponent::OnMenuGripCompleted(const FInputActionValue& Value)
{
	if (USaoVRMenuComponent* Menu = Pawn ? Pawn->GetMenu() : nullptr)
	{
		Menu->SetGripHeld(false);
	}
}

void USaoVRInputComponent::OnMenuTriggerStarted(const FInputActionValue& Value)
{
	if (USaoVRMenuComponent* Menu = Pawn ? Pawn->GetMenu() : nullptr)
	{
		Menu->SetTriggerHeld(true);
	}
}

void USaoVRInputComponent::OnMenuTriggerCompleted(const FInputActionValue& Value)
{
	if (USaoVRMenuComponent* Menu = Pawn ? Pawn->GetMenu() : nullptr)
	{
		Menu->SetTriggerHeld(false);
	}
}

void USaoVRInputComponent::OnHandGripAxis(const FInputActionValue& Value, EControllerHand Hand)
{
	if (USaoVRHandsComponent* Hands = Pawn ? Pawn->GetHands() : nullptr)
	{
		Hands->SetGripAlpha(Hand, Value.Get<float>());
	}
}

void USaoVRInputComponent::OnHandGripReset(const FInputActionValue& Value, EControllerHand Hand)
{
	if (USaoVRHandsComponent* Hands = Pawn ? Pawn->GetHands() : nullptr)
	{
		Hands->SetGripAlpha(Hand, 0.0f);
	}
}

void USaoVRInputComponent::OnHandIndexCurlAxis(const FInputActionValue& Value, EControllerHand Hand)
{
	if (USaoVRHandsComponent* Hands = Pawn ? Pawn->GetHands() : nullptr)
	{
		Hands->SetIndexCurl(Hand, Value.Get<float>());
	}
}

void USaoVRInputComponent::OnHandThumbUp(const FInputActionValue& Value, EControllerHand Hand, float Constant)
{
	if (USaoVRHandsComponent* Hands = Pawn ? Pawn->GetHands() : nullptr)
	{
		Hands->SetThumbUp(Hand, Constant);
	}
}

