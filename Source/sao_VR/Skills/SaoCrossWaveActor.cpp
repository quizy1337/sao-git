// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoCrossWaveActor.h"

#include "CollisionQueryParams.h"
#include "Audio/SaoAudioSubsystem.h"
#include "Combat/SaoDamage.h"
#include "Combat/SaoDamageModel.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Health/HealthComponent.h"
#include "Hostility/SaoHostilityCharacter.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "ProceduralMeshComponent.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoWeaponActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoCrossWave, Log, All);

namespace
{
	const TCHAR* const GSlashNiagaraPath = TEXT("/Game/Skills/VFX/NS_SaoSlashWave.NS_SaoSlashWave");
	const TCHAR* const GSlashMaterialPath = TEXT("/Game/Skills/Materials/M_SaoSlashWave.M_SaoSlashWave");
	const TCHAR* const GFallbackMaterialPath = TEXT("/Game/Skills/Materials/M_SaoTrail.M_SaoTrail");

	const FName GParamWaveColor(TEXT("User.WaveColor"));
	const FName GParamWaveLifetime(TEXT("User.WaveLifetime"));
	const FName GParamWaveScale(TEXT("User.WaveScale"));
}

FTransform ASaoCrossWaveActor::ComputeWaveTransform(const FVector& StartLocation, const FVector& InForward, const FVector2D& SlashDirYZ)
{
	FVector Dir = InForward;
	Dir.Z = 0.0;
	if (!Dir.Normalize())
	{
		Dir = FVector::ForwardVector;
	}

	const FVector PlayerRight = (FVector::UpVector ^ Dir).GetSafeNormal();
	FVector SlashAxisWorld = PlayerRight * SlashDirYZ.X + FVector::UpVector * SlashDirYZ.Y;
	if (!SlashAxisWorld.Normalize())
	{
		SlashAxisWorld = PlayerRight;
	}
	if ((Dir ^ SlashAxisWorld).Z < 0.0)
	{
		SlashAxisWorld = -SlashAxisWorld;
	}

	const FRotator WaveRotation = FRotationMatrix::MakeFromXY(Dir, SlashAxisWorld).Rotator();
	return FTransform(WaveRotation, StartLocation);
}

ASaoCrossWaveActor::ASaoCrossWaveActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	WaveNiagara = CreateDefaultSubobject<UNiagaraComponent>(TEXT("WaveNiagara"));
	WaveNiagara->SetupAttachment(SceneRoot);
	WaveNiagara->bAutoActivate = false;
	WaveNiagara->SetAutoDestroy(false);
	WaveNiagara->SetCastShadow(false);

	FallbackCrescentMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("FallbackCrescentMesh"));
	FallbackCrescentMesh->SetupAttachment(SceneRoot);
	FallbackCrescentMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FallbackCrescentMesh->SetCastShadow(false);
	FallbackCrescentMesh->bUseAsyncCooking = false;
	FallbackCrescentMesh->SetVisibility(false);

	bReplicates = false;
	SetActorEnableCollision(false);
}

UNiagaraSystem* ASaoCrossWaveActor::PreloadNiagaraSystem()
{
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, GSlashNiagaraPath);
#if WITH_EDITOR
	if (System && System->HasOutstandingCompilationRequests(true))
	{
		System->WaitForCompilationComplete(true, false);
	}
#endif
	return System;
}

void ASaoCrossWaveActor::BeginPlay()
{
	Super::BeginPlay();

	if (WaveNiagara && WaveNiagara->GetAsset() && !WaveNiagara->IsActive())
	{
		WaveNiagara->Activate(true);
	}

	// Проверяем ближнюю стартовую зону сразу после финализации спавна и установки финального трансформа.
	if (!bFlightFinished && Params.DistanceCm > 0.0f)
	{
		SweepAndApplyWaveDamage(Params.StartLocation, Params.StartLocation + Direction * FMath::Min(80.0f, Params.DistanceCm));
	}
}

