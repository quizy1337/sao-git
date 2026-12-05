// Copyright Epic Games, Inc. All Rights Reserved.

#include "VR/SaoVRHandsComponent.h"

#include "Animation/AnimInstance.h"
#include "Camera/CameraComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "HeadMountedDisplayTypes.h"
#include "IHeadMountedDisplay.h"
#include "IXRTrackingSystem.h"
#include "Menu/SaoMenuHandGestureComponent.h"
#include "Menu/SaoVRMenuActor.h"
#include "Menu/SaoVRMenuComponent.h"
#include "Misc/ConfigCacheIni.h"
#include "MotionControllerComponent.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoWeaponActor.h"
#include "UObject/UnrealType.h"
#include "SaoVRLog.h"
#include "VRPlayerPawn.h"

namespace
{
	/**
	 * AnimBP шаблона (ABP_MannequinsXR) — обычный Blueprint, поэтому его позы
	 * (PoseAlphaGrasp / PoseAlphaIndexCurl / PoseAlphaPoint / PoseAlphaThumbUp)
	 * доступны только по имени. Пишем их через рефлексию — ровно те значения,
	 * какие шаблонный BP_XRPawn ставил нодами SetPoseAlpha*.
	 */
	bool SetAnimFloatByName(UAnimInstance* AnimInstance, FName PropertyName, float Value)
	{
		if (!AnimInstance)
		{
			return false;
		}
		FProperty* Property = AnimInstance->GetClass()->FindPropertyByName(PropertyName);
		if (FFloatProperty* FloatProperty = CastField<FFloatProperty>(Property))
		{
			FloatProperty->SetPropertyValue_InContainer(AnimInstance, Value);
			return true;
		}
		// Часть переменных шаблонного ABP — double (Blueprint Double), а не float.
		if (FDoubleProperty* DoubleProperty = CastField<FDoubleProperty>(Property))
		{
			DoubleProperty->SetPropertyValue_InContainer(AnimInstance, static_cast<double>(Value));
			return true;
		}
		return false;
	}

	bool SetAnimBoolByName(UAnimInstance* AnimInstance, FName PropertyName, bool Value)
	{
		if (!AnimInstance)
		{
			return false;
		}
		if (FBoolProperty* Property = FindFProperty<FBoolProperty>(AnimInstance->GetClass(), PropertyName))
		{
			Property->SetPropertyValue_InContainer(AnimInstance, Value);
			return true;
		}
		return false;
	}

	constexpr const TCHAR* GSaoAllFingerNames[5] = {
		TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky"), TEXT("thumb")
	};

	float DistSegmentToInfiniteLine(const FVector& SegA, const FVector& SegB, const FVector& LineOrigin, const FVector& LineDir)
	{
		const FVector ProjA = SegA - LineOrigin - LineDir * FVector::DotProduct(SegA - LineOrigin, LineDir);
		const FVector ProjB = SegB - LineOrigin - LineDir * FVector::DotProduct(SegB - LineOrigin, LineDir);
		const FVector Closest = FMath::ClosestPointOnSegment(FVector::ZeroVector, ProjA, ProjB);
		return static_cast<float>(Closest.Size());
	}

	float DistSegmentToSegment(const FVector& A0, const FVector& A1, const FVector& B0, const FVector& B1)
	{
		FVector P1 = FVector::ZeroVector;
		FVector P2 = FVector::ZeroVector;
		FMath::SegmentDistToSegmentSafe(A0, A1, B0, B1, P1, P2);
		return static_cast<float>(FVector::Dist(P1, P2));
	}

	/**
	 * Линейный поворот вдоль оси дельты Idle -> Grasp: на [0..1] совпадает со Slerp,
	 * а выше 1.0 позволяет дожать палец чуть сильнее под тонкую рукоять (стилет/рапира).
	 */
	FQuat ComputeJointDeltaRotation(const FVector& Axis, float AngleRad, float Alpha)
	{
		if (Axis.IsNearlyZero() || AngleRad <= KINDA_SMALL_NUMBER || Alpha <= KINDA_SMALL_NUMBER)
		{
			return FQuat::Identity;
		}
		return FQuat(Axis, AngleRad * Alpha).GetNormalized();
	}
}

USaoVRHandsComponent::USaoVRHandsComponent()
{
	// Компонент не тикает сам: покадровый порядок задаёт пешка через TickHands,
	// иначе руки могли бы обновиться уже после чтения кончиков меню.
	PrimaryComponentTick.bCanEverTick = false;

	// Дефолты посадки живут в UPROPERTY выше (порта из конструктора пешки нет:
	// пешка никогда не создавала кисти в конструкторе — только в BeginPlay).
}

void USaoVRHandsComponent::Init(AVRPlayerPawn* InPawn)
{
	if (!InPawn)
	{
		return;
	}

	// Идемпотентно: BeginPlay может прийти второй раз (респавн/пересоздание), а
	// повторный AttachTemplateHands создал бы вторую пару кистей поверх первой.
	if (bHandsAttached && Pawn == InPawn)
	{
		return;
	}

	Pawn = InPawn;

	if (!bHandsAttached)
	{
		bHandsAttached = true;

		// Руки НЕ портируются из sao_UE: берём готовые кисти VR Template (XRMannequins).
		// Здесь только attachment к MotionController, позу кисти ведёт ABP_MannequinsXR,
		// поэтому ручного скраббинга анимации в кадре больше нет.
		AttachTemplateHands();
	}
}

void USaoVRHandsComponent::TickHands(float DeltaSeconds)
{
	if (!Pawn)
	{
		return;
	}

	// Кисти из шаблона: зеркало левой руки и переменные ABP (пока AnimInstance
	// не создан — проверка дешёвая, просто сравнение указателей).
	EnsureHandAnimationSetup();

	// Сначала видимость: скрытую кисть (контроллер не трекается) не нужно
	// копировать и гнуть — это самый дорогой скелетный проход в кадре.
	UpdateHandVisibility();

	// Хват меча: блокировка триггера на держащей руке, решение 5-пальцевого
	// обхвата до поверхности рукояти и плавная посадка ладони.
	UpdateSwordGripState(DeltaSeconds);

	// Видимые кисти: копия позы с AnimBP-источника + процедурный сгиб пальцев.
	UpdateHandGripPose();

	// Базовая + ладонная посадка PoseMesh относительно контроллера.
	ApplyHandPalmOffsets();

	// Панель меню твёрдая: палец упирается в неё и не проходит сквозь кнопки.
	// Сдвигаем кисть ДО того, как отдать кончики в меню, — нажатие видит упор.
	ClampHandsToMenuPanel();

	// Кончики пальцев уже с учётом упора в панель. Порядок: левая, правая кисть;
	// неизвестный кончик пропускается. Отдачу в ASaoVRMenuActor делает
	// USaoVRMenuComponent::UpdateFingertips (пешка зовёт сразу после TickHands),
	// поэтому здесь только собственный буфер компонента — без второго пуша.
	MenuFingertipsBuffer.Reset();

	ASaoVRMenuActor* MenuActor = GetMenuActor();
	if (MenuActor && MenuActor->IsMenuVisible())
	{
		if (USaoMenuHandGestureComponent* MenuGesture = GetMenuGesture())
		{
			for (const EControllerHand Hand : { EControllerHand::Left, EControllerHand::Right })
			{
				FVector TipLocation;
				if (MenuGesture->GetFingertipLocation(Hand, TipLocation))
				{
					MenuFingertipsBuffer.Add(TipLocation);
				}
			}
		}
	}
}

void USaoVRHandsComponent::SetGripAlpha(EControllerHand Hand, float Alpha)
{
	if (!Pawn)
	{
		return;
	}

	// Ввод присылает и ось, и отпускание (Completed приходит как 0.0). Различаем
	// ровно так же, как раньше различались OnHandGripAxis и OnHandGripReset.
	if (Alpha <= KINDA_SMALL_NUMBER)
	{
		OnHandGripReset(Hand);
		return;
	}

	OnHandGripAxis(Alpha, Hand);
}

void USaoVRHandsComponent::SetIndexCurl(EControllerHand Hand, float Alpha)
{
	if (!Pawn)
	{
		return;
	}

	const float Clamped = FMath::Clamp(Alpha, 0.0f, 1.0f);
	if (Hand == EControllerHand::Left)
	{
		HandIndexTriggerLeft = Clamped;
	}
	else
	{
		HandIndexTriggerRight = Clamped;
	}

	// Когда меч в руке — визуально указательный занят хватом, но ось курка сохранена выше для скиллов.
	if (GetHeldWeaponForHand(Hand) != nullptr)
	{
		return;
	}

	OnHandPoseAxis(Clamped, Hand, FName(TEXT("PoseAlphaIndexCurl")));
}

float USaoVRHandsComponent::GetIndexTriggerAlpha(EControllerHand Hand) const
{
	return (Hand == EControllerHand::Left) ? HandIndexTriggerLeft : HandIndexTriggerRight;
}

void USaoVRHandsComponent::SetThumbUp(EControllerHand Hand, float Alpha)
{
	if (!Pawn)
	{
		return;
	}

	const float Clamped = FMath::Clamp(Alpha, 0.0f, 1.0f);
	if (Hand == EControllerHand::Left)
	{
		HandThumbUpLeft = Clamped;
	}
	else
	{
		HandThumbUpRight = Clamped;
	}

	if (GetHeldWeaponForHand(Hand) != nullptr)
	{
		return;
	}

	// Постоянное значение: ввод присылает 0 при касании кнопки/стика и 1 после отпускания.
	OnHandPoseConstant(Clamped, Hand, FName(TEXT("PoseAlphaThumbUp")), Clamped);
}

USkeletalMeshComponent* USaoVRHandsComponent::GetSourceMesh(EControllerHand Hand) const
{
	return FindHandSourceMesh(Hand);
}

UPoseableMeshComponent* USaoVRHandsComponent::GetPoseMesh(EControllerHand Hand) const
{
	return FindHandPoseMesh(Hand);
}

UAnimInstance* USaoVRHandsComponent::GetHandAnimInstance(EControllerHand Hand) const
{
	USkeletalMeshComponent* Source = FindHandSourceMesh(Hand);
	return Source ? Source->GetAnimInstance() : nullptr;
}

void USaoVRHandsComponent::SetHandsVisible(bool bVisible)
{
	// Ровно как ApplyPlayerDeath/RestoreAfterDeath оригинала: с распространением на
	// детей (PoseableMesh держит копию позы, детей у него нет, но флаг сохраняем).
	if (HandLeftMesh)
	{
		HandLeftMesh->SetVisibility(bVisible, true);
	}
	if (HandRightMesh)
	{
		HandRightMesh->SetVisibility(bVisible, true);
	}
}

ASaoVRMenuActor* USaoVRHandsComponent::GetMenuActor() const
{
	if (!Pawn)
	{
		return nullptr;
	}
	USaoVRMenuComponent* Menu = Pawn->GetMenu();
	return Menu ? Menu->GetMenuActor() : nullptr;
}

USaoMenuHandGestureComponent* USaoVRHandsComponent::GetMenuGesture() const
{
	if (!Pawn)
	{
		return nullptr;
	}
	USaoVRMenuComponent* Menu = Pawn->GetMenu();
	return Menu ? Menu->GetMenuGesture() : nullptr;
}

USaoSkillComponent* USaoVRHandsComponent::GetSkillComponent() const
{
	return Pawn ? Pawn->GetSkillComponent() : nullptr;
}

bool USaoVRHandsComponent::IsPawnDead() const
{
	return Pawn ? Pawn->IsPlayerDead() : false;
}

// ==========================================================================
//  Кисти из VR Template (XRMannequins) — только attachment, анимация в ABP
//  Ниже — код, перенесённый из AVRPlayerPawn 1:1 (VRPlayerPawn.cpp 1863–2665):
//  изменена только принадлежность методов и способ доступа к пешке.
// ==========================================================================

