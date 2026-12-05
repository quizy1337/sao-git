// Copyright Epic Games, Inc. All Rights Reserved.

#include "Menu/SaoItemPreviewActor.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

ASaoItemPreviewActor::ASaoItemPreviewActor()
{
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	Capture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("Capture"));
	Capture->SetupAttachment(Root);
	Capture->SetRelativeLocation(FVector(-350.0f, 0.0f, 0.0f));
	Capture->SetRelativeRotation(FRotator::ZeroRotator);
	Capture->FOVAngle = 30.0f;
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->bCaptureEveryFrame = true;
	Capture->bCaptureOnMovement = false;
	Capture->bAlwaysPersistRenderingState = true;
	Capture->ShowFlags.SetAtmosphere(false);
	Capture->ShowFlags.SetFog(false);
	Capture->ShowFlags.SetSkyLighting(false);
	Capture->ShowFlags.SetBloom(false);

	// Мировое солнце освещает витрину так же, как остальной мир: своих источников нет,
	// иначе направленный свет засветил бы весь город.

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	MeshComponent->SetupAttachment(Root);
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MeshComponent->SetCastShadow(false);
	MeshComponent->SetGenerateOverlapEvents(false);
	// Разворот «как на референсе»: клинок идёт по диагонали, видно плашку.
	MeshComponent->SetRelativeRotation(FRotator(0.0f, -20.0f, 40.0f));

	Backdrop = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Backdrop"));
	Backdrop->SetupAttachment(Root);
	Backdrop->SetRelativeLocation(FVector(180.0f, 0.0f, 0.0f));
	Backdrop->SetRelativeRotation(FRotator::ZeroRotator);
	Backdrop->SetRelativeScale3D(FVector(1.0f, 30.0f, 30.0f));
	Backdrop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Backdrop->SetCastShadow(false);
}

void ASaoItemPreviewActor::BeginPlay()
{
	Super::BeginPlay();

	if (!RenderTarget)
	{
		RenderTarget = NewObject<UTextureRenderTarget2D>(this, TEXT("SaoItemPreviewRT"));
		RenderTarget->RenderTargetFormat = RTF_RGBA8;
		RenderTarget->InitAutoFormat(512, 512);
		// ClearColor задаём после InitAutoFormat: иначе поле сбрасывается на чёрный.
		RenderTarget->ClearColor = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);
		RenderTarget->bAutoGenerateMips = false;
		RenderTarget->UpdateResourceImmediate(true);
	}
	if (Capture)
	{
		Capture->TextureTarget = RenderTarget;
		Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_RenderScenePrimitives;
	}

	// Белая подложка: базовый шейп с белым Color-параметром.
	if (Backdrop)
	{
		if (UStaticMesh* PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			Backdrop->SetStaticMesh(PlaneMesh);
		}
		if (UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			UMaterialInstanceDynamic* BackdropMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, this);
			if (BackdropMaterial)
			{
				BackdropMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor::White);
				Backdrop->SetMaterial(0, BackdropMaterial);
			}
		}
	}
}

void ASaoItemPreviewActor::ShowMesh(UStaticMesh* InMesh)
{
	if (!MeshComponent)
	{
		return;
	}
	MeshComponent->SetStaticMesh(InMesh);
	if (!InMesh)
	{
		return;
	}

	const FBoxSphereBounds Bounds = InMesh->GetBounds();
	const float MaxSide = FMath::Max3(
		Bounds.BoxExtent.X * 2.0f,
		Bounds.BoxExtent.Y * 2.0f,
		Bounds.BoxExtent.Z * 2.0f);
	const float FitScale = (MaxSide > 1.0f) ? (170.0f / MaxSide) : 1.0f;
	MeshComponent->SetRelativeScale3D(FVector(FitScale));
	MeshComponent->SetRelativeLocation(-Bounds.Origin * FitScale);
}

UTexture* ASaoItemPreviewActor::GetRenderTexture() const
{
	return RenderTarget;
}