void ASaoCrossWaveActor::InitWave(const FSaoCrossWaveParams& InParams, ASaoWeaponActor* InWeaponCauser, USaoSkillComponent* InSkillComponent)
{
	Params = InParams;
	WeaponCauser = InWeaponCauser;
	SkillComponent = InSkillComponent;

	Direction = InParams.Forward;
	Direction.Z = 0.0;
	if (!Direction.Normalize())
	{
		Direction = FVector::ForwardVector;
	}

	Params.DistanceCm = FMath::Max(InParams.DistanceCm, 1.0f);
	Params.DurationSeconds = FMath::Max(InParams.DurationSeconds, 0.05f);
	TravelSpeedCmPerSec = Params.DistanceCm / Params.DurationSeconds;
	TravelledCm = 0.0f;
	bFlightFinished = false;
	PostFlightWaitSec = 0.0f;
	HitActorsThisWave.Reset();

	const FTransform WaveXform = ComputeWaveTransform(InParams.StartLocation, Direction, InParams.SlashDirectionYZ);
	PrevWorldLocation = InParams.StartLocation;
	SetActorTransform(WaveXform);

	ConfigureVisuals();
	SetActorTickEnabled(true);

	UE_LOG(LogSaoCrossWave, Log,
		TEXT("Волна %d/2 (%s): старт %s, вперёд %s, хорда %s, %.0f см за %.2f с (урон %.1f x%.2f = %.1f)"),
		Params.WaveIndex,
		(WaveNiagara && WaveNiagara->GetAsset()) ? TEXT("Niagara") : TEXT("ProceduralArcFallback"),
		*Params.StartLocation.ToCompactString(), *Direction.ToCompactString(),
		*WaveXform.GetUnitAxis(EAxis::Y).ToCompactString(),
		Params.DistanceCm, Params.DurationSeconds,
		Params.BaseWeaponDamage, Params.DamageMultiplier,
		Params.BaseWeaponDamage * Params.DamageMultiplier);
}

void ASaoCrossWaveActor::ConfigureVisuals()
{
	UNiagaraSystem* System = PreloadNiagaraSystem();
	if (WaveNiagara && System)
	{
#if WITH_EDITORONLY_DATA
		WaveNiagara->bWaitForCompilationOnActivate = true;
#endif
		WaveNiagara->SetAsset(System);
		const FLinearColor HdrColor(
			Params.Color.R * 2.8f,
			Params.Color.G * 2.8f,
			Params.Color.B * 2.8f,
			1.0f);
		WaveNiagara->SetVariableLinearColor(GParamWaveColor, HdrColor);
		WaveNiagara->SetVariableFloat(GParamWaveLifetime, Params.DurationSeconds);
		WaveNiagara->SetVariableVec3(GParamWaveScale, FVector::OneVector);
		WaveNiagara->bAutoActivate = true;

		if (FallbackCrescentMesh)
		{
			FallbackCrescentMesh->SetVisibility(false);
		}
		return;
	}

	UE_LOG(LogSaoCrossWave, Warning, TEXT("Niagara %s не найден — включаем процедурную серповидную дугу"), GSlashNiagaraPath);
	BuildFallbackCrescentMesh();
	if (FallbackCrescentMesh)
	{
		FallbackCrescentMesh->SetVisibility(true);
		UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, GSlashMaterialPath);
		if (!Mat)
		{
			Mat = LoadObject<UMaterialInterface>(nullptr, GFallbackMaterialPath);
		}
		if (Mat)
		{
			FallbackMaterial = UMaterialInstanceDynamic::Create(Mat, this);
			FallbackCrescentMesh->SetMaterial(0, FallbackMaterial);
			FallbackMaterial->SetVectorParameterValue(TEXT("TrailColor"), Params.Color);
			FallbackMaterial->SetScalarParameterValue(TEXT("TrailIntensity"), 2.4f);
			FallbackMaterial->SetScalarParameterValue(TEXT("WaveIntensity"), 2.4f);
		}
	}
}

