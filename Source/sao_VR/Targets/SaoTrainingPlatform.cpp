// Copyright Epic Games, Inc. All Rights Reserved.

#include "Targets/SaoTrainingPlatform.h"

#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Targets/SaoTargetDummy.h"
#include "UObject/ConstructorHelpers.h"

ASaoTrainingPlatform::ASaoTrainingPlatform()
{
	PrimaryActorTick.bCanEverTick = false;

	// Корень — пустая сцена, а меш площадки висит на ней. Так смещение меша
	// («низ площадки — в точке актора») остаётся ОТНОСИТЕЛЬНЫМ и идемпотентным.
	// Пока корнем был сам меш, SetRelativeLocation корня утаскивал весь актор:
	// полигон, поставленный в городе в (7500, 7500, 5), уезжал в (0, 0, 10) — в центр карты.
	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SceneRoot->SetMobility(EComponentMobility::Static);
	SetRootComponent(SceneRoot);

	PlatformMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlatformMesh"));
	PlatformMesh->SetupAttachment(SceneRoot);

	PlatformMesh->SetMobility(EComponentMobility::Static);
	PlatformMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	PlatformMesh->SetCollisionObjectType(ECC_WorldStatic);
	PlatformMesh->SetCollisionResponseToAllChannels(ECR_Block);
	PlatformMesh->SetGenerateOverlapEvents(false);
	PlatformMesh->SetCastShadow(true);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		PlatformMesh->SetStaticMesh(CubeMesh.Object);
	}

	// Без материала куб рисовался белой плитой и занимал полкадра на старте
	// (визуальный критик). MI_City_PlatformSand — песчаная плита города.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PlatformMaterial(
		TEXT("/Game/SaoAssets/City/Town1km/MI_City_PlatformSand.MI_City_PlatformSand"));
	if (PlatformMaterial.Succeeded())
	{
		PlatformMesh->SetMaterial(0, PlatformMaterial.Object);
	}

	TargetClass = ASaoTargetDummy::StaticClass();

	ApplyPlatformDimensions();
}

void ASaoTrainingPlatform::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	ApplyPlatformDimensions();
}

void ASaoTrainingPlatform::BeginPlay()
{
	Super::BeginPlay();

	if (bSpawnTargetOnBeginPlay)
	{
		SpawnTargetNow();
	}
}

void ASaoTrainingPlatform::ApplyPlatformDimensions()
{
	if (!PlatformMesh)
	{
		return;
	}

	const float SizeCm = FMath::Max(50.0f, PlatformSizeCm);
	const float HeightCm = FMath::Max(2.0f, PlatformHeightCm);

	// Cube из Engine/BasicShapes — куб 100x100x100 см с центром в начале координат.
	// Низ площадки — на начале актора, поэтому меш поднимается на половину высоты.
	PlatformMesh->SetRelativeLocation(FVector(0.0f, 0.0f, HeightCm * 0.5f));
	PlatformMesh->SetRelativeScale3D(FVector(SizeCm / 100.0f, SizeCm / 100.0f, HeightCm / 100.0f));
}

ASaoTargetDummy* ASaoTrainingPlatform::SpawnTargetNow()
{
	if (SpawnedTarget)
	{
		return SpawnedTarget;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	UClass* ClassToSpawn = TargetClass ? TargetClass.Get() : ASaoTargetDummy::StaticClass();
	if (!ClassToSpawn)
	{
		return nullptr;
	}

	// Точка на полу площадки, затем поднимаем капсулу на её полувысоту.
	const FVector BaseLocation = GetActorTransform().TransformPosition(TargetOffset);
	const FRotator SpawnRotation(0.0f, GetActorRotation().Yaw + TargetYawOffset, 0.0f);

	FTransform SpawnTransform(SpawnRotation,
		FVector(BaseLocation.X, BaseLocation.Y, GetActorLocation().Z + PlatformHeightCm + 100.0f));

	ASaoTargetDummy* Target = World->SpawnActorDeferred<ASaoTargetDummy>(
		ClassToSpawn,
		SpawnTransform,
		this,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

	if (!Target)
	{
		return nullptr;
	}

	// Полувысота капсулы известна только после конструктора — ставим точно на верх площадки.
	const float HalfHeight = Target->GetCapsuleComponent()
		? Target->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()
		: 100.0f;

	FVector FinalLocation = SpawnTransform.GetLocation();
	FinalLocation.Z = GetActorLocation().Z + PlatformHeightCm + HalfHeight;
	SpawnTransform.SetLocation(FinalLocation);

	Target->FinishSpawning(SpawnTransform);
	SpawnedTarget = Target;

	return Target;
}