// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/SaoMobDeathComponent.h"

#include "Audio/SaoAudioSubsystem.h"
#include "Boar/SaoDeathGlitch.h"
#include "Boar/SaoDeathShards.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoMobDeath, Log, All);

namespace
{
	const TCHAR* const MobGlitchMaterialPath = TEXT("/Game/SaoAssets/Effects/M_SaoMobGlitch.M_SaoMobGlitch");
}

USaoMobDeathComponent::USaoMobDeathComponent()
{
	// Тик нужен только на короткую глитч-фазу (0.6 с); всё остальное время спим.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> GlitchMatFinder(MobGlitchMaterialPath);
	if (GlitchMatFinder.Succeeded())
	{
		GlitchOverlayMaterial = GlitchMatFinder.Object;
	}
	else
	{
		UE_LOG(LogSaoMobDeath, Warning,
			TEXT("USaoMobDeathComponent: материал %s не найден — останется процедурный глитч ASaoDeathGlitch"),
			MobGlitchMaterialPath);
	}
}

void USaoMobDeathComponent::BeginPlay()
{
	Super::BeginPlay();

	// Прогреваем Niagara-системы при старте карты, чтобы первая смерть моба не дала фриз на компиляцию.
	ASaoDeathGlitch::PreloadSystem();
	ASaoDeathShards::PreloadSystem();
}

void USaoMobDeathComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ResetDeath();
	Super::EndPlay(EndPlayReason);
}

const TCHAR* USaoMobDeathComponent::PhaseToString(ESaoMobDeathPhase InPhase)
{
	switch (InPhase)
	{
	case ESaoMobDeathPhase::Lag:		return TEXT("lag");
	case ESaoMobDeathPhase::Glitch:		return TEXT("glitch");
	case ESaoMobDeathPhase::Shattered:	return TEXT("shattered");
	case ESaoMobDeathPhase::None:
	default:							return TEXT("none");
	}
}

void USaoMobDeathComponent::BeginDeath(UMeshComponent* InTargetMesh, FSimpleDelegate InOnShatter)
{
	if (Phase != ESaoMobDeathPhase::None)
	{
		return;
	}

	TargetMesh = InTargetMesh;
	OnShatterCallback = InOnShatter;

	if (TargetMesh)
	{
		BaseRelativeLocation = TargetMesh->GetRelativeLocation();
		BaseRelativeScale = TargetMesh->GetRelativeScale3D();
		bHasSavedTransform = true;

		// Замораживаем скелетную позу ровно на текущем кадре: моб не роняется на землю,
		// а «залагивает» в той позе, в которой его застала смерть.
		if (USkeletalMeshComponent* Skel = Cast<USkeletalMeshComponent>(TargetMesh))
		{
			Skel->bPauseAnims = true;
			Skel->SetPlayRate(0.0f);
		}
	}

	Phase = ESaoMobDeathPhase::Lag;
	// Прогреваем Niagara-системы за 1 с до глитча/распада, чтобы в момент перехода не было микрофриза.
	ASaoDeathGlitch::PreloadSystem();
	ASaoDeathShards::PreloadSystem();

	UE_LOG(LogSaoMobDeath, Log, TEXT("%s: смерть моба -> фаза Lag (%.2f с)"),
		*GetNameSafe(GetOwner()), LagSeconds);

	UWorld* World = GetWorld();
	if (World && LagSeconds > KINDA_SMALL_NUMBER)
	{
		World->GetTimerManager().SetTimer(LagTimer, this,
			&USaoMobDeathComponent::StartGlitchPhase, LagSeconds, false);
	}
	else
	{
		StartGlitchPhase();
	}
}