void ASaoCrossWaveActor::BuildFallbackCrescentMesh()
{
	if (!FallbackCrescentMesh)
	{
		return;
	}

	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	constexpr int32 ArcSegments = 24;
	constexpr float HalfArcRad = FMath::DegreesToRadians(60.0f);
	constexpr float ChordRadiusCm = 68.0f;
	constexpr float ForwardCurveCm = 36.0f;
	constexpr float MaxDepthCm = 24.0f;
	constexpr float BowZCm = 14.0f;

	const float CosEdge = FMath::Cos(HalfArcRad);
	for (int32 Seg = 0; Seg <= ArcSegments; ++Seg)
	{
		const float U = static_cast<float>(Seg) / static_cast<float>(ArcSegments);
		const float T = U * 2.0f - 1.0f;
		const float Angle = T * HalfArcRad;
		const float PosY = ChordRadiusCm * FMath::Sin(Angle);
		const float LeadX = ForwardCurveCm * (FMath::Cos(Angle) - CosEdge);
		const float CenterBell = FMath::Pow(FMath::Max(0.0f, FMath::Cos(T * HALF_PI)), 0.75f);
		const float DepthX = FMath::Lerp(1.2f, MaxDepthCm, CenterBell);
		const float Z = BowZCm * CenterBell;
		const float AlphaTip = FMath::Sin(U * PI);

		const FLinearColor TailColor(Params.Color.R, Params.Color.G, Params.Color.B, AlphaTip * 0.20f);
		const FLinearColor EdgeColor(Params.Color.R, Params.Color.G, Params.Color.B, AlphaTip);

		Vertices.Add(FVector(LeadX - DepthX, PosY, Z * 0.85f));
		Vertices.Add(FVector(LeadX, PosY, Z));
		Normals.Add(FVector::UpVector);
		Normals.Add(FVector::UpVector);
		UVs.Add(FVector2D(U, 0.0f));
		UVs.Add(FVector2D(U, 1.0f));
		Colors.Add(TailColor);
		Colors.Add(EdgeColor);
		Tangents.Add(FProcMeshTangent(1.0f, 0.0f, 0.0f));
		Tangents.Add(FProcMeshTangent(1.0f, 0.0f, 0.0f));
	}

	for (int32 Seg = 0; Seg < ArcSegments; ++Seg)
	{
		const int32 Base = Seg * 2;
		Triangles.Add(Base + 0);
		Triangles.Add(Base + 2);
		Triangles.Add(Base + 3);
		Triangles.Add(Base + 0);
		Triangles.Add(Base + 3);
		Triangles.Add(Base + 1);
	}

	FallbackCrescentMesh->ClearAllMeshSections();
	FallbackCrescentMesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UVs, Colors, Tangents, /*bCreateCollision=*/false);
}

bool ASaoCrossWaveActor::HasActiveNiagara() const
{
	return IsValid(WaveNiagara) && WaveNiagara->GetAsset() != nullptr && WaveNiagara->IsActive();
}