void USaoVRHandsComponent::AttachTemplateHands()
{
	USkeletalMesh* HandMeshLeft = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/XRMannequins/Meshes/SKM_MannyXR_left.SKM_MannyXR_left"));
	USkeletalMesh* HandMeshRight = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/XRMannequins/Meshes/SKM_MannyXR_right.SKM_MannyXR_right"));

	// РђРЅРёРјР°С†РёСЏ РєРёСЃС‚Рё С€Р°Р±Р»РѕРЅР°: РїРѕРєРѕР№/РєСѓР»Р°Рє/point Р±РµСЂСѓС‚СЃСЏ РёР· РїРµСЂРµРјРµРЅРЅС‹С… ABP,
	// СЃРІРѕРµРіРѕ РєРѕРґР° Р°РЅРёРјР°С†РёРё СЂСѓРє РїСЂРѕРµРєС‚ РЅРµ СЃРѕРґРµСЂР¶РёС‚ (СЂСѓРєРё РЅРµ РїРѕСЂС‚РёСЂРѕРІР°Р»РёСЃСЊ).
	UClass* HandsAnimClass = LoadClass<UAnimInstance>(nullptr,
		TEXT("/Game/XRMannequins/Meshes/ABP_MannequinsXR.ABP_MannequinsXR_C"));

	UE_LOG(LogSaoVR, Log, TEXT("VR pawn hands (VR Template): L=%s R=%s animBP=%s"),
		HandMeshLeft ? TEXT("ok") : TEXT("missing"),
		HandMeshRight ? TEXT("ok") : TEXT("missing"),
		HandsAnimClass ? TEXT("ok") : TEXT("missing"));

	const bool bHasHmd = GEngine && GEngine->XRSystem.IsValid() &&
		GEngine->XRSystem->GetHMDDevice() && GEngine->XRSystem->GetHMDDevice()->IsHMDConnected();

	// РџРѕРґРіРѕРЅРєР° РїРѕСЃР°РґРєРё Р±РµР· РїРµСЂРµСЃР±РѕСЂРєРё: СЃРµРєС†РёСЏ [SaoVR.Hands] РІ Config/DefaultGame.ini.
	// Р—РЅР°С‡РµРЅРёСЏ С‡РёС‚Р°СЋС‚СЃСЏ РЅР° РєР°Р¶РґС‹Р№ BeginPlay, РїРѕСЌС‚РѕРјСѓ РјРѕР¶РЅРѕ РјРµРЅСЏС‚СЊ Рё РїСЂРѕСЃС‚Рѕ Р·Р°РЅРѕРІРѕ
	// Р·Р°РїСѓСЃРєР°С‚СЊ PIE. Yaw РїРѕ СѓРјРѕР»С‡Р°РЅРёСЋ -90: Сѓ РјРµС€РµР№ С€Р°Р±Р»РѕРЅР° РїР°Р»СЊС†С‹ СЃРјРѕС‚СЂСЏС‚ РїРѕ
	// Р»РѕРєР°Р»СЊРЅРѕР№ +Y, Рё РїСЂРё РЅСѓР»РµРІРѕРј РґРѕРІРѕСЂРѕС‚Рµ РѕР±Рµ РєРёСЃС‚Рё СѓС…РѕРґРёР»Рё РІРїСЂР°РІРѕ.
	float LeftPitch = HandOffsetRotationLeft.Pitch;
	float LeftYaw = HandOffsetRotationLeft.Yaw;
	float LeftRoll = HandOffsetRotationLeft.Roll;
	float RightPitch = HandOffsetRotationRight.Pitch;
	float RightYaw = HandOffsetRotationRight.Yaw;
	float RightRoll = HandOffsetRotationRight.Roll;
	float OffsetX = HandOffsetLocation.X;
	float OffsetY = HandOffsetLocation.Y;
	float OffsetZ = HandOffsetLocation.Z;
	GConfig->GetFloat(TEXT("SaoVR.Hands"), TEXT("LeftPitch"), LeftPitch, GGameIni);
	GConfig->GetFloat(TEXT("SaoVR.Hands"), TEXT("LeftYaw"), LeftYaw, GGameIni);
	GConfig->GetFloat(TEXT("SaoVR.Hands"), TEXT("LeftRoll"), LeftRoll, GGameIni);
	GConfig->GetFloat(TEXT("SaoVR.Hands"), TEXT("RightPitch"), RightPitch, GGameIni);
	GConfig->GetFloat(TEXT("SaoVR.Hands"), TEXT("RightYaw"), RightYaw, GGameIni);
	GConfig->GetFloat(TEXT("SaoVR.Hands"), TEXT("RightRoll"), RightRoll, GGameIni);
	GConfig->GetFloat(TEXT("SaoVR.Hands"), TEXT("OffsetX"), OffsetX, GGameIni);
	GConfig->GetFloat(TEXT("SaoVR.Hands"), TEXT("OffsetY"), OffsetY, GGameIni);
	GConfig->GetFloat(TEXT("SaoVR.Hands"), TEXT("OffsetZ"), OffsetZ, GGameIni);
	HandOffsetRotationLeft = FRotator(LeftPitch, LeftYaw, LeftRoll);
	HandOffsetRotationRight = FRotator(RightPitch, RightYaw, RightRoll);
	HandOffsetLocation = FVector(OffsetX, OffsetY, OffsetZ);

	UE_LOG(LogSaoVR, Log, TEXT("VR pawn hands pose L: pitch=%.1f yaw=%.1f roll=%.1f | R: pitch=%.1f yaw=%.1f roll=%.1f | loc=(%.1f, %.1f, %.1f)"),
		LeftPitch, LeftYaw, LeftRoll, RightPitch, RightYaw, RightRoll, OffsetX, OffsetY, OffsetZ);

	// Р‘РµР· С€Р»РµРјР° РєРёСЃС‚Рё СЃС‚Р°РІРёРј РІ РЅРёР¶РЅРёРµ СѓРіР»С‹ РѕР±Р·РѕСЂР°, РёРЅР°С‡Рµ РѕРЅРё РІРёСЃРµР»Рё Р±С‹ РІ РЅСѓР»Рµ VR-РїСЂРѕСЃС‚СЂР°РЅСЃС‚РІР°.
	const FVector FlatLocationLeft(44.0f, -18.0f, -12.0f);
	const FVector FlatLocationRight(44.0f, 18.0f, -12.0f);
	const FRotator FlatRotation(-45.0f, -90.0f, 0.0f);

	struct FHandSetup
	{
		bool bRight;
		USkeletalMesh* Mesh;
	};

	const FHandSetup Hands[] =
	{
		{false, HandMeshLeft},
		{true,  HandMeshRight},
	};

	for (const FHandSetup& Setup : Hands)
	{
		if (!Setup.Mesh)
		{
			continue;
		}

		USceneComponent* Parent = bHasHmd
			? (Setup.bRight ? StaticCast<USceneComponent*>(Pawn->GetRightController()) : StaticCast<USceneComponent*>(Pawn->GetLeftController()))
			: StaticCast<USceneComponent*>(Pawn->GetVRCamera());

		const FVector HandLocation = bHasHmd ? HandOffsetLocation
			: (Setup.bRight ? FlatLocationRight : FlatLocationLeft);
		const FRotator HandRotation = bHasHmd
			? (Setup.bRight ? HandOffsetRotationRight : HandOffsetRotationLeft)
			: FlatRotation;

		USkeletalMeshComponent* Source = NewObject<USkeletalMeshComponent>(
			Pawn, Setup.bRight ? TEXT("RightHandSource") : TEXT("LeftHandSource"));
		Source->SetMobility(EComponentMobility::Movable);
		Source->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Source->SetGenerateOverlapEvents(false);
		Source->SetCastShadow(false);
		Source->ComponentTags.Add(Setup.bRight ? FName(TEXT("SaoHandSrcR")) : FName(TEXT("SaoHandSrcL")));
		// РљРёСЃС‚СЊ-РёСЃС‚РѕС‡РЅРёРє СЃРєСЂС‹С‚Р°, РЅРѕ Р°РЅРёРјР°С†РёСЏ РґРѕР»Р¶РЅР° С‚РёРєР°С‚СЊ РІСЃРµРіРґР°.
		Source->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		Pawn->AddInstanceComponent(Source);
		Source->RegisterComponent();
		Source->AttachToComponent(Parent, FAttachmentTransformRules::KeepRelativeTransform);
		Source->SetRelativeLocationAndRotation(HandLocation, HandRotation);
		Source->SetSkeletalMeshAsset(Setup.Mesh);
		if (HandsAnimClass)
		{
			Source->SetAnimInstanceClass(HandsAnimClass);
		}
		Source->SetVisibility(false);

		// Р’РёРґРёРјР°СЏ РєРёСЃС‚СЊ: PoseableMesh РєРѕРїРёСЂСѓРµС‚ РїРѕР·Сѓ РёСЃС‚РѕС‡РЅРёРєР° Рё РїРѕРІРµСЂС… РЅРµС‘ РіРЅС‘С‚
		// СЃСЂРµРґРЅРёР№/Р±РµР·С‹РјСЏРЅРЅС‹Р№/РјРёР·РёРЅРµС† РїРѕ РіСЂРёРїСѓ (СѓРєР°Р·Р°С‚РµР»СЊРЅС‹Р№ РІРµРґС‘С‚ AnimBP).
		UPoseableMeshComponent* PoseMesh = NewObject<UPoseableMeshComponent>(
			Pawn, Setup.bRight ? TEXT("RightHandMesh") : TEXT("LeftHandMesh"));
		PoseMesh->SetMobility(EComponentMobility::Movable);
		PoseMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PoseMesh->SetGenerateOverlapEvents(false);
		PoseMesh->SetCastShadow(false);
		PoseMesh->ComponentTags.Add(Setup.bRight ? FName(TEXT("SaoHandR")) : FName(TEXT("SaoHandL")));
		Pawn->AddInstanceComponent(PoseMesh);
		PoseMesh->RegisterComponent();
		PoseMesh->AttachToComponent(Parent, FAttachmentTransformRules::KeepRelativeTransform);
		PoseMesh->SetRelativeLocationAndRotation(HandLocation, HandRotation);
		PoseMesh->SetSkinnedAssetAndUpdate(Setup.Mesh);

		if (Setup.bRight)
		{
			HandRightSourceMesh = Source;
			HandRightMesh = PoseMesh;
			HandRightBaseRel = HandLocation;
		}
		else
		{
			HandLeftSourceMesh = Source;
			HandLeftMesh = PoseMesh;
			HandLeftBaseRel = HandLocation;
		}
	}

	// AnimInstance РѕР±С‹С‡РЅРѕ СЃРѕР·РґР°С‘С‚СЃСЏ РїРѕР·Р¶Рµ (РЅР° РїРµСЂРІРѕРј С‚РёРєРµ Р°РЅРёРјР°С†РёРё), РїРѕСЌС‚РѕРјСѓ
	// Р·РґРµСЃСЊ С‚РѕР»СЊРєРѕ РїРµСЂРІР°СЏ РїРѕРїС‹С‚РєР° вЂ” Tick Р±СѓРґРµС‚ РїРѕРІС‚РѕСЂСЏС‚СЊ, РїРѕРєР° РєРёСЃС‚Рё РЅРµ РіРѕС‚РѕРІС‹.
	EnsureHandAnimationSetup();

	UpdateHandVisibility();
}

void USaoVRHandsComponent::UpdateHandVisibility()
{
	// РЎРјРµСЂС‚СЊ: РєРёСЃС‚Рё СЃРїСЂСЏС‚Р°РЅС‹ РїСЂРµР·РµРЅС‚Р°С†РёРµР№ СЃРјРµСЂС‚Рё, Рё РѕР±С‹С‡РЅС‹Р№ РѕРїСЂРѕСЃ С‚СЂРµРєРёРЅРіР°
	// РЅРµ РґРѕР»Р¶РµРЅ РІРµСЂРЅСѓС‚СЊ РёС… РѕР±СЂР°С‚РЅРѕ РІ СЃР»РµРґСѓСЋС‰РµРј РєР°РґСЂРµ.
	if (IsPawnDead())
	{
		for (const EControllerHand Hand : { EControllerHand::Left, EControllerHand::Right })
		{
			if (UPoseableMeshComponent* PoseMesh = FindHandPoseMesh(Hand))
			{
				PoseMesh->SetVisibility(false);
			}
		}
		return;
	}

	for (const EControllerHand Hand : { EControllerHand::Left, EControllerHand::Right })
	{
		UPoseableMeshComponent* PoseMesh = FindHandPoseMesh(Hand);
		if (!PoseMesh)
		{
			continue;
		}

		// Р’ VR РєРёСЃС‚СЊ РІРёСЃРёС‚ РЅР° РєРѕРЅС‚СЂРѕР»Р»РµСЂРµ Рё РІРёРґРЅР° С‚РѕР»СЊРєРѕ РїРѕРєР° С‚РѕС‚ С‚СЂРµРєР°РµС‚СЃСЏ;
		// РІ РїР»РѕСЃРєРѕРј СЂРµР¶РёРјРµ РѕРЅР° РЅР° РєР°РјРµСЂРµ Рё РІРёРґРЅР° РІСЃРµРіРґР°.
		if (const UMotionControllerComponent* Grip = Cast<UMotionControllerComponent>(PoseMesh->GetAttachParent()))
		{
			PoseMesh->SetVisibility(Grip->IsTracked());
		}
		else
		{
			PoseMesh->SetVisibility(true);
		}
	}
}

void USaoVRHandsComponent::ApplyHandPose()
{
	for (const EControllerHand Hand : { EControllerHand::Left, EControllerHand::Right })
	{
		USkeletalMeshComponent* Source = FindHandSourceMesh(Hand);
		UPoseableMeshComponent* PoseMesh = FindHandPoseMesh(Hand);
		USceneComponent* Probe = Source ? StaticCast<USceneComponent*>(Source) : StaticCast<USceneComponent*>(PoseMesh);
		if (!Probe)
		{
			continue;
		}

		// Р’ РїР»РѕСЃРєРѕРј СЂРµР¶РёРјРµ РєРёСЃС‚Рё РІРёСЃСЏС‚ РЅР° РєР°РјРµСЂРµ вЂ” РёС… РїРѕСЃС‚Р°РЅРѕРІРєСѓ РЅРµ С‚СЂРѕРіР°РµРј.
		if (!Cast<UMotionControllerComponent>(Probe->GetAttachParent()))
		{
			continue;
		}

		const FRotator HandRotation = (Hand == EControllerHand::Left)
			? HandOffsetRotationLeft
			: HandOffsetRotationRight;
		if (Source)
		{
			Source->SetRelativeLocationAndRotation(HandOffsetLocation, HandRotation);
		}
		if (PoseMesh)
		{
			PoseMesh->SetRelativeLocationAndRotation(HandOffsetLocation, HandRotation);
			(Hand == EControllerHand::Left ? HandLeftBaseRel : HandRightBaseRel) = HandOffsetLocation;
		}
	}
}

