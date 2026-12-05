// Copyright Epic Games, Inc. All Rights Reserved.

#include "Boar/SaoDeathGlitch.h"

#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoDeathGlitch, Log, All);

namespace
{
	const TCHAR* const GDeathGlitchNiagaraPath = TEXT("/Game/SaoAssets/Effects/VFX/NS_SaoDeathGlitch.NS_SaoDeathGlitch");

	const FName GGlitchParamBoundsSize(TEXT("User.BoundsSize"));
	const FName GGlitchParamScaleMin(TEXT("User.SliceScaleMin"));
	const FName GGlitchParamScaleMax(TEXT("User.SliceScaleMax"));
	const FName GGlitchParamDuration(TEXT("User.Duration"));
	const FName GGlitchParamBlueColor(TEXT("User.BlueColor"));
	const FName GGlitchParamTealColor(TEXT("User.TealColor"));
}

ASaoDeathGlitch::ASaoDeathGlitch()
{
	// Симуляция и рендер целиком внутри UNiagaraComponent — акторный Tick не нужен.
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	GlitchNiagara = CreateDefaultSubobject<UNiagaraComponent>(TEXT("GlitchNiagara"));
	GlitchNiagara->SetupAttachment(Root);
	GlitchNiagara->bAutoActivate = false;
	GlitchNiagara->SetAutoDestroy(false);
	GlitchNiagara->SetCastShadow(false);

	GlitchSystemAsset = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(GDeathGlitchNiagaraPath));
}

UNiagaraSystem* ASaoDeathGlitch::PreloadSystem()
{
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, GDeathGlitchNiagaraPath);
	if (!System)
	{
		UE_LOG(LogSaoDeathGlitch, Warning, TEXT("ASaoDeathGlitch: ассет %s не найден"), GDeathGlitchNiagaraPath);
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

void ASaoDeathGlitch::InitGlitch(const FBox& WorldBounds, float InDurationSeconds,
	const FLinearColor& InBlueColor, const FLinearColor& InTealColor)
{
	const float Duration = FMath::Max(0.05f, InDurationSeconds);
	SetActorLocation(WorldBounds.GetCenter());

	const FVector BoundsExtent = WorldBounds.GetExtent().GetAbs().ComponentMax(FVector(25.0f, 25.0f, 25.0f));
	const float MaxSpan = static_cast<float>(FMath::Max(BoundsExtent.X, BoundsExtent.Y));

	// Меш SM_SaoGlitchSlice имеет размер 100x100 см; масштабом переводим сантиметры в доли от 100.
	// Сжимаем box по вертикали и немного расширяем срезы, чтобы полосы читались по силуэту и чуть выступали за края.
	const FVector3f BoundsSize(
		static_cast<float>(BoundsExtent.X * 2.0) * 0.90f,
		static_cast<float>(BoundsExtent.Y * 2.0) * 0.90f,
		static_cast<float>(BoundsExtent.Z * 2.0) * 0.84f);
	const FVector3f SliceScaleMin(0.34f * MaxSpan / 100.0f, 1.0f, 2.0f / 100.0f);
	const FVector3f SliceScaleMax(1.05f * MaxSpan / 100.0f, 1.0f, 5.8f / 100.0f);

	UNiagaraSystem* System = GlitchSystemAsset.Get();
	if (!System)
	{
		System = PreloadSystem();
	}

	if (GlitchNiagara && System)
	{
#if WITH_EDITORONLY_DATA
		GlitchNiagara->bWaitForCompilationOnActivate = true;
#endif
		GlitchNiagara->OnSystemFinished.AddUniqueDynamic(this, &ASaoDeathGlitch::HandleNiagaraFinished);
		GlitchNiagara->SetAsset(System);
		GlitchNiagara->SetVariableVec3(GGlitchParamBoundsSize, FVector(BoundsSize));
		GlitchNiagara->SetVariableVec3(GGlitchParamScaleMin, FVector(SliceScaleMin));
		GlitchNiagara->SetVariableVec3(GGlitchParamScaleMax, FVector(SliceScaleMax));
		GlitchNiagara->SetVariableFloat(GGlitchParamDuration, Duration);
		GlitchNiagara->SetVariableLinearColor(GGlitchParamBlueColor, InBlueColor);
		GlitchNiagara->SetVariableLinearColor(GGlitchParamTealColor, InTealColor);
		GlitchNiagara->Activate(true);
	}

	SetLifeSpan(Duration + 0.25f);
}

bool ASaoDeathGlitch::HasActiveNiagara() const
{
	return IsValid(GlitchNiagara)
		&& GlitchNiagara->GetAsset() != nullptr
		&& GlitchNiagara->IsActive();
}

void ASaoDeathGlitch::HandleNiagaraFinished(UNiagaraComponent* /*FinishedComponent*/)
{
	Destroy();
}