void USaoMobDeathComponent::StartGlitchPhase()
{
	if (Phase != ESaoMobDeathPhase::Lag)
	{
		return;
	}

	Phase = ESaoMobDeathPhase::Glitch;
	GlitchElapsed = 0.0f;
	JitterAccum = 0.0f;

	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		const FBox Bounds = ComputeBodyBounds();
		Audio->PlaySfxAt(ESaoSound::MobGlitch, Bounds.GetCenter(), 0.9f, 0.03f);
	}

	if (TargetMesh && GlitchOverlayMaterial)
	{
		if (!GlitchMID || GlitchMID->Parent != GlitchOverlayMaterial)
		{
			GlitchMID = UMaterialInstanceDynamic::Create(GlitchOverlayMaterial, this);
		}
		if (GlitchMID)
		{
			GlitchMID->SetVectorParameterValue(TEXT("BlueColor"), GlitchBlueColor);
			GlitchMID->SetVectorParameterValue(TEXT("TealColor"), GlitchTealColor);
			GlitchMID->SetScalarParameterValue(TEXT("GlitchProgress"), 0.0f);
			GlitchMID->SetScalarParameterValue(TEXT("GlitchIntensity"), 1.0f);
			TargetMesh->SetOverlayMaterial(GlitchMID);
		}
	}

	if (UWorld* World = GetWorld())
	{
		const FBox Bounds = ComputeBodyBounds();
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SpawnParams.Owner = GetOwner();

		ASaoDeathGlitch* GlitchActor = World->SpawnActor<ASaoDeathGlitch>(
			ASaoDeathGlitch::StaticClass(), Bounds.GetCenter(), FRotator::ZeroRotator, SpawnParams);
		if (GlitchActor)
		{
			GlitchActor->InitGlitch(Bounds, GlitchSeconds, GlitchBlueColor, GlitchTealColor);
			ActiveGlitchActor = GlitchActor;
		}
	}

	SetComponentTickEnabled(true);
	UE_LOG(LogSaoMobDeath, Log, TEXT("%s: смерть моба -> фаза Glitch (%.2f с)"),
		*GetNameSafe(GetOwner()), GlitchSeconds);
}

void USaoMobDeathComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (Phase != ESaoMobDeathPhase::Glitch)
	{
		SetComponentTickEnabled(false);
		return;
	}

	GlitchElapsed += DeltaTime;
	if (GlitchElapsed >= GlitchSeconds)
	{
		FinishGlitchAndShatter();
		return;
	}

	const float Progress = FMath::Clamp(GlitchElapsed / FMath::Max(GlitchSeconds, KINDA_SMALL_NUMBER), 0.0f, 1.0f);
	if (GlitchMID)
	{
		GlitchMID->SetScalarParameterValue(TEXT("GlitchProgress"), Progress);
		GlitchMID->SetScalarParameterValue(TEXT("GlitchIntensity"), FMath::Lerp(1.0f, 1.8f, Progress));
	}

	// Дискретный цифровой джиттер меша (ступенчато, без плавной интерполяции).
	const float StepInterval = 1.0f / FMath::Max(4.0f, GlitchJitterHz);
	JitterAccum += DeltaTime;
	if (JitterAccum >= StepInterval && TargetMesh && bHasSavedTransform)
	{
		JitterAccum = FMath::Fmod(JitterAccum, StepInterval);
		const float Amp = GlitchJitterAmplitudeCm * FMath::Lerp(0.45f, 1.25f, Progress);
		const FVector Offset(
			FMath::FRandRange(-Amp, Amp),
			FMath::FRandRange(-Amp, Amp),
			FMath::FRandRange(-Amp * 0.35f, Amp * 0.35f));
		const FVector ScaleJitter(
			1.0f + FMath::FRandRange(-0.05f, 0.05f),
			1.0f + FMath::FRandRange(-0.05f, 0.05f),
			1.0f + FMath::FRandRange(-0.04f, 0.04f));

		TargetMesh->SetRelativeLocation(BaseRelativeLocation + Offset);
		TargetMesh->SetRelativeScale3D(BaseRelativeScale * ScaleJitter);
	}
}