FVector USaoVRHandsComponent::GetRestingRelativeLocation(EControllerHand Hand) const
{
	const bool bLeft = (Hand == EControllerHand::Left);
	const FVector BaseRel = bLeft ? HandLeftBaseRel : HandRightBaseRel;
	const FSaoHandWeaponGripCache& Cache = bLeft ? WeaponGripCacheLeft : WeaponGripCacheRight;
	const FVector& ClampWorld = bLeft ? HeldWeaponClampOffsetWorldLeft : HeldWeaponClampOffsetWorldRight;

	FVector ClampRel = FVector::ZeroVector;
	if (!ClampWorld.IsNearlyZero())
	{
		if (const UPoseableMeshComponent* PoseMesh = FindHandPoseMesh(Hand))
		{
			if (const USceneComponent* ParentComp = PoseMesh->GetAttachParent())
			{
				ClampRel = ParentComp->GetComponentTransform().InverseTransformVector(ClampWorld);
			}
			else
			{
				ClampRel = ClampWorld;
			}
		}
	}

	return BaseRel + Cache.CurrentPalmOffsetRel + ClampRel;
}

void USaoVRHandsComponent::SetHeldWeaponClampOffsetWorld(EControllerHand Hand, const FVector& WorldOffset)
{
	FVector& StoredOffset = (Hand == EControllerHand::Left)
		? HeldWeaponClampOffsetWorldLeft
		: HeldWeaponClampOffsetWorldRight;
	StoredOffset = WorldOffset;

	// Если меню активно и прижимает ладонь само, не перетираем его упор в этом кадре.
	if (bHandsClampedToPanel)
	{
		return;
	}

	if (UPoseableMeshComponent* PoseMesh = FindHandPoseMesh(Hand))
	{
		const FVector TargetLoc = GetRestingRelativeLocation(Hand);
		if (!PoseMesh->GetRelativeLocation().Equals(TargetLoc, 0.005))
		{
			PoseMesh->SetRelativeLocation(TargetLoc);
		}
	}
}

void USaoVRHandsComponent::ApplyHandPalmOffsets()
{
	if (!Pawn)
	{
		return;
	}

	for (const EControllerHand Hand : { EControllerHand::Left, EControllerHand::Right })
	{
		UPoseableMeshComponent* PoseMesh = FindHandPoseMesh(Hand);
		if (!PoseMesh)
		{
			continue;
		}

		const FVector TargetLoc = GetRestingRelativeLocation(Hand);
		if (!PoseMesh->GetRelativeLocation().Equals(TargetLoc, 0.005))
		{
			PoseMesh->SetRelativeLocation(TargetLoc);
		}
	}
}

void USaoVRHandsComponent::ClampHandsToMenuPanel()
{
	if (!Pawn)
	{
		return;
	}

	// Панель берём у меню: раньше это был член пешки MenuActor, теперь —
	// Pawn->GetMenu()->GetMenuActor() (может быть nullptr).
	ASaoVRMenuActor* const MenuActor = GetMenuActor();

	const bool bPanelActive = MenuActor && MenuActor->IsMenuVisible() && !MenuActor->IsMenuClosing();

	// РњРµРЅСЋ Р·Р°РєСЂС‹С‚Рѕ Рё РєРёСЃС‚СЊ РЅРµ Р±С‹Р»Р° РїСЂРёР¶Р°С‚Р° вЂ” РЅРµ С‚СЂРѕРіР°РµРј С‚СЂР°РЅСЃС„РѕСЂРјС‹ РєР°Р¶РґС‹Р№ РєР°РґСЂ.
	if (!bPanelActive && !bHandsClampedToPanel)
	{
		return;
	}

	for (int32 HandIdx = 0; HandIdx < 2; ++HandIdx)
	{
		const EControllerHand Hand = (HandIdx == 0) ? EControllerHand::Left : EControllerHand::Right;
		UPoseableMeshComponent* PoseMesh = (HandIdx == 0) ? HandLeftMesh : HandRightMesh;
		if (!PoseMesh)
		{
			continue;
		}

		const FVector RestingRel = GetRestingRelativeLocation(Hand);

		// РЎРЅР°С‡Р°Р»Р° РІРѕР·РІСЂР°С‰Р°РµРј РєРёСЃС‚СЊ РІ РѕР±С‹С‡РЅСѓСЋ РїРѕСЃР°РґРєСѓ Рё С‚РѕР»СЊРєРѕ РїРѕС‚РѕРј РјРµСЂСЏРµРј РєРѕРЅС‡РёРє.
		// Р•СЃР»Рё РјРµСЂРёС‚СЊ СѓР¶Рµ СЃРјРµС‰С‘РЅРЅСѓСЋ РєРёСЃС‚СЊ, СѓРїРѕСЂ РіР°СЃРёС‚ СЃР°Рј СЃРµР±СЏ: РєР°РґСЂ СЃРѕ СЃРјРµС‰РµРЅРёРµРј,
		// РєР°РґСЂ Р±РµР· вЂ” РєРёСЃС‚СЊ РґС‘СЂРіР°Р»Р°СЃСЊ, Рё СЌС‚Рѕ С‡РёС‚Р°Р»РѕСЃСЊ РєР°Рє В«РїР°Р»РµС† РѕС‚С‚СЏРіРёРІР°СЋС‚ РЅР°Р·Р°РґВ».
		PoseMesh->SetRelativeLocation(RestingRel);

		if (!bPanelActive)
		{
			continue;
		}

		// РЎРєСЂС‹С‚Р°СЏ РєРёСЃС‚СЊ РЅРµ СѓС‡Р°СЃС‚РІСѓРµС‚ РІ РЅР°Р¶Р°С‚РёСЏС… вЂ” РµС‘ РєРѕРЅС‡РёРє РЅРµ РЅСѓР¶РµРЅ.
		if (!PoseMesh->IsVisible())
		{
			continue;
		}

		// РЈРїРёСЂР°РµС‚СЃСЏ СѓРєР°Р·Р°С‚РµР»СЊРЅС‹Р№ РєРѕРЅС‡РёРє вЂ” С‚РѕС‚ Р¶Рµ, РєРѕС‚РѕСЂС‹Рј Р¶РјС‘Рј Рё СЃРІР°Р№РїР°РµРј.
		const FName BoneName = (HandIdx == 0) ? TEXT("index_03_l") : TEXT("index_03_r");
		const FVector TipWorld = PoseMesh->GetBoneLocation(BoneName, EBoneSpaces::WorldSpace);

		// РЎС‚РµРЅР°: Р±РѕР»СЊС€Рµ, С‡РµРј РЅР°РґРѕ, РєРёСЃС‚СЊ РЅРµ РѕС‚РѕРґРІРёРіР°РµРј (СЃС‚СЂР°С…РѕРІРєР° РѕС‚ Р±РёС‚РѕР№ РіРµРѕРјРµС‚СЂРёРё),
		// Рё РЅРµ С€РµРІРµР»РёРј РµС‘ РЅР° С€СѓРј С‚СЂРµРєРёРЅРіР° Сѓ СЃР°РјРѕР№ РїР»РѕСЃРєРѕСЃС‚Рё.
		const float PushCm = FMath::Min(MenuActor->GetPanelWallPushCm(TipWorld), 20.0f);
		if (PushCm <= 0.05f)
		{
			continue;
		}

		// РћС‚РѕРґРІРёРіР°РµРј СЂРѕРІРЅРѕ РЅР° РїСЂРѕРЅРёРєРЅРѕРІРµРЅРёРµ: РєРѕРЅС‡РёРє РІСЃС‚Р°С‘С‚ РЅР° РїР»РѕСЃРєРѕСЃС‚СЊ РїР°РЅРµР»Рё Рё
		// РґР°Р»СЊС€Рµ РЅРµ РёРґС‘С‚, С…РѕС‚СЏ СЂРµР°Р»СЊРЅР°СЏ СЂСѓРєР° РїСЂРѕРґРѕР»Р¶Р°РµС‚ РґРІРёРіР°С‚СЊСЃСЏ вЂ” РєР°Рє СѓРїРѕСЂ РІ СЃС‚РµРЅСѓ.
		const FVector PushWorld = MenuActor->GetActorForwardVector() * PushCm;
		USceneComponent* ParentComp = PoseMesh->GetAttachParent();
		const FVector Extra = ParentComp
			? ParentComp->GetComponentTransform().InverseTransformVector(PushWorld)
			: PushWorld;
		PoseMesh->SetRelativeLocation(RestingRel + Extra);
	}

	// Р•СЃР»Рё РїР°РЅРµР»СЊ Р±С‹Р»Р° Р°РєС‚РёРІРЅР°, РЅР° СЃР»РµРґСѓСЋС‰РµРј РєР°РґСЂРµ РїРѕСЃР»Рµ РµС‘ Р·Р°РєСЂС‹С‚РёСЏ РЅР°РґРѕ
	// РѕРґРёРЅ СЂР°Р· РІРµСЂРЅСѓС‚СЊ Р±Р°Р·РѕРІСѓСЋ РїРѕСЃР°РґРєСѓ вЂ” РёРЅР°С‡Рµ РєРёСЃС‚СЊ РѕСЃС‚Р°РЅРµС‚СЃСЏ РѕС‚РѕРґРІРёРЅСѓС‚РѕР№.
	bHandsClampedToPanel = bPanelActive;
}

USkeletalMeshComponent* USaoVRHandsComponent::FindHandSourceMesh(EControllerHand Hand) const
{
	if (!Pawn)
	{
		return nullptr;
	}

	USkeletalMeshComponent* Source = (Hand == EControllerHand::Left) ? HandLeftSourceMesh : HandRightSourceMesh;
	if (Source)
	{
		return Source;
	}
	// Р—Р°РїР°СЃРЅРѕР№ РїСѓС‚СЊ: AttachTemplateHands С‚РµРіР°РµС‚ РёСЃС‚РѕС‡РЅРёРєРё SaoHandSrcL/SaoHandSrcR.
	return Pawn->FindComponentByTag<USkeletalMeshComponent>(
		Hand == EControllerHand::Left ? FName(TEXT("SaoHandSrcL")) : FName(TEXT("SaoHandSrcR")));
}

UPoseableMeshComponent* USaoVRHandsComponent::FindHandPoseMesh(EControllerHand Hand) const
{
	if (!Pawn)
	{
		return nullptr;
	}

	UPoseableMeshComponent* PoseMesh = (Hand == EControllerHand::Left) ? HandLeftMesh : HandRightMesh;
	if (PoseMesh)
	{
		return PoseMesh;
	}
	// Р’РёРґРёРјС‹Рµ РєРёСЃС‚Рё С‚РµРіР°СЋС‚СЃСЏ SaoHandL/SaoHandR (РїРѕ РЅРёРј Р¶Рµ СЂР°Р±РѕС‚Р°РµС‚ ApplyHandPose).
	return Pawn->FindComponentByTag<UPoseableMeshComponent>(
		Hand == EControllerHand::Left ? FName(TEXT("SaoHandL")) : FName(TEXT("SaoHandR")));
}

void USaoVRHandsComponent::SetHandPoseProperty(EControllerHand Hand, FName PropertyName, float Value)
{
	USkeletalMeshComponent* Source = FindHandSourceMesh(Hand);
	UAnimInstance* AnimInstance = Source ? Source->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		// AnimInstance РµС‰С‘ РЅРµ СЃРѕР·РґР°РЅ РёР»Рё РєРёСЃС‚СЊ РЅРµ Р·Р°СЃРїР°РІРЅРµРЅР° вЂ” СЃС‚Р°РІРёС‚СЊ РЅРµРєСѓРґР°.
		return;
	}
	SetAnimFloatByName(AnimInstance, PropertyName, FMath::Clamp(Value, 0.0f, 1.0f));
}

