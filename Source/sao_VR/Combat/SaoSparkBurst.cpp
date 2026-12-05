// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/SaoSparkBurst.h"

#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoSpark, Log, All);

namespace
{
	const TCHAR* GSaoSparkNiagaraPath = TEXT("/Game/SaoAssets/Combat/VFX/NS_SaoSparks.NS_SaoSparks");
	const TCHAR* GSaoFallbackNiagaraPath = TEXT("/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst.DirectionalBurst");

	const FName GParamSpawnCount(TEXT("User.SpawnCount"));
	const FName GParamSparkSpeed(TEXT("User.SparkSpeed"));
	const FName GParamSparkLifetime(TEXT("User.SparkLifetime"));
}

ASaoSparkBurst::ASaoSparkBurst()
{
	// Симуляция и рендер целиком внутри UNiagaraComponent — акторный Tick не нужен.
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	NiagaraComponent = CreateDefaultSubobject<UNiagaraComponent>(TEXT("NiagaraSparks"));
	NiagaraComponent->SetupAttachment(Root);
	NiagaraComponent->bAutoActivate = false;
	NiagaraComponent->SetAutoDestroy(false);
	NiagaraComponent->SetCastShadow(false);

	SparkSystemAsset = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(GSaoSparkNiagaraPath));

	SetLifeSpan(2.0f);
}

UNiagaraSystem* ASaoSparkBurst::PreloadSystem()
{
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, GSaoSparkNiagaraPath);
	if (!System)
	{
		System = LoadObject<UNiagaraSystem>(nullptr, GSaoFallbackNiagaraPath);
		UE_LOG(LogSaoSpark, Warning, TEXT("%s не найден — фолбэк на %s"), GSaoSparkNiagaraPath, GSaoFallbackNiagaraPath);
	}
#if WITH_EDITOR
	if (System && System->HasOutstandingCompilationRequests(true))
	{
		System->WaitForCompilationComplete(true, false);
	}
#endif
	return System;
}

void ASaoSparkBurst::BeginPlay()
{
	Super::BeginPlay();

	if (NiagaraComponent)
	{
		NiagaraComponent->OnSystemFinished.AddUniqueDynamic(this, &ASaoSparkBurst::HandleNiagaraFinished);
		if (NiagaraComponent->GetAsset() && !NiagaraComponent->IsActive())
		{
			NiagaraComponent->Activate(true);
		}
	}
}

ASaoSparkBurst* ASaoSparkBurst::SpawnBurst(UWorld* World, const FVector& Location, const FVector& Normal,
	int32 Count, float SpeedCmPerSec, float LifeSeconds)
{
	if (!World || Count <= 0)
	{
		return nullptr;
	}

	// Ориентируем локальную ось +X актёра вдоль нормали отскока — конус скорости Niagara направлен по +X.
	const FVector Dir = Normal.IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal();
	const FRotator Orient = FRotationMatrix::MakeFromX(Dir).Rotator();
	const FTransform SpawnTransform(Orient, Location);

	// SpawnActorDeferred задаёт Asset и User-параметры до OnRegister/BeginPlay.
	ASaoSparkBurst* Burst = World->SpawnActorDeferred<ASaoSparkBurst>(
		ASaoSparkBurst::StaticClass(), SpawnTransform, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Burst)
	{
		return nullptr;
	}

	Burst->ConfigureBurst(Count, SpeedCmPerSec, LifeSeconds);
	UGameplayStatics::FinishSpawningActor(Burst, SpawnTransform);
	return Burst;
}

void ASaoSparkBurst::ConfigureBurst(int32 Count, float SpeedCmPerSec, float LifeSeconds)
{
	RequestedCount = FMath::Max(1, Count);
	const float ClampedLife = FMath::Clamp(LifeSeconds, 0.12f, 2.0f);
	const float ClampedSpeed = FMath::Clamp(SpeedCmPerSec, 80.0f, 3000.0f);

	UNiagaraSystem* System = PreloadSystem();
	if (NiagaraComponent && System)
	{
#if WITH_EDITORONLY_DATA
		NiagaraComponent->bWaitForCompilationOnActivate = true;
#endif
		NiagaraComponent->SetAsset(System);
		NiagaraComponent->SetVariableInt(GParamSpawnCount, RequestedCount);
		NiagaraComponent->SetVariableFloat(GParamSparkSpeed, ClampedSpeed);
		NiagaraComponent->SetVariableFloat(GParamSparkLifetime, ClampedLife);
		NiagaraComponent->bAutoActivate = true;
	}

	// Страховочный таймер на случай, если система не завершилась сама (удаление по OnSystemFinished сработает раньше).
	SetLifeSpan(ClampedLife + 0.8f);
}

bool ASaoSparkBurst::HasActiveNiagara() const
{
	return IsValid(NiagaraComponent)
		&& NiagaraComponent->GetAsset() != nullptr
		&& NiagaraComponent->IsActive();
}

void ASaoSparkBurst::HandleNiagaraFinished(UNiagaraComponent* FinishedComponent)
{
	Destroy();
}
