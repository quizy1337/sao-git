// Copyright Epic Games, Inc. All Rights Reserved.

#include "Effects/SaoSkyDomeComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "SaoVRLog.h"
#include "VRPlayerPawn.h"

USaoSkyDomeComponent::USaoSkyDomeComponent()
{
	// Купол статичен: создаётся один раз и дальше не пересчитывается.
	PrimaryComponentTick.bCanEverTick = false;
}

void USaoSkyDomeComponent::Init(AVRPlayerPawn* InPawn)
{
	if (!InPawn)
	{
		return;
	}

	Pawn = InPawn;

	// Идемпотентно: повторный Init (BeginPlay + отладочный вызов) ничего не плодит.
	EnsureSkyDome();
}

void USaoSkyDomeComponent::EnsureSkyDome()
{
	if (SkyDomeComponent || !Pawn || !GetWorld())
	{
		return;
	}

	UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UMaterialInterface* DomeMaterial = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/SaoAssets/Sky/M_SaoSkyDome.M_SaoSkyDome"));
	if (!SphereMesh || !DomeMaterial)
	{
		UE_LOG(LogSaoVR, Warning, TEXT("SkyDome: mesh=%s material=%s"),
			SphereMesh ? TEXT("ok") : TEXT("none"),
			DomeMaterial ? TEXT("ok") : TEXT("none"));
		return;
	}

	// Купол прикреплён к VROrigin: следует за игроком и не наклоняется от головы.
	// Коллизии нет — иначе игрок внутри сферы выталкивается физикой (падение/вылет).
	SkyDomeComponent = NewObject<UStaticMeshComponent>(Pawn, TEXT("SaoSkyDomeComponent"));
	SkyDomeComponent->SetupAttachment(Pawn->GetVROrigin());
	SkyDomeComponent->RegisterComponent();
	SkyDomeComponent->SetStaticMesh(SphereMesh);
	SkyDomeComponent->SetMaterial(0, DomeMaterial);
	SkyDomeComponent->SetRelativeScale3D(FVector(2400.0f));
	SkyDomeComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SkyDomeComponent->SetCastShadow(false);
	SkyDomeComponent->SetGenerateOverlapEvents(false);
	SkyDomeComponent->SetMobility(EComponentMobility::Movable);

	// Купол, сохранённый в карте раньше (до компонента), убираем: он был с коллизией.
	UWorld* World = GetWorld();
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		if (It->GetActorNameOrLabel().Contains(TEXT("SaoSkyDome")))
		{
			It->Destroy();
		}
	}

	UE_LOG(LogSaoVR, Log, TEXT("SkyDome: unlit-купол (radius 1200 m) на VROrigin, collision off"));
}