void ASaoCrossWaveActor::SweepAndApplyWaveDamage(const FVector& SegmentStart, const FVector& SegmentEnd)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector StepVec = SegmentEnd - SegmentStart;
	const float StepLen = static_cast<float>(StepVec.Size());
	const FVector BoxCenter = (SegmentStart + SegmentEnd) * 0.5f;
	const FVector BoxExtent(FMath::Max(StepLen * 0.5f, 15.0f), Params.RadiusCm, Params.HalfHeightCm);

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);

	const AActor* OwnerActor = GetOwner();
	FCollisionQueryParams QueryParams(FName(TEXT("SaoCrossWaveHit")), /*bTraceComplex=*/false, OwnerActor);
	QueryParams.AddIgnoredActor(this);
	if (ASaoWeaponActor* Causer = WeaponCauser.Get())
	{
		QueryParams.AddIgnoredActor(Causer);
	}

	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, BoxCenter, GetActorQuat(), ObjectParams,
		FCollisionShape::MakeBox(BoxExtent), QueryParams);

	const float BoostedBaseDamage = Params.BaseWeaponDamage * Params.DamageMultiplier;
	AActor* DamageCauserActor = WeaponCauser.IsValid() ? static_cast<AActor*>(WeaponCauser.Get()) : static_cast<AActor*>(this);
	AController* InstigatorCtrl = GetInstigatorController();
	if (!InstigatorCtrl && WeaponCauser.IsValid())
	{
		InstigatorCtrl = WeaponCauser->GetInstigatorController();
	}

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Target = Overlap.GetActor();
		if (!Target || Target == OwnerActor || HitActorsThisWave.Contains(Target))
		{
			continue;
		}

		const UHealthComponent* Health = Target->FindComponentByClass<UHealthComponent>();
		if (!Health || Health->IsDead())
		{
			continue;
		}

		HitActorsThisWave.Add(Target);

		float LegsMaxFraction = 0.40f;
		float HeadMinFraction = 0.85f;
		if (const ASaoHostilityCharacter* HostilityTarget = Cast<ASaoHostilityCharacter>(Target))
		{
			LegsMaxFraction = HostilityTarget->ZoneLegsMaxFraction;
			HeadMinFraction = HostilityTarget->ZoneHeadMinFraction;
		}

		const float HalfHeight = FMath::Max(Target->GetSimpleCollisionHalfHeight(), 1.0f);
		const float Radius = FMath::Max(Target->GetSimpleCollisionRadius(), 1.0f);
		const float FeetZ = static_cast<float>(Target->GetActorLocation().Z) - HalfHeight;
		const float HitZ = FMath::Clamp(static_cast<float>(BoxCenter.Z), FeetZ, FeetZ + HalfHeight * 2.0f);
		const float HeightFraction = FMath::Clamp((HitZ - FeetZ) / FMath::Max(HalfHeight * 2.0f, 1.0f), 0.0f, 1.0f);
		const float Diameter = Radius * 2.0f;

		const FSaoDamageBreakdown Breakdown = USaoDamageModel::EvaluateWithProfile(
			BoostedBaseDamage,
			Params.DamageSpeedMps,
			Diameter,
			Diameter,
			HeightFraction,
			LegsMaxFraction,
			HeadMinFraction);

		if (!Breakdown.bValid)
		{
			continue;
		}

		const float Applied = SaoDamage::Apply(
			Target,
			Breakdown.FinalDamage,
			InstigatorCtrl,
			DamageCauserActor);

		if (USaoSkillComponent* Skills = SkillComponent.Get())
		{
			Skills->RecordCrossStrikeHit(Params.WaveIndex, Target, Applied);
		}
		if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
		{
			Audio->PlaySfxAt(ESaoSound::CrossWaveHit, Target->GetActorLocation(), 1.0f, 0.08f);
		}

		UE_LOG(LogSaoCrossWave, Log,
			TEXT("Крест (волна %d/2): '%s' %s, база %.1f x%.2f=%.1f -> урон %.1f (150%%), снято %.1f"),
			Params.WaveIndex, *GetNameSafe(Target), *Breakdown.ToString(),
			Params.BaseWeaponDamage, Params.DamageMultiplier, BoostedBaseDamage,
			Breakdown.FinalDamage, Applied);
	}
}

void ASaoCrossWaveActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bFlightFinished)
	{
		PostFlightWaitSec += DeltaSeconds;
		if (PostFlightWaitSec >= 0.15f)
		{
			Destroy();
		}
		return;
	}

	// Ограничиваем шаг одного тика, чтобы при одиночном лаге или захвате кадра 450-мс волна
	// не пролетала всю дистанцию за 1 кадр и оставалась видимой в полёте.
	const float SafeDelta = FMath::Min(DeltaSeconds, 0.05f);
	TravelledCm += TravelSpeedCmPerSec * SafeDelta;
	const float Progress = FMath::Clamp(TravelledCm / Params.DistanceCm, 0.0f, 1.0f);
	const FVector NewLocation = Params.StartLocation + Direction * FMath::Min(TravelledCm, Params.DistanceCm);

	SweepAndApplyWaveDamage(PrevWorldLocation, NewLocation);
	PrevWorldLocation = NewLocation;
	SetActorLocation(NewLocation);

	if (FallbackMaterial && FallbackCrescentMesh && FallbackCrescentMesh->IsVisible())
	{
		FallbackMaterial->SetScalarParameterValue(TEXT("TrailIntensity"), 2.4f * (1.0f - Progress));
		FallbackMaterial->SetScalarParameterValue(TEXT("WaveIntensity"), 2.4f * (1.0f - Progress));
	}

	if (Progress >= 1.0f)
	{
		bFlightFinished = true;
		if (WaveNiagara)
		{
			WaveNiagara->Deactivate();
		}
		if (!HasActiveNiagara())
		{
			Destroy();
		}
	}
}