void USaoVRHandsComponent::EnsureHandAnimationSetup()
{
	auto SetupHand = [this](EControllerHand Hand, USkeletalMeshComponent* Source, TObjectPtr<UAnimInstance>& CachedAnim)
	{
		if (!Source)
		{
			return;
		}

		UAnimInstance* AnimInstance = Source->GetAnimInstance();
		if (!AnimInstance || CachedAnim == AnimInstance)
		{
			return;
		}
		CachedAnim = AnimInstance;

		// Р’ С€Р°Р±Р»РѕРЅРµ BP_MannequinsXR РїРµСЂРµРґР°С‘С‚ AnimBP С„Р»Р°Рі bMirror: Р»РµРІР°СЏ РєРёСЃС‚СЊ вЂ”
		// Р·РµСЂРєР°Р»СЊРЅР°СЏ РєРѕРїРёСЏ РїСЂР°РІРѕР№ (Р°РЅРёРјР°С†РёРё РІ С€Р°Р±Р»РѕРЅРµ С‚РѕР»СЊРєРѕ РґР»СЏ РїСЂР°РІРѕР№ СЂСѓРєРё).
		// РЈ РЅР°СЃ РєРѕРјРїРѕРЅРµРЅС‚ РѕР±С‹С‡РЅС‹Р№ USkeletalMeshComponent, РїРѕСЌС‚РѕРјСѓ РєР°СЃС‚ РІ
		// BlueprintInitializeAnimation РЅР° BP_MannequinsXR РЅРµ СЃСЂР°Р±Р°С‚С‹РІР°РµС‚ вЂ”
		// РІС‹СЃС‚Р°РІР»СЏРµРј С„Р»Р°Рі СЃР°РјРё, РёРЅР°С‡Рµ Р±РѕР»СЊС€РѕР№ РїР°Р»РµС† Р»РµРІРѕР№ РєРёСЃС‚Рё СЃРјРѕС‚СЂРёС‚ РЅРµ С‚СѓРґР°.
		const bool bMirror = (Hand == EControllerHand::Left);
		const bool bMirrorOk = SetAnimBoolByName(AnimInstance, FName(TEXT("bMirror")), bMirror);

		// РљСѓР»Р°Рє С€Р°Р±Р»РѕРЅР° (PoseAlphaGrasp) Рё РїРѕР·Сѓ Point РЅР°СЂСѓР¶Сѓ РЅРµ РѕС‚РґР°С‘Рј: РіСЂРёРї
		// РіРЅС‘С‚ СЂРѕРІРЅРѕ С‚СЂРё РїР°Р»СЊС†Р° РїСЂРѕС†РµРґСѓСЂРЅРѕ (РґРµР»СЊС‚С‹ СЃРЅРёРјР°СЋС‚СЃСЏ СЃ Grasp РЅРёР¶Рµ).
		SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaGrasp")), 0.0f);
		SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaPoint")), 0.0f);

		// РџСЂРѕРІРµСЂСЏРµРј, С‡С‚Рѕ ABP_MannequinsXR РґРµР№СЃС‚РІРёС‚РµР»СЊРЅРѕ РѕС‚РґР°Р» РЅР°СЂСѓР¶Сѓ РїРѕР·С‹.
		static const TCHAR* PoseNames[] =
		{
			TEXT("PoseAlphaGrasp"),
			TEXT("PoseAlphaIndexCurl"),
			TEXT("PoseAlphaPoint"),
			TEXT("PoseAlphaThumbUp"),
		};
		int32 FoundPoses = 0;
		FString PoseTypes;
		for (const TCHAR* PoseName : PoseNames)
		{
			FProperty* Property = AnimInstance->GetClass()->FindPropertyByName(FName(PoseName));
			const bool bNumber = CastField<FFloatProperty>(Property) != nullptr
				|| CastField<FDoubleProperty>(Property) != nullptr;
			FoundPoses += bNumber ? 1 : 0;
			PoseTypes += FString::Printf(TEXT("%s:%s "), PoseName,
				Property ? *Property->GetClass()->GetName() : TEXT("missing"));
		}

		UE_LOG(LogSaoVR, Log,
			TEXT("hand anim %s: %s | bMirror=%d (%s) | pose vars %d/4 [%s]"),
			Hand == EControllerHand::Left ? TEXT("left") : TEXT("right"),
			*AnimInstance->GetClass()->GetName(),
			bMirror ? 1 : 0,
			bMirrorOk ? TEXT("ok") : TEXT("missing"),
			FoundPoses,
			*PoseTypes);

		// РЎРЅРёРјР°РµРј РґРµР»СЊС‚С‹ Grasp-РїРѕР·С‹ РїРѕ С‚СЂС‘Рј РїР°Р»СЊС†Р°Рј вЂ” РѕРґРёРЅ СЂР°Р· РЅР° AnimInstance.
		BuildHandGripDeltas(Hand, Source, AnimInstance);
	};

	SetupHand(EControllerHand::Left, HandLeftSourceMesh, HandLeftAnimInstance);
	SetupHand(EControllerHand::Right, HandRightSourceMesh, HandRightAnimInstance);
}

void USaoVRHandsComponent::BuildHandGripDeltas(EControllerHand Hand, USkeletalMeshComponent* Source, UAnimInstance* AnimInstance)
{
	TArray<FSaoHandGripBone>& Deltas = (Hand == EControllerHand::Left) ? HandGripBonesLeft : HandGripBonesRight;
	Deltas.Reset();

	if (!Source || !AnimInstance)
	{
		return;
	}

	const TCHAR* Suffix = (Hand == EControllerHand::Left) ? TEXT("_l") : TEXT("_r");
	static const TCHAR* FingerNames[] = { TEXT("middle"), TEXT("ring"), TEXT("pinky") };

	TArray<FName> Bones;
	for (const TCHAR* Finger : FingerNames)
	{
		for (int32 Joint = 1; Joint <= 3; ++Joint)
		{
			Bones.Add(FName(*FString::Printf(TEXT("%s_0%d%s"), Finger, Joint, Suffix)));
		}
	}

	auto ReadLocalRotations = [Source, &Bones](TMap<FName, FQuat>& OutRotations)
	{
		for (const FName& Bone : Bones)
		{
			const int32 BoneIndex = Source->GetBoneIndex(Bone);
			if (BoneIndex == INDEX_NONE)
			{
				continue;
			}
			const int32 ParentIndex = Source->GetSkinnedAsset()->GetRefSkeleton().GetParentIndex(BoneIndex);
			if (ParentIndex == INDEX_NONE)
			{
				continue;
			}
			const FTransform BoneComp = Source->GetBoneTransform(Bone, RTS_Component);
			const FTransform ParentComp = Source->GetBoneTransform(
				Source->GetBoneName(ParentIndex), RTS_Component);
			OutRotations.Add(Bone, BoneComp.GetRelativeTransform(ParentComp).GetRotation());
		}
	};

	auto EvaluateSource = [Source]()
	{
		Source->TickPose(1.0f / 60.0f, /*bNeedsValidRootMotion=*/false);
		Source->RefreshBoneTransforms();
	};

	// РџРѕР·Р° РїРѕРєРѕСЏ: AnimBP РІ Idle, РЅР° СЌС‚Рё С‚СЂРё РїР°Р»СЊС†Р° IndexCurl РЅРµ РІР»РёСЏРµС‚.
	SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaGrasp")), 0.0f);
	EvaluateSource();
	TMap<FName, FQuat> IdleRotations;
	ReadLocalRotations(IdleRotations);

	// РџРѕР·Р° РєСѓР»Р°РєР° С€Р°Р±Р»РѕРЅР° вЂ” РёР· РЅРµС‘ Р±РµСЂС‘Рј С‚РѕР»СЊРєРѕ СЃСЂРµРґРЅРёР№/Р±РµР·С‹РјСЏРЅРЅС‹Р№/РјРёР·РёРЅРµС†.
	SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaGrasp")), 1.0f);
	EvaluateSource();
	TMap<FName, FQuat> GraspRotations;
	ReadLocalRotations(GraspRotations);

	// Р’РѕР·РІСЂР°С‰Р°РµРј РїРѕРєРѕР№, С‡С‚РѕР±С‹ РєСѓР»Р°Рє РЅРµ РјРёРіРЅСѓР» РІ РєР°РґСЂРµ.
	SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaGrasp")), 0.0f);
	EvaluateSource();

	float MaxAngle = 0.0f;
	for (const FName& Bone : Bones)
	{
		const FQuat* Idle = IdleRotations.Find(Bone);
		const FQuat* Grasp = GraspRotations.Find(Bone);
		if (!Idle || !Grasp)
		{
			continue;
		}
		FSaoHandGripBone& Entry = Deltas.AddDefaulted_GetRef();
		Entry.BoneName = Bone;
		Entry.DeltaRotation = (*Idle).Inverse() * (*Grasp);
		Entry.DeltaRotation.Normalize();
		Entry.AngleDeg = FMath::RadiansToDegrees(Entry.DeltaRotation.GetAngle());
		MaxAngle = FMath::Max(MaxAngle, Entry.AngleDeg);
	}

	UE_LOG(LogSaoVR, Log, TEXT("hand grip deltas %s: %d joints, max %.1f deg"),
		Hand == EControllerHand::Left ? TEXT("left") : TEXT("right"), Deltas.Num(), MaxAngle);

	BuildSwordFingerSpecs(Hand, Source, AnimInstance);
}

