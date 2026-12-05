// Copyright Epic Games, Inc. All Rights Reserved.

#include "Hostility/SaoHostilityMarkerComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Hostility/SaoHostilityComponent.h"
#include "Hostility/SaoHostilityMarkerWidget.h"
#include "Net/SaoNet.h"

USaoHostilityMarkerComponent::USaoHostilityMarkerComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;

	SetWidgetSpace(EWidgetSpace::World);
	SetDrawSize(FVector2D(USaoHostilityMarkerWidget::CanvasSize, USaoHostilityMarkerWidget::CanvasSize));
	SetPivot(FVector2D(0.5f, 0.5f));
	SetTwoSided(true);
	SetBlendMode(EWidgetBlendMode::Transparent);
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetWidgetClass(USaoHostilityMarkerWidget::StaticClass());
	SetVisibility(false);
}

void USaoHostilityMarkerComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!GetUserWidgetObject())
	{
		InitWidget();
	}

	if (USaoHostilityMarkerWidget* MarkerWidget = Cast<USaoHostilityMarkerWidget>(GetUserWidgetObject()))
	{
		MarkerWidget->SetMarkerColor(MarkerColor);
	}

	UpdateMarkerScale();

	UpdateTransform();
	UpdateVisibilityForViewer();
}

void USaoHostilityMarkerComponent::UpdateMarkerScale()
{
	const float CreatureHeightCm = GetOwnerCreatureHeightCm();

	float WidthCm = FMath::Max(1.0f, MarkerWidthCm);
	if (bAdaptSizeToCreature && CreatureHeightCm > 1.0f)
	{
		const float HeightRatio = CreatureHeightCm / FMath::Max(1.0f, ReferenceCreatureHeightCm);
		WidthCm *= FMath::Pow(HeightRatio, FMath::Clamp(AdaptiveSizeExponent, 0.0f, 1.0f));
	}
	WidthCm = FMath::Clamp(WidthCm, FMath::Min(MinMarkerWidthCm, MaxMarkerWidthCm), MaxMarkerWidthCm);

	const float HeightCm = WidthCm * FMath::Max(1.0f, MarkerAspectRatio);
	CurrentMarkerSizeCm = FVector2D(WidthCm, HeightCm);

	// Плоскость ромба — локальные Y (ширина) и Z (высота); X — нормаль, её не трогаем.
	const float Canvas = FMath::Max(1.0f, USaoHostilityMarkerWidget::CanvasSize);
	SetRelativeScale3D(FVector(1.0f, WidthCm / Canvas, HeightCm / Canvas));
}

float USaoHostilityMarkerComponent::GetOwnerCreatureHeightCm() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return ReferenceCreatureHeightCm;
	}

	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		if (const UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
		{
			return Capsule->GetScaledCapsuleHalfHeight() * 2.0f;
		}
	}

	FVector Origin = FVector::ZeroVector;
	FVector Extent = FVector::ZeroVector;
	Owner->GetActorBounds(true, Origin, Extent);
	return FMath::Max(1.0f, Extent.Z * 2.0f);
}

void USaoHostilityMarkerComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);
}

void USaoHostilityMarkerComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// Компонент враждебности — источник истины по цвету.
	if (const USaoHostilityComponent* Hostility = FindHostility())
	{
		const ESaoHostilityColor Color = Hostility->GetColor();
		if (Color != MarkerColor)
		{
			SetMarkerColor(Color);
		}
	}

	// Размер под габариты владельца пересчитываем не каждый кадр: акторы редко меняют рост.
	SizeUpdateAccumulator += DeltaTime;
	if (SizeUpdateAccumulator >= FMath::Max(0.05f, SizeUpdateInterval))
	{
		SizeUpdateAccumulator = 0.0f;
		UpdateMarkerScale();
	}

	UpdateTransform();
	UpdateVisibilityForViewer();
}

USaoHostilityComponent* USaoHostilityMarkerComponent::FindHostility() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<USaoHostilityComponent>() : nullptr;
}

void USaoHostilityMarkerComponent::SetMarkerColor(ESaoHostilityColor NewColor)
{
	MarkerColor = NewColor;
	if (USaoHostilityMarkerWidget* MarkerWidget = Cast<USaoHostilityMarkerWidget>(GetUserWidgetObject()))
	{
		MarkerWidget->SetMarkerColor(NewColor);
	}
}

