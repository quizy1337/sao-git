// Copyright Epic Games, Inc. All Rights Reserved.

#include "Net/SaoRemoteAvatar.h"

#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/SkeletalMesh.h"
#include "Logging/LogMacros.h"
#include "Net/SaoVRPoseComponent.h"
#include "Net/SaoVRPoseSnapshot.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoRemoteAvatar, Log, All);

namespace
{
	// Пути повторяют Perf/SaoMPAvatarProxy.cpp:23-24 — других кистей манекена в Content нет.
	// Скелет SK_MannequinsXR общий, поэтому AnimBP не нужен: меш рисуется в ref-позе.
	const TCHAR* const GLeftHandMeshPath = TEXT("/Game/XRMannequins/Meshes/SKM_MannyXR_left.SKM_MannyXR_left");
	const TCHAR* const GRightHandMeshPath = TEXT("/Game/XRMannequins/Meshes/SKM_MannyXR_right.SKM_MannyXR_right");

	/**
	 * Кисть удалённого игрока — картинка, а не физическое тело: ни коллизии, ни
	 * overlap-запросов, ни влияния на навигацию. Тень выключена полностью: в стерео
	 * это лишний проход теней на каждый кадр, а тень чужой руки ничего не сообщает.
	 */
	void MarkHandComponent(USkeletalMeshComponent* Hand)
	{
		if (!Hand)
		{
			return;
		}

		Hand->SetMobility(EComponentMobility::Movable);
		Hand->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Hand->SetGenerateOverlapEvents(false);
		Hand->SetCanEverAffectNavigation(false);
		Hand->SetCastShadow(false);
		Hand->bCastDynamicShadow = false;
	}
}

ASaoRemoteAvatar::ASaoRemoteAvatar()
{
	PrimaryActorTick.bCanEverTick = true;

	// Интервал НЕ задаём (0.0 = каждый кадр). Причина: источник тикает на 25 Гц, но
	// SampleInterpolatedPose отдаёт позу, интерполированную между снимками, то есть
	// новые значения есть каждый кадр. Кисть проходит до 4 м/с (предел в
	// SaoVRPoseSnapshot.h), поэтому при 30 Гц шаг был бы ~13 см, при 90 Гц ~4.4 см —
	// в стерео на вытянутой руке 13 см читаются как рывки. Сэмпл стоит один проход
	// по буферу (<=32 снимка) без аллокаций, а кормит он скелетный меш, обновление
	// которого дороже на порядки: экономить на частоте сэмпла нечего.
	PrimaryActorTick.TickInterval = 0.0f;

	// Аватар — локальная картинка из уже реплицированной позы. Ставим явно, чтобы
	// никто потом не считал актор участником сети.
	bReplicates = false;
	// Радиус куллинга 100 м (10 000 см в квадрате). На нереплицируемый актор значение
	// не влияет: держим его для случая, если позже появится серверная копия.
	SetNetCullDistanceSquared(10000.0f * 10000.0f);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Root->SetMobility(EComponentMobility::Movable);

	// Голова — только точка: HMD-меша в проекте нет, а пивот бесплатен.
	Head = CreateDefaultSubobject<USceneComponent>(TEXT("Head"));
	Head->SetupAttachment(Root);
	Head->SetMobility(EComponentMobility::Movable);

	LeftHand = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("LeftHand"));
	LeftHand->SetupAttachment(Root);
	MarkHandComponent(LeftHand);

	RightHand = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("RightHand"));
	RightHand->SetupAttachment(Root);
	MarkHandComponent(RightHand);
}

void ASaoRemoteAvatar::BeginPlay()
{
	Super::BeginPlay();

	// Ни коллизии, ни урона: аватар не участвует в геймплее вообще.
	SetActorEnableCollision(false);
	SetCanBeDamaged(false);

	LoadHandMeshes();
}

void ASaoRemoteAvatar::LoadHandMeshes()
{
	if (USkeletalMesh* LeftAsset = LoadObject<USkeletalMesh>(nullptr, GLeftHandMeshPath))
	{
		LeftHand->SetSkeletalMeshAsset(LeftAsset);
	}
	else
	{
		UE_LOG(LogSaoRemoteAvatar, Warning, TEXT("%s: не найден ассет %s"), *GetNameSafe(this), GLeftHandMeshPath);
	}

	if (USkeletalMesh* RightAsset = LoadObject<USkeletalMesh>(nullptr, GRightHandMeshPath))
	{
		RightHand->SetSkeletalMeshAsset(RightAsset);
	}
	else
	{
		UE_LOG(LogSaoRemoteAvatar, Warning, TEXT("%s: не найден ассет %s"), *GetNameSafe(this), GRightHandMeshPath);
	}
}

void ASaoRemoteAvatar::SetPoseSource(USaoVRPoseComponent* InSource)
{
	PoseSource = InSource;
}

FRotator ASaoRemoteAvatar::MakeHandWorldRotation(const FRotator& TrackerRotation, const FRotator& SeatRotation)
{
	// Сначала посадка кисти в осях контроллера, затем поворот самого контроллера —
	// так же, как это делает вложенность MotionController -> меш кисти в риге.
	// Quaternion()/Rotator() — проверенные в 5.8 конверсии (Math/Rotator.h:916,
	// Math/Quat.h:1465); конструктора FQuat(FRotator) в этом движке нет.
	return (TrackerRotation.Quaternion() * SeatRotation.Quaternion()).Rotator();
}

void ASaoRemoteAvatar::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Скрытый аватар не обновляем: Tick не отключаем (актор может быть скрыт на кадр),
	// но и работу не делаем.
	if (IsHidden())
	{
		return;
	}

	const USaoVRPoseComponent* Source = PoseSource.Get();
	if (!Source)
	{
		return;
	}

	FSaoVRPoseSnapshot Pose;
	// Задержка берётся у самого источника (0.12 с), а не константой: если её поменяют
	// в компоненте, аватар поедет за ней без правки этого файла.
	if (!Source->SampleInterpolatedPose(Source->GetInterpDelaySeconds(), Pose))
	{
		return;
	}

	// Поза в снимке уже мировая (см. SaoVRPoseSnapshot.h), поэтому применяем как мировую.
	// ETeleportType::TeleportPhysics: это сетевая поза, а не движение физического тела.
	if (Head)
	{
		Head->SetWorldLocationAndRotation(Pose.HeadLocation, Pose.HeadRotation, false, nullptr, ETeleportType::TeleportPhysics);
	}

	if (LeftHand)
	{
		const FRotator WorldRotation = MakeHandWorldRotation(Pose.LeftHandRotation, HandSeatRotationLeft);
		LeftHand->SetWorldLocationAndRotation(Pose.LeftHandLocation, WorldRotation, false, nullptr, ETeleportType::TeleportPhysics);
	}

	if (RightHand)
	{
		const FRotator WorldRotation = MakeHandWorldRotation(Pose.RightHandRotation, HandSeatRotationRight);
		RightHand->SetWorldLocationAndRotation(Pose.RightHandLocation, WorldRotation, false, nullptr, ETeleportType::TeleportPhysics);
	}

	// Грипы (Pose.LeftGrip / RightGrip) намеренно не применяются: сгиб пальцев в проекте
	// живёт в ABP_MannequinsXR и в USaoVRHandsComponent, а у аватара нет AnimInstance —
	// отработанного способа гнуть эти меши без AnimBP в коде нет (в Perf/SaoMPAvatarProxy
	// кисти крутятся только idle-клипом). Когда появится — здесь одна строка на кисть.
}