void USaoMobDeathComponent::FinishGlitchAndShatter()
{
	if (Phase != ESaoMobDeathPhase::Glitch)
	{
		return;
	}

	SetComponentTickEnabled(false);

	// Сначала возвращаем меш в базовый трансформ и снимаем глитч, пока тело ещё видимо,
	// чтобы Bounds для осколков считались точно по силуэту моба.
	RestoreMeshTransformAndOverlay();

	if (ASaoDeathGlitch* GlitchActor = ActiveGlitchActor.Get())
	{
		GlitchActor->Destroy();
	}
	ActiveGlitchActor.Reset();

	if (UWorld* World = GetWorld())
	{
		const FBox Bounds = ComputeBodyBounds();
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SpawnParams.Owner = GetOwner();

		ASaoDeathShards* Shards = World->SpawnActor<ASaoDeathShards>(
			ASaoDeathShards::StaticClass(), Bounds.GetCenter(), FRotator::ZeroRotator, SpawnParams);
		if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
		{
			Audio->PlaySfxAt(ESaoSound::MobShatter, Bounds.GetCenter(), 1.0f, 0.05f);
		}
		if (Shards)
		{
			Shards->ShardColor = ShardColor;
			Shards->ShardEdgeColor = ShardEdgeColor;
			Shards->ShardIntensity = ShardIntensity;
			Shards->InitShards(Bounds, ShardCount, ShardLifeSeconds);
		}
		else
		{
			UE_LOG(LogSaoMobDeath, Warning, TEXT("%s: не удалось заспавнить ASaoDeathShards"),
				*GetNameSafe(GetOwner()));
		}
	}

	Phase = ESaoMobDeathPhase::Shattered;

	// Тело исчезает ровно в момент появления бирюзовых осколков.
	if (OnShatterCallback.IsBound())
	{
		OnShatterCallback.Execute();
	}
	else
	{
		if (TargetMesh)
		{
			TargetMesh->SetVisibility(false, true);
		}
		if (AActor* Owner = GetOwner())
		{
			Owner->SetActorHiddenInGame(true);
		}
	}

	UE_LOG(LogSaoMobDeath, Log, TEXT("%s: смерть моба -> распад на %d бирюзовых осколков, тело скрыто"),
		*GetNameSafe(GetOwner()), ShardCount);
}

void USaoMobDeathComponent::ResetDeath()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LagTimer);
	}
	SetComponentTickEnabled(false);

	if (ASaoDeathGlitch* GlitchActor = ActiveGlitchActor.Get())
	{
		GlitchActor->Destroy();
	}
	ActiveGlitchActor.Reset();

	RestoreMeshTransformAndOverlay();

	if (USkeletalMeshComponent* Skel = Cast<USkeletalMeshComponent>(TargetMesh))
	{
		Skel->bPauseAnims = false;
		Skel->SetPlayRate(1.0f);
	}

	Phase = ESaoMobDeathPhase::None;
	bHasSavedTransform = false;
	TargetMesh = nullptr;
	OnShatterCallback.Unbind();
}

void USaoMobDeathComponent::RestoreMeshTransformAndOverlay()
{
	if (!TargetMesh)
	{
		return;
	}

	TargetMesh->SetOverlayMaterial(nullptr);
	if (bHasSavedTransform)
	{
		TargetMesh->SetRelativeLocation(BaseRelativeLocation);
		TargetMesh->SetRelativeScale3D(BaseRelativeScale);
	}
}

FBox USaoMobDeathComponent::ComputeBodyBounds() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return FBox::BuildAABB(FVector::ZeroVector, FVector(50.0f));
	}

	FBox Bounds = Owner->GetComponentsBoundingBox(true);
	if (Bounds.IsValid)
	{
		return Bounds;
	}

	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		if (const UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
		{
			return FBox::BuildAABB(Owner->GetActorLocation(),
				FVector(Capsule->GetScaledCapsuleRadius(),
					Capsule->GetScaledCapsuleRadius(),
					Capsule->GetScaledCapsuleHalfHeight()));
		}
	}

	return FBox::BuildAABB(Owner->GetActorLocation(), FVector(50.0f));
}
