// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/SaoHitMarkComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/SaoNet.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoHitMark, Log, All);

USaoHitMarkComponent::USaoHitMarkComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;

	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCastShadow(false);
	SetCanEverAffectNavigation(false);
	bUseAsyncCooking = false;
	SetTranslucentSortPriority(12);
}

void USaoHitMarkComponent::ShowHit(const TArray<FVector>& WorldPath)
{
	AActor* Owner = GetOwner();
	if (!Owner || WorldPath.Num() < 2)
	{
		return;
	}

	// Лента в локальных координатах цели: цель может двигаться, а след должен
	// остаться на том месте тела, где прошёл клинок.
	const FTransform ToLocal = Owner->GetActorTransform().Inverse();
	LocalPath.Reset(WorldPath.Num());
	for (const FVector& Point : WorldPath)
	{
		LocalPath.Add(ToLocal.TransformPosition(Point));
	}

	AgeSeconds = 0.0f;
	bActive = true;

	if (!MarkMaterial)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Skills/Materials/M_SaoTrail.M_SaoTrail"));
		if (Base)
		{
			MarkMaterial = UMaterialInstanceDynamic::Create(Base, this);
			SetMaterial(0, MarkMaterial);
		}
	}
	if (MarkMaterial)
	{
		MarkMaterial->SetVectorParameterValue(TEXT("TrailColor"), HitMarkColor);
		MarkMaterial->SetScalarParameterValue(TEXT("TrailIntensity"), 1.6f);
	}

	RebuildFromPath();
}

void USaoHitMarkComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bActive)
	{
		return;
	}

	AgeSeconds += DeltaTime;
	const float Alpha = FMath::Clamp(1.0f - AgeSeconds / FMath::Max(HitMarkLifeTimeSeconds, 0.01f), 0.0f, 1.0f);
	if (Alpha <= 0.0f)
	{
		bActive = false;
		ClearAllMeshSections();
		return;
	}

	// Гасим через цвет вершин: материал unlit, альфа может не участвовать в бленде.
	const int32 NumVerts = LocalPath.Num() * 2;
	TArray<FLinearColor> Colors;
	Colors.SetNumUninitialized(NumVerts);
	const int32 Count = LocalPath.Num();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		// Мягкие концы: полоса не обрывается резко на первом и последнем сэмпле.
		const float Edge = FMath::Sin(PI * (static_cast<float>(Index) + 0.5f) / static_cast<float>(Count));
		const float LocalAlpha = Alpha * FMath::Clamp(Edge, 0.15f, 1.0f);
		const FLinearColor Color = FLinearColor(
			HitMarkColor.R * LocalAlpha,
			HitMarkColor.G * LocalAlpha,
			HitMarkColor.B * LocalAlpha,
			LocalAlpha * HitMarkColor.A);
		Colors[Index * 2] = Color;
		Colors[Index * 2 + 1] = Color;
	}

	UpdateMeshSection_LinearColor(0, MarkVertices, TArray<FVector>(), TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>());
}

void USaoHitMarkComponent::RebuildFromPath()
{
	const int32 Count = LocalPath.Num();
	if (Count < 2)
	{
		return;
	}

	// Камера игрока: лента должна быть видна, поэтому ширину откладываем
	// перпендикулярно и пути, и направлению на игрока.
	FVector CameraLocation = FVector::ZeroVector;
	if (const APlayerController* PC = SaoNet::GetOwningPlayerController(GetOwner()))
	{
		if (PC->PlayerCameraManager)
		{
			CameraLocation = PC->PlayerCameraManager->GetCameraLocation();
		}
	}

	const FTransform OwnerTransform = GetOwner() ? GetOwner()->GetActorTransform() : FTransform::Identity;
	const FVector LocalCamera = OwnerTransform.InverseTransformPosition(CameraLocation);

	MarkVertices.Reset(Count * 2);
	MarkTriangles.Reset((Count - 1) * 6);

	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector& Current = LocalPath[Index];
		const FVector Prev = LocalPath[FMath::Max(Index - 1, 0)];
		const FVector Next = LocalPath[FMath::Min(Index + 1, Count - 1)];
		FVector Direction = (Next - Prev).GetSafeNormal();
		if (Direction.IsNearlyZero())
		{
			Direction = FVector::ForwardVector;
		}

		FVector ToCamera = (LocalCamera - Current).GetSafeNormal();
		if (ToCamera.IsNearlyZero())
		{
			ToCamera = FVector::UpVector;
		}

		FVector Side = FVector::CrossProduct(Direction, ToCamera).GetSafeNormal() * HitMarkHalfWidthCm;
		if (Side.IsNearlyZero())
		{
			Side = FVector::CrossProduct(Direction, FVector::UpVector).GetSafeNormal() * HitMarkHalfWidthCm;
		}

		MarkVertices.Add(Current - Side);
		MarkVertices.Add(Current + Side);

		if (Index > 0)
		{
			const int32 A = (Index - 1) * 2;
			const int32 B = A + 1;
			const int32 C = Index * 2;
			const int32 D = C + 1;
			MarkTriangles.Add(A);
			MarkTriangles.Add(C);
			MarkTriangles.Add(B);
			MarkTriangles.Add(B);
			MarkTriangles.Add(C);
			MarkTriangles.Add(D);
		}
	}

	TArray<FLinearColor> Colors;
	Colors.Init(FLinearColor(HitMarkColor.R, HitMarkColor.G, HitMarkColor.B, HitMarkColor.A), MarkVertices.Num());

	// ClearAllMeshSections + Create: длина пути меняется от удара к удару,
	// а UpdateMeshSection требует прежнего числа вершин.
	ClearAllMeshSections();
	CreateMeshSection_LinearColor(0, MarkVertices, MarkTriangles, TArray<FVector>(), TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), false);
	if (MarkMaterial)
	{
		SetMaterial(0, MarkMaterial);
	}
}