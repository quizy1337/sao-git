// Copyright Epic Games, Inc. All Rights Reserved.

#include "Boar/SaoDeathShards.h"

#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoDeathShards, Log, All);

namespace
{
	const TCHAR* const GDeathShardsNiagaraPath = TEXT("/Game/SaoAssets/Effects/VFX/NS_SaoDeathShards.NS_SaoDeathShards");

	const FName GShardsParamBoundsSize(TEXT("User.BoundsSize"));
	const FName GShardsParamShardCount(TEXT("User.ShardCount"));
	const FName GShardsParamSparkCount(TEXT("User.SparkCount"));
	const FName GShardsParamLifeSeconds(TEXT("User.LifeSeconds"));
	const FName GShardsParamBurstSpeed(TEXT("User.BurstSpeed"));
	const FName GShardsParamShardScale(TEXT("User.ShardScale"));
	const FName GShardsParamShardColor(TEXT("User.ShardColor"));
	const FName GShardsParamEdgeColor(TEXT("User.ShardEdgeColor"));
}

ASaoDeathShards::ASaoDeathShards()
{
	// Симуляция целиком внутри UNiagaraComponent — акторный Tick не нужен.
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	ShardsNiagara = CreateDefaultSubobject<UNiagaraComponent>(TEXT("ShardsNiagara"));
	ShardsNiagara->SetupAttachment(Root);
	ShardsNiagara->bAutoActivate = false;
	ShardsNiagara->SetAutoDestroy(false);
	ShardsNiagara->SetCastShadow(false);

	ShardsSystemAsset = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(GDeathShardsNiagaraPath));
}

UNiagaraSystem* ASaoDeathShards::PreloadSystem()
{
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, GDeathShardsNiagaraPath);
	if (!System)
	{
		UE_LOG(LogSaoDeathShards, Warning, TEXT("ASaoDeathShards: ассет %s не найден"), GDeathShardsNiagaraPath);
		return nullptr;
	}
#if WITH_EDITOR
	if (System->HasOutstandingCompilationRequests(true))
	{
		System->WaitForCompilationComplete(true, false);
	}
#endif
	return System;
}

void ASaoDeathShards::InitShards(const FBox& WorldBounds, int32 ShardCount, float InLifeSeconds)
{
	const float LifeSeconds = FMath::Max(0.1f, InLifeSeconds > 0.0f ? InLifeSeconds : DefaultLifeSeconds);
	const int32 Count = FMath::Clamp(ShardCount > 0 ? ShardCount : DefaultShardCount, 1, 128);
	const int32 SparkCount = FMath::Clamp(Count * 2 + 24, 24, 160);

	SetActorLocation(WorldBounds.GetCenter());
	const FVector Extent = WorldBounds.GetExtent().GetAbs().ComponentMax(FVector(20.0f, 20.0f, 20.0f));
	const FVector BoundsSize = Extent * 2.0;

	// SM_SaoDeathShard имеет базовую высоту 10 см; масштабируем пропорционально ShardSizeCm.
	const float UnitScale = FMath::Max(0.15f, ShardSizeCm / 10.0f);

	const float Mult = FMath::Max(0.1f, ShardIntensity);
	const FLinearColor HdrShardColor(
		ShardColor.R * Mult, ShardColor.G * Mult, ShardColor.B * Mult, ShardColor.A);
	const FLinearColor HdrEdgeColor(
		ShardEdgeColor.R * Mult, ShardEdgeColor.G * Mult, ShardEdgeColor.B * Mult, ShardEdgeColor.A);

	UNiagaraSystem* System = ShardsSystemAsset.Get();
	if (!System)
	{
		System = PreloadSystem();
	}

	if (ShardsNiagara && System)
	{
#if WITH_EDITORONLY_DATA
		ShardsNiagara->bWaitForCompilationOnActivate = true;
#endif
		ShardsNiagara->OnSystemFinished.AddUniqueDynamic(this, &ASaoDeathShards::HandleNiagaraFinished);
		ShardsNiagara->SetAsset(System);
		ShardsNiagara->SetVariableVec3(GShardsParamBoundsSize, BoundsSize);
		ShardsNiagara->SetVariableInt(GShardsParamShardCount, Count);
		ShardsNiagara->SetVariableInt(GShardsParamSparkCount, SparkCount);
		ShardsNiagara->SetVariableFloat(GShardsParamLifeSeconds, LifeSeconds);
		ShardsNiagara->SetVariableFloat(GShardsParamBurstSpeed, BurstSpeedCmPerSecond);
		ShardsNiagara->SetVariableVec3(GShardsParamShardScale, FVector(UnitScale, UnitScale, UnitScale));
		ShardsNiagara->SetVariableLinearColor(GShardsParamShardColor, HdrShardColor);
		ShardsNiagara->SetVariableLinearColor(GShardsParamEdgeColor, HdrEdgeColor);
		ShardsNiagara->Activate(true);
	}

	// Страховочный таймер на случай, если система не завершилась по OnSystemFinished.
	SetLifeSpan(LifeSeconds + 0.5f);

	UE_LOG(LogSaoDeathShards, Log, TEXT("ASaoDeathShards (Niagara): %d кристаллов + %d искр в %s, жизнь %.2f с"),
		Count, SparkCount, *WorldBounds.GetCenter().ToCompactString(), LifeSeconds);
}

bool ASaoDeathShards::HasActiveNiagara() const
{
	return IsValid(ShardsNiagara)
		&& ShardsNiagara->GetAsset() != nullptr
		&& ShardsNiagara->IsActive();
}

void ASaoDeathShards::HandleNiagaraFinished(UNiagaraComponent* /*FinishedComponent*/)
{
	Destroy();
}