void USaoVRHandsComponent::BuildSwordFingerSpecs(EControllerHand Hand, USkeletalMeshComponent* Source, UAnimInstance* AnimInstance)
{
	if (!Source || !AnimInstance || !Source->GetSkinnedAsset())
	{
		return;
	}

	FSaoHandFingerSpec (&Fingers)[5] = (Hand == EControllerHand::Left) ? HandFingersLeft : HandFingersRight;
	const TCHAR* Suffix = (Hand == EControllerHand::Left) ? TEXT("_l") : TEXT("_r");
	const FReferenceSkeleton& RefSkel = Source->GetSkinnedAsset()->GetRefSkeleton();

	static constexpr float DefaultPhalanxRadii[5][3] = {
		{ 0.82f, 0.74f, 0.62f }, // index
		{ 0.85f, 0.78f, 0.65f }, // middle
		{ 0.80f, 0.72f, 0.60f }, // ring
		{ 0.72f, 0.65f, 0.54f }, // pinky
		{ 0.90f, 0.85f, 0.75f }, // thumb
	};
	static constexpr float DefaultDistalLengths[5] = { 1.75f, 1.85f, 1.75f, 1.45f, 1.85f };

	auto EvaluateSource = [Source]()
	{
		Source->TickPose(1.0f / 60.0f, /*bNeedsValidRootMotion=*/false);
		Source->RefreshBoneTransforms();
	};

	auto ReadBoneLocal = [Source, &RefSkel](const FName& BoneName, FTransform& OutLocal, FTransform& OutComp) -> bool
	{
		const int32 BoneIndex = Source->GetBoneIndex(BoneName);
		if (BoneIndex == INDEX_NONE)
		{
			return false;
		}
		OutComp = Source->GetBoneTransform(BoneName, RTS_Component);
		const int32 ParentIndex = RefSkel.GetParentIndex(BoneIndex);
		if (ParentIndex != INDEX_NONE)
		{
			const FTransform ParentComp = Source->GetBoneTransform(RefSkel.GetBoneName(ParentIndex), RTS_Component);
			OutLocal = OutComp.GetRelativeTransform(ParentComp);
		}
		else
		{
			OutLocal = OutComp;
		}
		return true;
	};

	// Чистый Idle (без влияния Grasp/IndexCurl/ThumbUp) — базовая цепочка для IK.
	SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaGrasp")), 0.0f);
	SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaIndexCurl")), 0.0f);
	SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaThumbUp")), 0.0f);
	SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaPoint")), 0.0f);
	EvaluateSource();

	FTransform IdleComp[5][3];
	for (int32 f = 0; f < 5; ++f)
	{
		FSaoHandFingerSpec& Spec = Fingers[f];
		Spec = FSaoHandFingerSpec{};
		for (int32 k = 0; k < 3; ++k)
		{
			Spec.PhalanxRadiusCm[k] = DefaultPhalanxRadii[f][k];
		}
		Spec.DistalLengthCm = DefaultDistalLengths[f];

		bool bAllFound = true;
		for (int32 j = 0; j < 3; ++j)
		{
			const FName BoneName(*FString::Printf(TEXT("%s_0%d%s"), GSaoAllFingerNames[f], j + 1, Suffix));
			Spec.Joints[j].BoneName = BoneName;
			if (!ReadBoneLocal(BoneName, Spec.IdleLocal[j], IdleComp[f][j]))
			{
				bAllFound = false;
				break;
			}
		}
		if (!bAllFound)
		{
			continue;
		}

		// Цепочка предков от корня до родителя _01 (обычно 3-4 кости).
		const int32 Joint0Idx = Source->GetBoneIndex(Spec.Joints[0].BoneName);
		TArray<int32> ReverseChain;
		for (int32 Cur = RefSkel.GetParentIndex(Joint0Idx); Cur != INDEX_NONE; Cur = RefSkel.GetParentIndex(Cur))
		{
			ReverseChain.Add(Cur);
		}
		for (int32 k = ReverseChain.Num() - 1; k >= 0; --k)
		{
			const FName AncBone = RefSkel.GetBoneName(ReverseChain[k]);
			FTransform AncLocal;
			FTransform AncComp;
			if (ReadBoneLocal(AncBone, AncLocal, AncComp))
			{
				Spec.AncestorBones.Add(AncBone);
				Spec.AncestorIdleLocal.Add(AncLocal);
			}
		}

		// Направление дистальной подушечки (02 -> 03) в локальной системе _03.
		const FVector DistalCS = (IdleComp[f][2].GetLocation() - IdleComp[f][1].GetLocation()).GetSafeNormal();
		Spec.DistalDirLocal = DistalCS.IsNearlyZero()
			? FVector::ForwardVector
			: IdleComp[f][2].InverseTransformVectorNoScale(DistalCS).GetSafeNormal();
		Spec.bValid = true;
	}

	// Снимаем дельты полного кулака шаблона Grasp (+ опорную точку middle_02 для замка большого пальца).
	SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaGrasp")), 1.0f);
	EvaluateSource();

	FTransform GraspLocal[5][3];
	FVector GraspMid02Comp = FVector::ZeroVector;
	bool bHasGraspMid02 = false;
	for (int32 f = 0; f < 5; ++f)
	{
		if (!Fingers[f].bValid)
		{
			continue;
		}
		for (int32 j = 0; j < 3; ++j)
		{
			FTransform BoneComp;
			ReadBoneLocal(Fingers[f].Joints[j].BoneName, GraspLocal[f][j], BoneComp);
			if (f == 1 && j == 1)
			{
				GraspMid02Comp = BoneComp.GetLocation();
				bHasGraspMid02 = true;
			}
		}
	}

	// Если в Grasp указательный почти не двигался, берём траекторию его сгиба из PoseAlphaIndexCurl.
	float IndexGraspDeg = 0.0f;
	if (Fingers[0].bValid)
	{
		for (int32 j = 0; j < 3; ++j)
		{
			FQuat Delta = (Fingers[0].IdleLocal[j].GetRotation().Inverse() * GraspLocal[0][j].GetRotation()).GetNormalized();
			Delta.EnforceShortestArcWith(FQuat::Identity);
			IndexGraspDeg += FMath::RadiansToDegrees(Delta.GetAngle());
		}
		if (IndexGraspDeg < 20.0f)
		{
			SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaGrasp")), 0.0f);
			SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaIndexCurl")), 1.0f);
			EvaluateSource();
			for (int32 j = 0; j < 3; ++j)
			{
				FTransform DummyComp;
				ReadBoneLocal(Fingers[0].Joints[j].BoneName, GraspLocal[0][j], DummyComp);
			}
		}
	}

	// Возвращаем источник в актуальное пользовательское состояние.
	SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaGrasp")), 0.0f);
	const bool bHeldNow = GetHeldWeaponForHand(Hand) != nullptr;
	const float RestIndex = bHeldNow ? 0.0f : (Hand == EControllerHand::Left ? HandIndexTriggerLeft : HandIndexTriggerRight);
	const float RestThumb = bHeldNow ? 0.0f : (Hand == EControllerHand::Left ? HandThumbUpLeft : HandThumbUpRight);
	SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaIndexCurl")), RestIndex);
	SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaThumbUp")), RestThumb);
	EvaluateSource();

	float FingerMaxDeg[5] = {};
	for (int32 f = 0; f < 5; ++f)
	{
		if (!Fingers[f].bValid)
		{
			continue;
		}
		for (int32 j = 0; j < 3; ++j)
		{
			FSaoHandGripBone& Joint = Fingers[f].Joints[j];
			FQuat Delta = (Fingers[f].IdleLocal[j].GetRotation().Inverse() * GraspLocal[f][j].GetRotation()).GetNormalized();
			Delta.EnforceShortestArcWith(FQuat::Identity);
			Joint.DeltaRotation = Delta;
			Delta.ToAxisAndAngle(Joint.Axis, Joint.AngleRad);
			Joint.AngleDeg = FMath::RadiansToDegrees(Joint.AngleRad);
			FingerMaxDeg[f] = FMath::Max(FingerMaxDeg[f], Joint.AngleDeg);
		}
	}

	// В шаблоне ABP_MannequinsXR PoseAlphaGrasp почти не двигает большой палец (~0.4°):
	// строим для него анатомическую траекторию замка от костей этой же кисти (зеркально для L/R).
	if (Fingers[4].bValid && Fingers[0].bValid && Fingers[1].bValid && bHasGraspMid02 && FingerMaxDeg[4] < 15.0f)
	{
		const FVector Thumb01Pos = IdleComp[4][0].GetLocation();
		const FVector Thumb02Pos = IdleComp[4][1].GetLocation();
		const FVector Thumb03Pos = IdleComp[4][2].GetLocation();
		const FVector Index01Pos = IdleComp[0][0].GetLocation();
		const FVector Middle01Pos = IdleComp[1][0].GetLocation();

		const FVector CurDir01 = (Thumb02Pos - Thumb01Pos).GetSafeNormal();
		const FVector CurDir02 = (Thumb03Pos - Thumb02Pos).GetSafeNormal();
		const FVector PocketBase = FMath::Lerp(Middle01Pos, GraspMid02Comp, 0.55f);
		const FVector Target01Pt = PocketBase + (Index01Pos - Middle01Pos) * 0.45f;
		const FVector Target01Dir = (Target01Pt - Thumb01Pos).GetSafeNormal();

		FQuat Rot01CS = FQuat::Identity;
		if (!CurDir01.IsNearlyZero() && !Target01Dir.IsNearlyZero())
		{
			const FQuat Full01 = FQuat::FindBetweenNormals(CurDir01, Target01Dir);
			Rot01CS = FQuat::Slerp(FQuat::Identity, Full01, 0.78f).GetNormalized();
		}
		const float Thumb01Len = static_cast<float>(FVector::Dist(Thumb01Pos, Thumb02Pos));
		const FVector NewThumb02Pos = Thumb01Pos + Rot01CS.RotateVector(CurDir01) * Thumb01Len;
		const FVector RotatedDir02 = Rot01CS.RotateVector(CurDir02);

		const FVector KnuckleDir = (Index01Pos - Middle01Pos).GetSafeNormal();
		const FVector LockPt = FMath::Lerp(Index01Pos, GraspMid02Comp, 0.65f) - KnuckleDir * 0.6f;
		const FVector Target02Dir = (LockPt - NewThumb02Pos).GetSafeNormal();
		FQuat Rot02CS = FQuat::Identity;
		if (!RotatedDir02.IsNearlyZero() && !Target02Dir.IsNearlyZero())
		{
			const FQuat Full02 = FQuat::FindBetweenNormals(RotatedDir02, Target02Dir);
			Rot02CS = FQuat::Slerp(FQuat::Identity, Full02, 0.85f).GetNormalized();
		}
		const FQuat Rot03CS = FQuat::Slerp(FQuat::Identity, Rot02CS, 0.65f).GetNormalized();

		const FQuat CompRot0 = IdleComp[4][0].GetRotation();
		const FQuat CompRot1 = Rot01CS * IdleComp[4][1].GetRotation();
		const FQuat CompRot2 = Rot02CS * Rot01CS * IdleComp[4][2].GetRotation();
		const FQuat CompRots[3] = { CompRot0, CompRot1, CompRot2 };
		const FQuat WorldDeltas[3] = { Rot01CS, Rot02CS, Rot03CS };

		FingerMaxDeg[4] = 0.0f;
		for (int32 j = 0; j < 3; ++j)
		{
			FSaoHandGripBone& Joint = Fingers[4].Joints[j];
			FQuat LocalDelta = (CompRots[j].Inverse() * WorldDeltas[j] * CompRots[j]).GetNormalized();
			LocalDelta.EnforceShortestArcWith(FQuat::Identity);
			Joint.DeltaRotation = LocalDelta;
			LocalDelta.ToAxisAndAngle(Joint.Axis, Joint.AngleRad);
			Joint.AngleDeg = FMath::RadiansToDegrees(Joint.AngleRad);
			FingerMaxDeg[4] = FMath::Max(FingerMaxDeg[4], Joint.AngleDeg);
		}
	}

	UE_LOG(LogSaoVR, Log,
		TEXT("sword finger deltas %s: idx=%.1f mid=%.1f ring=%.1f pinky=%.1f thumb=%.1f deg (indexGrasp=%.1f)"),
		Hand == EControllerHand::Left ? TEXT("left") : TEXT("right"),
		FingerMaxDeg[0], FingerMaxDeg[1], FingerMaxDeg[2], FingerMaxDeg[3], FingerMaxDeg[4], IndexGraspDeg);
}

const ASaoWeaponActor* USaoVRHandsComponent::GetHeldWeaponForHand(EControllerHand Hand) const
{
	const USaoSkillComponent* Skills = GetSkillComponent();
	const ASaoWeaponActor* Weapon = Skills ? Skills->GetWeapon() : nullptr;
	return (Weapon && Weapon->IsHeld() && Weapon->GetHeldHand() == Hand) ? Weapon : nullptr;
}