ESaoMarkerAnchor USaoHostilityMarkerComponent::ResolveAnchorMode() const
{
	if (Anchor != ESaoMarkerAnchor::Auto)
	{
		return Anchor;
	}

	// И у людей, и у мобов ромб должен парить НАД существом, а не внутри корпуса.
	return ESaoMarkerAnchor::AboveHead;
}

FVector USaoHostilityMarkerComponent::ComputeAnchorLocation() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return GetComponentLocation();
	}

	const ESaoMarkerAnchor Mode = ResolveAnchorMode();
	const FVector Base = Owner->GetActorLocation();
	float AnchorZ = Base.Z;

	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		// Капсула пешки — надёжная "голова" (верх) и "середина тела" (центр).
		if (const UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
		{
			const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
			AnchorZ = Capsule->GetComponentLocation().Z + (Mode == ESaoMarkerAnchor::AboveHead ? HalfHeight : 0.0f);
		}
	}
	else
	{
		FVector Origin = FVector::ZeroVector;
		FVector Extent = FVector::ZeroVector;
		Owner->GetActorBounds(true, Origin, Extent);
		AnchorZ = Origin.Z + (Mode == ESaoMarkerAnchor::AboveHead ? Extent.Z : 0.0f);
	}

	return FVector(Base.X, Base.Y, AnchorZ + HeightAboveAnchorCm);
}

FVector USaoHostilityMarkerComponent::ComputeMarkerWorldLocation() const
{
	const FVector AnchorLocation = ComputeAnchorLocation();

	// Ромб моба стоит на середине тела (+30 см), то есть внутри корпуса. Чтобы его
	// было видно, а не "утопить" в меше, выносим точку к камере на толщину тела
	// вдоль луча. Вертикальное смещение (30 см от середины) при этом не меняется.
	if (!bKeepInFrontOfBody || ResolveAnchorMode() != ESaoMarkerAnchor::AboveBodyCenter)
	{
		return AnchorLocation;
	}

	const AActor* Owner = GetOwner();
	const UWorld* World = GetWorld();
	const APlayerController* PC = SaoNet::GetLocalPlayerController(World);
	const APlayerCameraManager* CameraManager = PC ? PC->PlayerCameraManager : nullptr;
	if (!Owner || !CameraManager)
	{
		return AnchorLocation;
	}

	FVector ToCamera = CameraManager->GetCameraLocation() - AnchorLocation;
	ToCamera.Z = 0.0f;
	if (!ToCamera.Normalize())
	{
		return AnchorLocation;
	}

	FVector Origin = FVector::ZeroVector;
	FVector Extent = FVector::ZeroVector;
	Owner->GetActorBounds(true, Origin, Extent);
	// Опора AABB вдоль направления на камеру — насколько тело выпирает в эту сторону.
	const float BodyDepth = FMath::Abs(Extent.X * ToCamera.X) + FMath::Abs(Extent.Y * ToCamera.Y);
	const float Offset = FMath::Min(BodyDepth + BodySurfaceOffsetCm, MaxBodySurfaceOffsetCm);

	return AnchorLocation + ToCamera * Offset;
}

void USaoHostilityMarkerComponent::UpdateTransform()
{
	const FVector Target = ComputeMarkerWorldLocation();
	SetWorldLocation(Target, false, nullptr, ETeleportType::None);

	if (bFaceViewCamera)
	{
		if (const UWorld* World = GetWorld())
		{
			if (const APlayerController* PC = SaoNet::GetLocalPlayerController(World))
			{
				if (const APlayerCameraManager* CameraManager = PC->PlayerCameraManager)
				{
					const FVector CameraLocation = CameraManager->GetCameraLocation();
					if (!CameraLocation.Equals(Target, 1.0f))
					{
						// Ромб — плоскость с нормалью по +X компонента; смотрит на камеру.
						SetWorldRotation((CameraLocation - Target).Rotation(), false, nullptr, ETeleportType::None);
					}
				}
			}
		}
	}
}

bool USaoHostilityMarkerComponent::IsLocalPlayerOwner() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	const APlayerController* PC = SaoNet::GetLocalPlayerController(World);
	return PC != nullptr && PC->GetPawn() == GetOwner();
}

void USaoHostilityMarkerComponent::UpdateVisibilityForViewer()
{
	const bool bShouldBeVisible = !(bHideForLocalPlayer && IsLocalPlayerOwner());
	if (GetVisibleFlag() != bShouldBeVisible)
	{
		SetVisibility(bShouldBeVisible, true);
	}
}