void USaoVRHandsComponent::SolveSwordGripForHand(
	EControllerHand Hand,
	const ASaoWeaponActor* Weapon,
	const USkeletalMeshComponent* Source,
	const UPoseableMeshComponent* PoseMesh,
	FSaoHandWeaponGripCache& OutCache) const
{
	OutCache.bSolved = false;
	if (!Weapon || !Source || !PoseMesh)
	{
		return;
	}

	FVector HandleStartParent = FVector::ZeroVector;
	FVector HandleEndParent = FVector::ZeroVector;
	float HandleRadiusCm = 2.0f;
	if (!Weapon->GetHandleSegmentInHand(HandleStartParent, HandleEndParent, HandleRadiusCm))
	{
		return;
	}

	FVector GripPtParent = Weapon->GetSteadyMeshTransformInHand().TransformPosition(Weapon->GetGripPointLocal());

	const USceneComponent* PoseParent = PoseMesh->GetAttachParent();
	const USceneComponent* WeaponParent = Weapon->GetRootComponent() ? Weapon->GetRootComponent()->GetAttachParent() : nullptr;
	const bool bSameAttachParent = PoseParent && WeaponParent && (PoseParent == WeaponParent);
	if (PoseParent && WeaponParent && !bSameAttachParent)
	{
		const FTransform ToPoseParent = WeaponParent->GetComponentTransform() * PoseParent->GetComponentTransform().Inverse();
		HandleStartParent = ToPoseParent.TransformPosition(HandleStartParent);
		HandleEndParent = ToPoseParent.TransformPosition(HandleEndParent);
		GripPtParent = ToPoseParent.TransformPosition(GripPtParent);
	}

	const FVector BaseRel = (Hand == EControllerHand::Left) ? HandLeftBaseRel : HandRightBaseRel;
	FVector PalmOffset = FVector::ZeroVector;
	if (bSameAttachParent)
	{
		const float MirrorSign = (Hand == EControllerHand::Left) ? -1.0f : 1.0f;
		// При более тонкой рукояти (стилет/рапира) ладонь слегка смещается к оси хвата,
		// чтобы кожа обмотки касалась ладонной выемки без воздушного зазора.
		const float RadiusDelta = 2.0f - HandleRadiusCm;
		const FVector PalmToHandleDir = FVector(0.0, -0.94 * MirrorSign, -0.34).GetSafeNormal();
		PalmOffset += PalmToHandleDir * FMath::Clamp(RadiusDelta * 0.70f, -0.8f, 1.0f);

		// Страховка у гарды: если до переднего конца рукояти меньше 3.6 см, чуть сдвигаем
		// ладонь назад, чтобы указательный палец не уходил в крестовину.
		const FVector HandleDirParent = (HandleEndParent - HandleStartParent).GetSafeNormal();
		if (!HandleDirParent.IsNearlyZero())
		{
			const float DistToGuardCm = static_cast<float>(FVector::DotProduct(HandleEndParent - GripPtParent, HandleDirParent));
			constexpr float MinGuardClearanceCm = 3.6f;
			if (DistToGuardCm < MinGuardClearanceCm)
			{
				PalmOffset -= HandleDirParent * FMath::Clamp(MinGuardClearanceCm - DistToGuardCm, 0.0f, 3.0f);
			}
		}
	}

	const FTransform FuturePoseInParent(PoseMesh->GetRelativeRotation(), BaseRel + PalmOffset, PoseMesh->GetRelativeScale3D());
	const FVector HandleStartCS = FuturePoseInParent.InverseTransformPosition(HandleStartParent);
	const FVector HandleEndCS = FuturePoseInParent.InverseTransformPosition(HandleEndParent);
	const FVector HandleDirCS = (HandleEndCS - HandleStartCS).GetSafeNormal();
	if (HandleDirCS.IsNearlyZero())
	{
		return;
	}

	const FSaoHandFingerSpec (&Fingers)[5] = (Hand == EControllerHand::Left) ? HandFingersLeft : HandFingersRight;

	auto EvaluateFingerChain = [](const FSaoHandFingerSpec& Spec, float A0, float A1, float A2, FVector OutJoints[4])
	{
		FTransform CurCS = FTransform::Identity;
		for (const FTransform& AncLocal : Spec.AncestorIdleLocal)
		{
			CurCS = AncLocal * CurCS;
		}
		for (int32 j = 0; j < 3; ++j)
		{
			const float Aj = (j == 0) ? A0 : (j == 1 ? A1 : A2);
			FTransform JointLocal = Spec.IdleLocal[j];
			JointLocal.SetRotation((JointLocal.GetRotation() * ComputeJointDeltaRotation(Spec.Joints[j].Axis, Spec.Joints[j].AngleRad, Aj)).GetNormalized());
			CurCS = JointLocal * CurCS;
			OutJoints[j] = CurCS.GetLocation();
		}
		OutJoints[3] = OutJoints[2] + CurCS.TransformVectorNoScale(Spec.DistalDirLocal) * Spec.DistalLengthCm;
	};

	FVector SolvedJointsCS[5][4];
	static constexpr float MaxJointAlphas[3] = { 1.08f, 1.25f, 1.32f };
	static constexpr float SegStartFracs[3] = { 0.72f, 0.72f, 0.72f };
	// Базовый сгиб пястно-фалангового сустава (_01) не даёт открытой позе Idle застыть на касательной.
	const float MinKnuckleAlpha = FMath::Clamp(0.82f - HandleRadiusCm * 0.14f, 0.45f, 0.72f);

	// Решаем 4 обхватывающих пальца (index, middle, ring, pinky): останавливаем каждую
	// фалангу ровно при касании цилиндра (HandleRadiusCm + PhalanxRadiusCm).
	for (int32 f = 0; f < 4; ++f)
	{
		const FSaoHandFingerSpec& Spec = Fingers[f];
		if (!Spec.bValid)
		{
			for (int32 j = 0; j < 3; ++j)
			{
				OutCache.FingerAlphas[f][j] = 1.0f;
			}
			continue;
		}

		float SolvedA[3] = { 0.0f, 0.0f, 0.0f };
		for (int32 j = 0; j < 3; ++j)
		{
			const float TargetDist = HandleRadiusCm + Spec.PhalanxRadiusCm[j];
			const float StartA = (j == 0) ? MinKnuckleAlpha : 0.0f;
			const float EndA = MaxJointAlphas[j];
			auto EvalDist = [&](float CandidateA) -> float
			{
				float TrialA[3] = { SolvedA[0], SolvedA[1], SolvedA[2] };
				TrialA[j] = CandidateA;
				FVector Joints[4];
				EvaluateFingerChain(Spec, TrialA[0], TrialA[1], TrialA[2], Joints);
				const FVector SegA = FMath::Lerp(Joints[j], Joints[j + 1], SegStartFracs[j]);
				return DistSegmentToInfiniteLine(SegA, Joints[j + 1], HandleStartCS, HandleDirCS);
			};

			constexpr int32 Steps = 32;
			float PrevA = StartA;
			float BestA = EndA;
			float MinDist = TNumericLimits<float>::Max();
			bool bCrossed = false;
			float FinalA = StartA;

			for (int32 k = 0; k <= Steps; ++k)
			{
				const float TestA = FMath::Lerp(StartA, EndA, static_cast<float>(k) / static_cast<float>(Steps));
				const float Dist = EvalDist(TestA);
				if (Dist < MinDist)
				{
					MinDist = Dist;
					BestA = TestA;
				}
				if (Dist <= TargetDist)
				{
					if (k == 0)
					{
						FinalA = StartA;
					}
					else
					{
						float Lo = PrevA;
						float Hi = TestA;
						for (int32 it = 0; it < 6; ++it)
						{
							const float Mid = 0.5f * (Lo + Hi);
							if (EvalDist(Mid) <= TargetDist)
							{
								Hi = Mid;
							}
							else
							{
								Lo = Mid;
							}
						}
						FinalA = Hi;
					}
					bCrossed = true;
					break;
				}
				PrevA = TestA;
			}

			if (!bCrossed)
			{
				FinalA = (j == 0) ? FMath::Clamp(BestA, MinKnuckleAlpha, 1.05f) : BestA;
			}
			SolvedA[j] = FinalA;
			OutCache.FingerAlphas[f][j] = FinalA;
		}

		EvaluateFingerChain(Spec, SolvedA[0], SolvedA[1], SolvedA[2], SolvedJointsCS[f]);
	}

	// Большой палец (thumb): закрываем замок до касания либо рукояти, либо внешней
	// поверхности уже сомкнутых указательного/среднего пальцев.
	if (Fingers[4].bValid)
	{
		const FSaoHandFingerSpec& ThumbSpec = Fingers[4];
		auto EvalThumbClearance = [&](float AlphaT) -> float
		{
			FVector TJoints[4];
			EvaluateFingerChain(ThumbSpec, FMath::Min(AlphaT, 1.0f), AlphaT, AlphaT, TJoints);
			const FVector PadA = FMath::Lerp(TJoints[1], TJoints[2], 0.25f);
			const FVector PadB = TJoints[3];
			const float DistHandle = DistSegmentToInfiniteLine(PadA, PadB, HandleStartCS, HandleDirCS);
			float Clearance = DistHandle - (HandleRadiusCm + 0.85f);
			if (Fingers[0].bValid)
			{
				Clearance = FMath::Min(Clearance, DistSegmentToSegment(PadA, PadB, SolvedJointsCS[0][1], SolvedJointsCS[0][3]) - 1.45f);
			}
			if (Fingers[1].bValid)
			{
				Clearance = FMath::Min(Clearance, DistSegmentToSegment(PadA, PadB, SolvedJointsCS[1][1], SolvedJointsCS[1][3]) - 1.45f);
			}
			return Clearance;
		};

		constexpr int32 ThumbSteps = 28;
		constexpr float MinThumbA = 0.35f;
		constexpr float MaxThumbA = 1.05f;
		float PrevA = MinThumbA;
		float BestA = 0.85f;
		float BestClearance = TNumericLimits<float>::Max();
		bool bThumbCrossed = false;
		float SolvedT = 0.85f;

		for (int32 k = 0; k <= ThumbSteps; ++k)
		{
			const float TestA = FMath::Lerp(MinThumbA, MaxThumbA, static_cast<float>(k) / static_cast<float>(ThumbSteps));
			const float Clearance = EvalThumbClearance(TestA);
			if (Clearance < BestClearance)
			{
				BestClearance = Clearance;
				BestA = TestA;
			}
			if (Clearance <= 0.0f)
			{
				if (k == 0)
				{
					SolvedT = MinThumbA;
				}
				else
				{
					float Lo = PrevA;
					float Hi = TestA;
					for (int32 it = 0; it < 6; ++it)
					{
						const float Mid = 0.5f * (Lo + Hi);
						if (EvalThumbClearance(Mid) <= 0.0f)
						{
							Hi = Mid;
						}
						else
						{
							Lo = Mid;
						}
					}
					SolvedT = Hi;
				}
				bThumbCrossed = true;
				break;
			}
			PrevA = TestA;
		}

		if (!bThumbCrossed)
		{
			SolvedT = FMath::Clamp(BestA, 0.55f, 0.95f);
		}
		OutCache.FingerAlphas[4][0] = FMath::Min(SolvedT, 1.0f);
		OutCache.FingerAlphas[4][1] = SolvedT;
		OutCache.FingerAlphas[4][2] = SolvedT;
	}
	else
	{
		OutCache.FingerAlphas[4][0] = 0.85f;
		OutCache.FingerAlphas[4][1] = 0.85f;
		OutCache.FingerAlphas[4][2] = 0.85f;
	}

	OutCache.WeaponMesh = Weapon->GetWeaponMesh() ? Weapon->GetWeaponMesh()->GetStaticMesh() : nullptr;
	OutCache.GripPointLocal = Weapon->GetGripPointLocal();
	OutCache.HandleStartLocal = Weapon->GetHandleStartLocal();
	OutCache.HandleEndLocal = Weapon->GetHandleEndLocal();
	OutCache.HandleRadiusCm = HandleRadiusCm;
	OutCache.bTwoHanded = Weapon->IsTwoHanded();
	OutCache.TargetPalmOffsetRel = PalmOffset;
	OutCache.bSolved = true;

	UE_LOG(LogSaoVR, Log,
		TEXT("sword grip solved %s (%s): R=%.2fcm 2H=%d palm=(%.2f %.2f %.2f) I=(%.2f/%.2f/%.2f) M=(%.2f/%.2f/%.2f) R=(%.2f/%.2f/%.2f) P=(%.2f/%.2f/%.2f) T=%.2f"),
		Hand == EControllerHand::Left ? TEXT("left") : TEXT("right"),
		OutCache.WeaponMesh.IsValid() ? *OutCache.WeaponMesh->GetName() : TEXT("none"),
		HandleRadiusCm,
		OutCache.bTwoHanded ? 1 : 0,
		PalmOffset.X, PalmOffset.Y, PalmOffset.Z,
		OutCache.FingerAlphas[0][0], OutCache.FingerAlphas[0][1], OutCache.FingerAlphas[0][2],
		OutCache.FingerAlphas[1][0], OutCache.FingerAlphas[1][1], OutCache.FingerAlphas[1][2],
		OutCache.FingerAlphas[2][0], OutCache.FingerAlphas[2][1], OutCache.FingerAlphas[2][2],
		OutCache.FingerAlphas[3][0], OutCache.FingerAlphas[3][1], OutCache.FingerAlphas[3][2],
		OutCache.FingerAlphas[4][1]);
}

void USaoVRHandsComponent::UpdateSwordGripState(float DeltaSeconds)
{
	for (const EControllerHand Hand : { EControllerHand::Left, EControllerHand::Right })
	{
		const ASaoWeaponActor* Weapon = GetHeldWeaponForHand(Hand);
		USkeletalMeshComponent* Source = FindHandSourceMesh(Hand);
		UPoseableMeshComponent* PoseMesh = FindHandPoseMesh(Hand);
		FSaoHandWeaponGripCache& Cache = (Hand == EControllerHand::Left) ? WeaponGripCacheLeft : WeaponGripCacheRight;

		if (Weapon && Source && PoseMesh)
		{
			// Триггер и ThumbUp игнорируются, пока меч в этой руке: обнуляем в источнике.
			SetHandPoseProperty(Hand, FName(TEXT("PoseAlphaIndexCurl")), 0.0f);
			SetHandPoseProperty(Hand, FName(TEXT("PoseAlphaThumbUp")), 0.0f);
			if (!Cache.bWasHeldLastTick)
			{
				Source->TickPose(1.0f / 60.0f, /*bNeedsValidRootMotion=*/false);
				Source->RefreshBoneTransforms();
			}

			const UStaticMesh* CurMesh = Weapon->GetWeaponMesh() ? Weapon->GetWeaponMesh()->GetStaticMesh() : nullptr;
			const bool bNeedSolve = !Cache.bSolved
				|| Cache.WeaponMesh.Get() != CurMesh
				|| !Cache.GripPointLocal.Equals(Weapon->GetGripPointLocal(), 0.01)
				|| !Cache.HandleStartLocal.Equals(Weapon->GetHandleStartLocal(), 0.01)
				|| !Cache.HandleEndLocal.Equals(Weapon->GetHandleEndLocal(), 0.01)
				|| !FMath::IsNearlyEqual(Cache.HandleRadiusCm, Weapon->GetHandleRadiusWorldCm(), 0.02f);

			if (bNeedSolve)
			{
				SolveSwordGripForHand(Hand, Weapon, Source, PoseMesh, Cache);
			}

			const float Step = FMath::Max(DeltaSeconds, 0.0f);
			Cache.GripBlendAlpha = (Step > 0.0f) ? FMath::FInterpTo(Cache.GripBlendAlpha, 1.0f, Step, 20.0f) : 1.0f;
			Cache.CurrentPalmOffsetRel = (Step > 0.0f)
				? FMath::VInterpTo(Cache.CurrentPalmOffsetRel, Cache.TargetPalmOffsetRel, Step, 20.0f)
				: Cache.TargetPalmOffsetRel;
			Cache.bWasHeldLastTick = true;
		}
		else
		{
			if (Cache.bWasHeldLastTick)
			{
				const float Trigger = (Hand == EControllerHand::Left) ? HandIndexTriggerLeft : HandIndexTriggerRight;
				const float Thumb = (Hand == EControllerHand::Left) ? HandThumbUpLeft : HandThumbUpRight;
				SetHandPoseProperty(Hand, FName(TEXT("PoseAlphaIndexCurl")), Trigger);
				SetHandPoseProperty(Hand, FName(TEXT("PoseAlphaThumbUp")), Thumb);
				Cache.bWasHeldLastTick = false;
			}
			Cache.bSolved = false;
			Cache.GripBlendAlpha = 0.0f;
			Cache.TargetPalmOffsetRel = FVector::ZeroVector;
			FVector& ClampWorld = (Hand == EControllerHand::Left)
				? HeldWeaponClampOffsetWorldLeft
				: HeldWeaponClampOffsetWorldRight;
			ClampWorld = FVector::ZeroVector;
			const float Step = FMath::Max(DeltaSeconds, 0.0f);
			Cache.CurrentPalmOffsetRel = (Step > 0.0f)
				? FMath::VInterpTo(Cache.CurrentPalmOffsetRel, FVector::ZeroVector, Step, 16.0f)
				: FVector::ZeroVector;
		}
	}
}

void USaoVRHandsComponent::ApplySolvedWeaponGrip(
	UPoseableMeshComponent* PoseMesh,
	const FSaoHandFingerSpec (&Fingers)[5],
	const FSaoHandWeaponGripCache& Cache,
	float BaseGripAlpha) const
{
	if (!PoseMesh || !Cache.bSolved)
	{
		return;
	}

	const float ClampedBase = FMath::Clamp(BaseGripAlpha, 0.0f, 1.0f);
	const float Blend = FMath::Clamp(Cache.GripBlendAlpha, 0.0f, 1.0f);

	for (int32 f = 0; f < 5; ++f)
	{
		const FSaoHandFingerSpec& Spec = Fingers[f];
		if (!Spec.bValid)
		{
			continue;
		}

		// Средний/безымянный/мизинец стартуют с текущего сгиба грипа, указательный и большой — с нуля.
		const float StartAlpha = (f >= 1 && f <= 3) ? ClampedBase : 0.0f;
		for (int32 j = 0; j < 3; ++j)
		{
			const FSaoHandGripBone& Bone = Spec.Joints[j];
			const float EffectiveAlpha = FMath::Lerp(StartAlpha, Cache.FingerAlphas[f][j], Blend);
			if (EffectiveAlpha <= KINDA_SMALL_NUMBER || Bone.BoneName.IsNone())
			{
				continue;
			}

			FTransform BoneTransform = PoseMesh->GetBoneTransformByName(Bone.BoneName, EBoneSpaces::ComponentSpace);
			const FQuat PartialRotation = ComputeJointDeltaRotation(Bone.Axis, Bone.AngleRad, EffectiveAlpha);
			BoneTransform.SetRotation((BoneTransform.GetRotation() * PartialRotation).GetNormalized());
			PoseMesh->SetBoneTransformByName(Bone.BoneName, BoneTransform, EBoneSpaces::ComponentSpace);
		}
	}
}

void USaoVRHandsComponent::ApplyHandGripCurl(UPoseableMeshComponent* PoseMesh,
	const TArray<FSaoHandGripBone>& Bones, float Alpha) const
{
	if (!PoseMesh || Bones.Num() == 0)
	{
		return;
	}

	const float ClampedAlpha = FMath::Clamp(Alpha, 0.0f, 1.0f);
	if (ClampedAlpha <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	// РЎСѓСЃС‚Р°РІС‹ РёРґСѓС‚ РѕС‚ РїСЂРѕРєСЃРёРјР°Р»СЊРЅРѕРіРѕ Рє РґРёСЃС‚Р°Р»СЊРЅРѕРјСѓ: РїРѕРІРѕСЂРѕС‚ СЂРѕРґРёС‚РµР»СЏ СѓСЃРїРµРІР°РµС‚
	// РїСЂРёРјРµРЅРёС‚СЊСЃСЏ РґРѕ СЂРµР±С‘РЅРєР°, РїРѕСЌС‚РѕРјСѓ РґРµС‚Рё РЅР°СЃР»РµРґСѓСЋС‚ РґРІРёР¶РµРЅРёРµ.
	for (const FSaoHandGripBone& Bone : Bones)
	{
		FTransform BoneTransform = PoseMesh->GetBoneTransformByName(Bone.BoneName, EBoneSpaces::ComponentSpace);
		const FQuat PartialRotation = FQuat::Slerp(FQuat::Identity, Bone.DeltaRotation, ClampedAlpha);
		BoneTransform.SetRotation((BoneTransform.GetRotation() * PartialRotation).GetNormalized());
		PoseMesh->SetBoneTransformByName(Bone.BoneName, BoneTransform, EBoneSpaces::ComponentSpace);
	}
}

void USaoVRHandsComponent::UpdateHandGripPose()
{
	for (const EControllerHand Hand : { EControllerHand::Left, EControllerHand::Right })
	{
		USkeletalMeshComponent* Source = FindHandSourceMesh(Hand);
		UPoseableMeshComponent* PoseMesh = FindHandPoseMesh(Hand);
		if (!Source || !PoseMesh)
		{
			continue;
		}

		// РљРѕРЅС‚СЂРѕР»Р»РµСЂ РЅРµ С‚СЂРµРєР°РµС‚СЃСЏ вЂ” РєРёСЃС‚СЊ СЃРєСЂС‹С‚Р°. РљРѕРїРёСЂРѕРІР°С‚СЊ РµР№ РїРѕР·Сѓ Рё РіРЅСѓС‚СЊ
		// РїР°Р»СЊС†С‹ РЅРµР·Р°С‡РµРј: СЌС‚Рѕ РїРѕР»РЅС‹Р№ РїСЂРѕС…РѕРґ РїРѕ СЃРєРµР»РµС‚Сѓ РЅР° РєР°Р¶РґРѕР№ СЂСѓРєРµ.
		if (!PoseMesh->IsVisible())
		{
			continue;
		}

		PoseMesh->CopyPoseFromSkeletalComponent(Source);
		const float Alpha = (Hand == EControllerHand::Left) ? HandGripAlphaLeft : HandGripAlphaRight;
		const FSaoHandWeaponGripCache& GripCache = (Hand == EControllerHand::Left) ? WeaponGripCacheLeft : WeaponGripCacheRight;
		if (GetHeldWeaponForHand(Hand) != nullptr && GripCache.bSolved)
		{
			const FSaoHandFingerSpec (&Fingers)[5] = (Hand == EControllerHand::Left) ? HandFingersLeft : HandFingersRight;
			ApplySolvedWeaponGrip(PoseMesh, Fingers, GripCache, Alpha);
		}
		else
		{
			ApplyHandGripCurl(PoseMesh,
				Hand == EControllerHand::Left ? HandGripBonesLeft : HandGripBonesRight, Alpha);
		}
		// РџСЂРёРјРµРЅСЏРµРј СЃСЂР°Р·Сѓ: РІРёРґРёРјР°СЏ РєРёСЃС‚СЊ РЅРµ Р°РЅРёРјРёСЂСѓРµС‚СЃСЏ СЃР°РјР°, РµР№ РЅСѓР¶РµРЅ finalize.
		PoseMesh->RefreshBoneTransforms();
	}
}

void USaoVRHandsComponent::OnHandGripAxis(float Value, EControllerHand Hand)
{
	const float Alpha = FMath::Clamp(Value, 0.0f, 1.0f);
	float& StoredAlpha = (Hand == EControllerHand::Left) ? HandGripAlphaLeft : HandGripAlphaRight;
	const bool bWasBelowGrab = StoredAlpha < 0.6f;
	StoredAlpha = Alpha;

	// Р“СЂРёРї РїРµСЂРµС€Р°РіРЅСѓР» РїРѕСЂРѕРі вЂ” РїРѕРїС‹С‚РєР° РІР·СЏС‚СЊ РјРµС‡. РњРµС‡ С‚РµРїРµСЂСЊ РѕС‚РґРµР»СЊРЅС‹Р№ РѕР±СЉРµРєС‚,
	// РїРѕСЌС‚РѕРјСѓ Р±РµР· СЌС‚РѕРіРѕ РѕРЅ РІ СЂСѓРєСѓ РЅРµ РїРѕРїР°РґС‘С‚.
	if (bWasBelowGrab && Alpha >= 0.6f && GetSkillComponent())
	{
		GetSkillComponent()->TryGrab(Hand);
	}
}

void USaoVRHandsComponent::OnHandGripReset(EControllerHand Hand)
{
	if (Hand == EControllerHand::Left)
	{
		HandGripAlphaLeft = 0.0f;
	}
	else
	{
		HandGripAlphaRight = 0.0f;
	}

	// Р“СЂРёРї РѕС‚РїСѓС‰РµРЅ вЂ” РјРµС‡ РѕСЃС‚Р°С‘С‚СЃСЏ РІ РјРёСЂРµ С‚Р°Рј, РіРґРµ Р±С‹Р».
	if (GetSkillComponent())
	{
		GetSkillComponent()->ReleaseGrab(Hand);
	}
}

void USaoVRHandsComponent::OnHandPoseAxis(float Value, EControllerHand Hand, FName PropertyName)
{
	SetHandPoseProperty(Hand, PropertyName, Value);
}

void USaoVRHandsComponent::OnHandPoseConstant(float Value, EControllerHand Hand, FName PropertyName, float Constant)
{
	SetHandPoseProperty(Hand, PropertyName, Constant);
}

void USaoVRHandsComponent::SaoHandsCurl(float Grip, float Trigger)
{
	if (!Pawn)
	{
		return;
	}

	const float ClampedGrip = FMath::Clamp(Grip, 0.0f, 1.0f);
	const float ClampedTrigger = FMath::Clamp(Trigger, 0.0f, 1.0f);

	HandGripAlphaLeft = ClampedGrip;
	HandGripAlphaRight = ClampedGrip;
	for (const EControllerHand Hand : { EControllerHand::Left, EControllerHand::Right })
	{
		// РўСЂРё РїР°Р»СЊС†Р° (СЃСЂРµРґРЅРёР№/Р±РµР·С‹РјСЏРЅРЅС‹Р№/РјРёР·РёРЅРµС†) вЂ” РїСЂРѕС†РµРґСѓСЂРЅРѕ РїРѕ РіСЂРёРїСѓ;
		// СѓРєР°Р·Р°С‚РµР»СЊРЅС‹Р№ вЂ” СЃР»РѕРµРј AnimBP РїРѕ С‚СЂРёРіРіРµСЂСѓ.
		SetHandPoseProperty(Hand, FName(TEXT("PoseAlphaGrasp")), 0.0f);
		SetHandPoseProperty(Hand, FName(TEXT("PoseAlphaPoint")), 0.0f);
		SetHandPoseProperty(Hand, FName(TEXT("PoseAlphaIndexCurl")), ClampedTrigger);
	}

	// РџРµСЂРµСЃС‡РёС‚Р°С‚СЊ РІРёРґРёРјС‹Рµ РєРёСЃС‚Рё СЃСЂР°Р·Сѓ, С‡С‚РѕР±С‹ С‚РµСЃС‚ РЅРµ Р·Р°РІРёСЃРµР» РѕС‚ РїРѕСЂСЏРґРєР° С‚РёРєРѕРІ.
	UpdateHandGripPose();
	UE_LOG(LogSaoVR, Log, TEXT("SaoHandsCurl: grip=%.2f (3 РїР°Р»СЊС†Р°) trigger=%.2f (СѓРєР°Р·Р°С‚РµР»СЊРЅС‹Р№)"),
		ClampedGrip, ClampedTrigger);
}

void USaoVRHandsComponent::SaoHandsStatus()
{
	if (!Pawn)
	{
		return;
	}

	auto LogHand = [this](EControllerHand Hand, USkeletalMeshComponent* Source, UPoseableMeshComponent* PoseMesh)
	{
		UAnimInstance* AnimInstance = Source ? Source->GetAnimInstance() : nullptr;
		if (!AnimInstance || !PoseMesh)
		{
			UE_LOG(LogSaoVR, Warning, TEXT("hand %s: РЅРµС‚ РјРµС€Р° РёР»Рё AnimInstance"),
				Hand == EControllerHand::Left ? TEXT("left") : TEXT("right"));
			return;
		}

		auto ReadFloat = [AnimInstance](const TCHAR* PropertyName) -> float
		{
			FProperty* Property = AnimInstance->GetClass()->FindPropertyByName(FName(PropertyName));
			if (FFloatProperty* FloatProperty = CastField<FFloatProperty>(Property))
			{
				return FloatProperty->GetPropertyValue_InContainer(AnimInstance);
			}
			if (FDoubleProperty* DoubleProperty = CastField<FDoubleProperty>(Property))
			{
				return static_cast<float>(DoubleProperty->GetPropertyValue_InContainer(AnimInstance));
			}
			return -1.0f;
		};
		float MirrorValue = -1.0f;
		if (FBoolProperty* MirrorProperty = FindFProperty<FBoolProperty>(AnimInstance->GetClass(), FName(TEXT("bMirror"))))
		{
			MirrorValue = MirrorProperty->GetPropertyValue_InContainer(AnimInstance) ? 1.0f : 0.0f;
		}

		UE_LOG(LogSaoVR, Log,
			TEXT("hand %s: anim=%s mirror=%d grasp=%.2f index=%.2f point=%.2f thumb=%.2f gripAlpha=%.2f/%d joints"),
			Hand == EControllerHand::Left ? TEXT("left") : TEXT("right"),
			*AnimInstance->GetClass()->GetName(),
			FMath::RoundToInt(MirrorValue),
			ReadFloat(TEXT("PoseAlphaGrasp")),
			ReadFloat(TEXT("PoseAlphaIndexCurl")),
			ReadFloat(TEXT("PoseAlphaPoint")),
			ReadFloat(TEXT("PoseAlphaThumbUp")),
			Hand == EControllerHand::Left ? HandGripAlphaLeft : HandGripAlphaRight,
			(Hand == EControllerHand::Left ? HandGripBonesLeft : HandGripBonesRight).Num());

		// РљРѕСЃС‚Рё РІ component space: РїРѕ РЅРёРј РІРёРґРЅРѕ, С‡С‚Рѕ РїРѕР·Р° РґРѕРµС…Р°Р»Р° РґРѕ СЃРєРµР»РµС‚Р°,
		// Р° РЅРµ РѕСЃС‚Р°Р»Р°СЃСЊ С‚РѕР»СЊРєРѕ С‡РёСЃР»РѕРј РІ AnimBP (СЃСЂР°РІРЅРёРІР°С‚СЊ РґРѕ/РїРѕСЃР»Рµ SaoHandsCurl).
		const TCHAR* Suffix = (Hand == EControllerHand::Left) ? TEXT("_l") : TEXT("_r");
		const FVector IndexTip = PoseMesh->GetBoneLocation(
			FName(*FString::Printf(TEXT("index_03%s"), Suffix)), EBoneSpaces::ComponentSpace);
		const FVector MiddleTip = PoseMesh->GetBoneLocation(
			FName(*FString::Printf(TEXT("middle_03%s"), Suffix)), EBoneSpaces::ComponentSpace);
		UE_LOG(LogSaoVR, Log,
			TEXT("hand %s bones: index_tip=(%.2f %.2f %.2f) middle_tip=(%.2f %.2f %.2f)"),
			Hand == EControllerHand::Left ? TEXT("left") : TEXT("right"),
			IndexTip.X, IndexTip.Y, IndexTip.Z, MiddleTip.X, MiddleTip.Y, MiddleTip.Z);
	};

	LogHand(EControllerHand::Left, HandLeftSourceMesh, HandLeftMesh);
	LogHand(EControllerHand::Right, HandRightSourceMesh, HandRightMesh);
}

void USaoVRHandsComponent::SaoHandsSelfTest()
{
	if (!Pawn)
	{
		return;
	}

	// РўРµСЃС‚ Р±РµР· С€Р»РµРјР°: РїСЂРѕС†РµРґСѓСЂРЅС‹Р№ РіСЂРёРї С‚СЂС‘С… РїР°Р»СЊС†РµРІ + СЃР»РѕР№ IndexCurl, РїСЂРёРЅСѓРґРёС‚РµР»СЊРЅС‹Р№
	// РїРµСЂРµСЃС‡С‘С‚ AnimBP Рё СЃСЂР°РІРЅРµРЅРёРµ РєРѕСЃС‚РµР№ Р’РР”РРњРћР™ (PoseableMesh) РєРёСЃС‚Рё РґРѕ/РїРѕСЃР»Рµ.
	auto TestHand = [this](EControllerHand Hand) -> bool
	{
		const TCHAR* HandName = (Hand == EControllerHand::Left) ? TEXT("left") : TEXT("right");
		USkeletalMeshComponent* Source = FindHandSourceMesh(Hand);
		UPoseableMeshComponent* PoseMesh = FindHandPoseMesh(Hand);
		UAnimInstance* AnimInstance = Source ? Source->GetAnimInstance() : nullptr;
		if (!AnimInstance || !PoseMesh)
		{
			UE_LOG(LogSaoVR, Error, TEXT("hand self-test %s: FAIL, РЅРµС‚ РёСЃС‚РѕС‡РЅРёРєР°/AnimInstance/РІРёРґРёРјРѕР№ РєРёСЃС‚Рё"), HandName);
			return false;
		}

		// РЎР°РјРѕС‚РµСЃС‚ РґРѕР»Р¶РµРЅ РїСЂРѕРІРµСЂСЏС‚СЊ РїРѕР·Сѓ РЅРµР·Р°РІРёСЃРёРјРѕ РѕС‚ С‚СЂРµРєРёРЅРіР°: Р±РµР· С€Р»РµРјР°
		// РєРѕРЅС‚СЂРѕР»Р»РµСЂ РјРѕР¶РµС‚ Р±С‹С‚СЊ not tracked, Рё РєРёСЃС‚СЊ СЃРєСЂС‹С‚Р°. РРЅР°С‡Рµ visibility-gate
		// РІ UpdateHandGripPose РїСЂРѕРїСѓСЃС‚РёС‚ РєРѕРїРёСЂРѕРІР°РЅРёРµ Рё С‚РµСЃС‚ РґР°СЃС‚ Р»РѕР¶РЅС‹Р№ FAIL.
		const bool bWasVisible = PoseMesh->IsVisible();
		PoseMesh->SetVisibility(true);

		const TCHAR* Suffix = (Hand == EControllerHand::Left) ? TEXT("_l") : TEXT("_r");
		const FName IndexTipBone(*FString::Printf(TEXT("index_03%s"), Suffix));
		const FName MiddleTipBone(*FString::Printf(TEXT("middle_03%s"), Suffix));

		auto SetGrip = [this, Hand](float Alpha)
		{
			if (Hand == EControllerHand::Left)
			{
				HandGripAlphaLeft = Alpha;
			}
			else
			{
				HandGripAlphaRight = Alpha;
			}
		};
		auto SetIndexCurl = [this, Hand](float Alpha)
		{
			SetHandPoseProperty(Hand, FName(TEXT("PoseAlphaIndexCurl")), Alpha);
		};

		// РџРµСЂРµСЃС‡РёС‚Р°С‚СЊ AnimBP-РёСЃС‚РѕС‡РЅРёРє Рё СЃРєРѕРїРёСЂРѕРІР°С‚СЊ РїРѕР·Сѓ РЅР° РІРёРґРёРјСѓСЋ РєРёСЃС‚СЊ.
		auto Evaluate = [this, Source]()
		{
			Source->TickPose(1.0f / 60.0f, /*bNeedsValidRootMotion=*/false);
			Source->RefreshBoneTransforms();
			UpdateHandGripPose();
		};

		// РџРѕРєРѕР№.
		SetGrip(0.0f);
		SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaGrasp")), 0.0f);
		const bool bCurlPropertyOk = SetAnimFloatByName(AnimInstance, FName(TEXT("PoseAlphaIndexCurl")), 0.0f);
		Evaluate();
		const FVector RestIndex = PoseMesh->GetBoneLocation(IndexTipBone, EBoneSpaces::ComponentSpace);
		const FVector RestMiddle = PoseMesh->GetBoneLocation(MiddleTipBone, EBoneSpaces::ComponentSpace);

		// Р¤Р°Р·Р° 1 вЂ” С‚РѕР»СЊРєРѕ РіСЂРёРї: СЃСЂРµРґРЅРёР№/Р±РµР·С‹РјСЏРЅРЅС‹Р№/РјРёР·РёРЅРµС† РіРЅСѓС‚СЃСЏ, СѓРєР°Р·Р°С‚РµР»СЊРЅС‹Р№ СЃС‚РѕРёС‚.
		SetGrip(1.0f);
		Evaluate();
		const FVector GripIndex = PoseMesh->GetBoneLocation(IndexTipBone, EBoneSpaces::ComponentSpace);
		const FVector GripMiddle = PoseMesh->GetBoneLocation(MiddleTipBone, EBoneSpaces::ComponentSpace);
		const float GripIndexDelta = FVector::Dist(RestIndex, GripIndex);
		const float GripMiddleDelta = FVector::Dist(RestMiddle, GripMiddle);

		// Р¤Р°Р·Р° 2 вЂ” С‚РѕР»СЊРєРѕ С‚СЂРёРіРіРµСЂ: РіРЅС‘С‚СЃСЏ РѕРґРёРЅ СѓРєР°Р·Р°С‚РµР»СЊРЅС‹Р№.
		SetGrip(0.0f);
		SetIndexCurl(1.0f);
		Evaluate();
		const FVector TriggerIndex = PoseMesh->GetBoneLocation(IndexTipBone, EBoneSpaces::ComponentSpace);
		const FVector TriggerMiddle = PoseMesh->GetBoneLocation(MiddleTipBone, EBoneSpaces::ComponentSpace);
		const float TriggerIndexDelta = FVector::Dist(RestIndex, TriggerIndex);
		const float TriggerMiddleDelta = FVector::Dist(RestMiddle, TriggerMiddle);

		// Р¤Р°Р·Р° 3 вЂ” gate СЃРєСЂС‹С‚РѕР№ РєРёСЃС‚Рё. РЎРєСЂС‹С‚Р°СЏ РєРёСЃС‚СЊ РЅРµ РґРѕР»Р¶РЅР° РєРѕРїРёСЂРѕРІР°С‚СЊ РїРѕР·Сѓ:
		// РёРјРµРЅРЅРѕ РЅР° СЌС‚РѕРј РґРµСЂР¶РёС‚СЃСЏ СЌРєРѕРЅРѕРјРёСЏ РєР°РґСЂР°, Рё РёРјРµРЅРЅРѕ СЌС‚Рѕ Р»РѕРјР°РµС‚СЃСЏ, РµСЃР»Рё
		// UpdateHandVisibility РїРµСЂРµСЃС‚Р°РЅРµС‚ РїРѕРєР°Р·С‹РІР°С‚СЊ РєРёСЃС‚СЊ. РљРѕСЃС‚Рё С‡РёС‚Р°СЋС‚СЃСЏ Рё Сѓ
		// СЃРєСЂС‹С‚РѕРіРѕ РјРµС€Р°, РїРѕСЌС‚РѕРјСѓ РїСЂРѕРІРµСЂРєР° РІРѕР·РјРѕР¶РЅР° Р±РµР· С€Р»РµРјР° Рё Р±РµР· СЂРµРЅРґРµСЂР°.
		SetGrip(1.0f);
		const FVector BeforeHideMiddle = PoseMesh->GetBoneLocation(MiddleTipBone, EBoneSpaces::ComponentSpace);
		PoseMesh->SetVisibility(false);
		Evaluate();
		const FVector HiddenMiddle = PoseMesh->GetBoneLocation(MiddleTipBone, EBoneSpaces::ComponentSpace);
		const float HiddenCopyDelta = FVector::Dist(BeforeHideMiddle, HiddenMiddle);
		PoseMesh->SetVisibility(true);
		Evaluate();
		// РџРѕР»РѕР¶РёС‚РµР»СЊРЅС‹Р№ РєРѕРЅС‚СЂРѕР»СЊ Рє С„Р°Р·Рµ 3: РїРѕСЃР»Рµ РІРѕР·РІСЂР°С‚Р° РІРёРґРёРјРѕСЃС‚Рё РїРѕР·Р° СЃРЅРѕРІР°
		// РїСЂРёРјРµРЅСЏРµС‚СЃСЏ. Р‘РµР· РЅРµРіРѕ В«hidden-copy в‰€ 0В» РїСЂРѕС…РѕРґРёР» Р±С‹ Рё Сѓ СЃР»РѕРјР°РЅРЅРѕРіРѕ gate,
		// РєРѕС‚РѕСЂС‹Р№ РїРµСЂРµСЃС‚Р°Р» РєРѕРїРёСЂРѕРІР°С‚СЊ РїРѕР·Сѓ РІРѕРѕР±С‰Рµ.
		const FVector ShownMiddle = PoseMesh->GetBoneLocation(MiddleTipBone, EBoneSpaces::ComponentSpace);
		const float ShownCurlDelta = FVector::Dist(RestMiddle, ShownMiddle);

		// Р’РѕР·РІСЂР°С‚ РІ РїРѕРєРѕР№.
		SetIndexCurl(0.0f);
		SetGrip(0.0f);
		Evaluate();
		const FVector RestoredIndex = PoseMesh->GetBoneLocation(IndexTipBone, EBoneSpaces::ComponentSpace);
		const float RestoreDelta = FVector::Dist(RestIndex, RestoredIndex);

		const int32 NumGripBones = (Hand == EControllerHand::Left) ? HandGripBonesLeft.Num() : HandGripBonesRight.Num();
		// РР·РѕР»СЏС†РёСЏ: РіСЂРёРї РґРІРёРіР°РµС‚ СЃСЂРµРґРЅРёР№ Рё РќР• РґРІРёРіР°РµС‚ СѓРєР°Р·Р°С‚РµР»СЊРЅС‹Р№; С‚СЂРёРіРіРµСЂ РЅР°РѕР±РѕСЂРѕС‚.
		const bool bGripIsolated = NumGripBones > 0 && GripMiddleDelta > 1.0f && GripIndexDelta < 0.5f;
		const bool bTriggerIsolated = TriggerIndexDelta > 1.0f && TriggerMiddleDelta < 0.5f;
		// РЎРєСЂС‹С‚Р°СЏ РєРёСЃС‚СЊ РЅРµ СЃРєРѕРїРёСЂРѕРІР°Р»Р° РїРѕР·Сѓ: РїРѕР·РёС†РёСЏ РЅРµ РёР·РјРµРЅРёР»Р°СЃСЊ РїСЂРё grip=1.
		const bool bHiddenSkipped = HiddenCopyDelta < 0.05f;
		// ...Рё РІРёРґРёРјР°СЏ РєРёСЃС‚СЊ РїРѕСЃР»Рµ СЌС‚РѕРіРѕ РїРѕР·Сѓ РІСЃС‘-С‚Р°РєРё РїСЂРёРјРµРЅРёР»Р°.
		const bool bVisibleApplied = ShownCurlDelta > 1.0f;
		const bool bPass = bCurlPropertyOk && bGripIsolated && bTriggerIsolated
			&& bHiddenSkipped && bVisibleApplied && RestoreDelta < 0.5f;
		if (bPass)
		{
			UE_LOG(LogSaoVR, Log,
				TEXT("hand self-test %s: PASS (%d joints) | grip: middle %.2f / index %.2f cm | trigger: index %.2f / middle %.2f cm | hidden-copy %.2f cm | restored %.2f cm"),
				HandName, NumGripBones, GripMiddleDelta, GripIndexDelta,
				TriggerIndexDelta, TriggerMiddleDelta, HiddenCopyDelta, RestoreDelta);
		}
		else
		{
			UE_LOG(LogSaoVR, Error,
				TEXT("hand self-test %s: FAIL (%d joints) | grip: middle %.2f / index %.2f cm | trigger: index %.2f / middle %.2f cm | hidden-copy %.2f cm (need <0.05) | restored %.2f cm"),
				HandName, NumGripBones, GripMiddleDelta, GripIndexDelta,
				TriggerIndexDelta, TriggerMiddleDelta, HiddenCopyDelta, RestoreDelta);
		}

		// Р’РѕР·РІСЂР°С‰Р°РµРј РїСЂРµР¶РЅСЋСЋ РІРёРґРёРјРѕСЃС‚СЊ: С‚РµСЃС‚ РЅРµ РґРѕР»Р¶РµРЅ РѕСЃС‚Р°РІР»СЏС‚СЊ РєРёСЃС‚СЊ РІРєР»СЋС‡С‘РЅРЅРѕР№.
		PoseMesh->SetVisibility(bWasVisible);
		return bPass;
	};

	const bool bLeftPass = TestHand(EControllerHand::Left);
	const bool bRightPass = TestHand(EControllerHand::Right);
	if (bLeftPass && bRightPass)
	{
		UE_LOG(LogSaoVR, Log, TEXT("hand self-test: PASS (РѕР±Рµ РєРёСЃС‚Рё)"));
	}
	else
	{
		UE_LOG(LogSaoVR, Error, TEXT("hand self-test: FAIL (left=%d right=%d)"),
			bLeftPass ? 1 : 0, bRightPass ? 1 : 0);
	}
}

void USaoVRHandsComponent::SaoHandsPose(float Pitch, float Yaw, float Roll)
{
	if (!Pawn)
	{
		return;
	}

	HandOffsetRotationLeft = FRotator(Pitch, Yaw, Roll);
	HandOffsetRotationRight = FRotator(Pitch, Yaw, Roll);
	ApplyHandPose();
	UE_LOG(LogSaoVR, Log, TEXT("SaoHandsPose (РѕР±Рµ): pitch=%.1f yaw=%.1f roll=%.1f"), Pitch, Yaw, Roll);
}

void USaoVRHandsComponent::SaoHandsPoseLeft(float Pitch, float Yaw, float Roll)
{
	if (!Pawn)
	{
		return;
	}

	HandOffsetRotationLeft = FRotator(Pitch, Yaw, Roll);
	ApplyHandPose();
	UE_LOG(LogSaoVR, Log, TEXT("SaoHandsPoseLeft: pitch=%.1f yaw=%.1f roll=%.1f"), Pitch, Yaw, Roll);
}

void USaoVRHandsComponent::SaoHandsPoseRight(float Pitch, float Yaw, float Roll)
{
	if (!Pawn)
	{
		return;
	}

	HandOffsetRotationRight = FRotator(Pitch, Yaw, Roll);
	ApplyHandPose();
	UE_LOG(LogSaoVR, Log, TEXT("SaoHandsPoseRight: pitch=%.1f yaw=%.1f roll=%.1f"), Pitch, Yaw, Roll);
}
