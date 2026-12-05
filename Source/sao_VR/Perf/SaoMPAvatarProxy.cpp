// Copyright Epic Games, Inc. All Rights Reserved.

#include "Perf/SaoMPAvatarProxy.h"

#include "Animation/AnimationAsset.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Skills/SaoBladeTrailComponent.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	const TCHAR* const GBodyMeshPath = TEXT("/Game/LevelPrototyping/Meshes/SM_Cylinder.SM_Cylinder");
	const TCHAR* const GHeadMeshPath = TEXT("/Game/LevelPrototyping/Meshes/SM_ChamferCube.SM_ChamferCube");
	const TCHAR* const GSwordMeshPath = TEXT("/Game/SaoAssets/Weapons/SM_Sword_KiritoSword2.SM_Sword_KiritoSword2");
	const TCHAR* const GRightHandPath = TEXT("/Game/XRMannequins/Meshes/SKM_MannyXR_right.SKM_MannyXR_right");
	const TCHAR* const GLeftHandPath = TEXT("/Game/XRMannequins/Meshes/SKM_MannyXR_left.SKM_MannyXR_left");
	const TCHAR* const GIdleAnimPath = TEXT("/Game/XRMannequins/Animations/A_MannequinsXR_Idle_Right.A_MannequinsXR_Idle_Right");
	const TCHAR* const GMannyMat1Path = TEXT("/Game/XRMannequins/Materials/Instances/Manny/MI_Manny_01.MI_Manny_01");
	const TCHAR* const GMannyMat2Path = TEXT("/Game/XRMannequins/Materials/Instances/Manny/MI_Manny_02.MI_Manny_02");
	const TCHAR* const GTrailMatPath = TEXT("/Game/Skills/Materials/M_SaoTrail.M_SaoTrail");

	void MarkAvatarComponent(UPrimitiveComponent* Component, bool bCastShadow)
	{
		if (!Component)
		{
			return;
		}

		Component->SetMobility(EComponentMobility::Movable);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetCanEverAffectNavigation(false);
		Component->SetCastShadow(bCastShadow);
	}
}

ASaoMPAvatarProxy::ASaoMPAvatarProxy()
{
	PrimaryActorTick.bCanEverTick = true;
	// Меч и руки двигаются до того, как трейл снимет сэмплы (он тикает в PostPhysics).
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Root->SetMobility(EComponentMobility::Movable);

	BodyPivot = CreateDefaultSubobject<USceneComponent>(TEXT("BodyPivot"));
	BodyPivot->SetupAttachment(Root);
	BodyPivot->SetMobility(EComponentMobility::Movable);

	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(BodyPivot);
	MarkAvatarComponent(BodyMesh, true);

	HeadMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeadMesh"));
	HeadMesh->SetupAttachment(BodyPivot);
	MarkAvatarComponent(HeadMesh, true);

	// Правое плечо: качаем pitch, поэтому кончик меча реально проходит дугу,
	// а не просто вращается вокруг вертикальной оси (иначе трейл не пишется).
	SwordPivot = CreateDefaultSubobject<USceneComponent>(TEXT("SwordPivot"));
	SwordPivot->SetupAttachment(BodyPivot);
	SwordPivot->SetMobility(EComponentMobility::Movable);
	SwordPivot->SetRelativeLocation(FVector(0.0f, 28.0f, 130.0f));

	RightHand = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("RightHand"));
	RightHand->SetupAttachment(SwordPivot);
	RightHand->SetRelativeLocation(FVector(8.0f, 0.0f, -8.0f));
	// Кисти шаблона смотрят пальцами по локальной +Y; yaw -90 разворачивает их вперёд.
	RightHand->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	MarkAvatarComponent(RightHand, true);

	LeftHand = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("LeftHand"));
	LeftHand->SetupAttachment(BodyPivot);
	LeftHand->SetRelativeLocation(FVector(8.0f, -28.0f, 122.0f));
	LeftHand->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	MarkAvatarComponent(LeftHand, true);

	SwordMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SwordMesh"));
	SwordMesh->SetupAttachment(SwordPivot);
	MarkAvatarComponent(SwordMesh, true);

	Trail = CreateDefaultSubobject<USaoBladeTrailComponent>(TEXT("Trail"));
	Trail->SetupAttachment(SwordPivot);
	MarkAvatarComponent(Trail, false);
	Trail->SetTranslucentSortPriority(10);

	Aura = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Aura"));
	Aura->SetupAttachment(BodyPivot);
	MarkAvatarComponent(Aura, false);
	Aura->SetTranslucentSortPriority(5);
	Aura->bUseAsyncCooking = false;
}

void ASaoMPAvatarProxy::BeginPlay()
{
	Super::BeginPlay();

	SetActorEnableCollision(false);
	SetCanBeDamaged(false);

	LoadAssets();
	bAssetsReady = BodyMesh && BodyMesh->GetStaticMesh()
		&& HeadMesh && HeadMesh->GetStaticMesh()
		&& RightHand && RightHand->GetSkeletalMeshAsset()
		&& SwordMesh && SwordMesh->GetStaticMesh();

	if (!bAssetsReady)
	{
		UE_LOG(LogSaoMP, Warning, TEXT("%s: аватар собрался не полностью (body=%d head=%d hand=%d sword=%d)"),
			*GetNameSafe(this),
			(BodyMesh && BodyMesh->GetStaticMesh()) ? 1 : 0,
			(HeadMesh && HeadMesh->GetStaticMesh()) ? 1 : 0,
			(RightHand && RightHand->GetSkeletalMeshAsset()) ? 1 : 0,
			(SwordMesh && SwordMesh->GetStaticMesh()) ? 1 : 0);
	}
}

void ASaoMPAvatarProxy::InitProxy(int32 InIndex, const FVector& InFeetLocation, float InFacingYaw)
{
	Index = InIndex;
	FacingYaw = InFacingYaw;

	SetActorLocation(InFeetLocation, false, nullptr, ETeleportType::TeleportPhysics);
	SetActorRotation(FRotator(0.0f, FacingYaw, 0.0f));
	SetActorEnableCollision(false);
}

void ASaoMPAvatarProxy::LoadAssets()
{
	auto WarnMissing = [this](const TCHAR* What)
	{
		UE_LOG(LogSaoMP, Warning, TEXT("%s: не найден ассет %s"), *GetNameSafe(this), What);
	};

	if (UStaticMesh* BodyAsset = LoadObject<UStaticMesh>(nullptr, GBodyMeshPath))
	{
		BodyMesh->SetStaticMesh(BodyAsset);
		FitStaticMesh(BodyMesh, BodyHeightCm, BodyRadiusCm, BodyHeightCm * 0.5f);
	}
	else
	{
		WarnMissing(GBodyMeshPath);
	}

	if (UStaticMesh* HeadAsset = LoadObject<UStaticMesh>(nullptr, GHeadMeshPath))
	{
		HeadMesh->SetStaticMesh(HeadAsset);
		FitStaticMesh(HeadMesh, HeadSizeCm, HeadSizeCm * 0.5f, HeadCenterZ);
	}
	else
	{
		WarnMissing(GHeadMeshPath);
	}

	if (UMaterialInterface* MannyMat1 = LoadObject<UMaterialInterface>(nullptr, GMannyMat1Path))
	{
		BodyMesh->SetMaterial(0, MannyMat1);
	}
	else
	{
		WarnMissing(GMannyMat1Path);
	}

	if (UMaterialInterface* MannyMat2 = LoadObject<UMaterialInterface>(nullptr, GMannyMat2Path))
	{
		HeadMesh->SetMaterial(0, MannyMat2);
	}
	else
	{
		WarnMissing(GMannyMat2Path);
	}

	if (USkeletalMesh* RightHandAsset = LoadObject<USkeletalMesh>(nullptr, GRightHandPath))
	{
		RightHand->SetSkeletalMeshAsset(RightHandAsset);
	}
	else
	{
		WarnMissing(GRightHandPath);
	}

	if (USkeletalMesh* LeftHandAsset = LoadObject<USkeletalMesh>(nullptr, GLeftHandPath))
	{
		LeftHand->SetSkeletalMeshAsset(LeftHandAsset);
	}
	else
	{
		WarnMissing(GLeftHandPath);
	}

	if (UAnimationAsset* IdleAsset = LoadObject<UAnimationAsset>(nullptr, GIdleAnimPath))
	{
		if (RightHand->GetSkeletalMeshAsset())
		{
			RightHand->PlayAnimation(IdleAsset, true);
		}
		if (LeftHand->GetSkeletalMeshAsset())
		{
			LeftHand->PlayAnimation(IdleAsset, true);
		}
	}
	else
	{
		WarnMissing(GIdleAnimPath);
	}

	if (UStaticMesh* SwordAsset = LoadObject<UStaticMesh>(nullptr, GSwordMeshPath))
	{
		SwordMesh->SetStaticMesh(SwordAsset);
		AlignSword();
	}
	else
	{
		WarnMissing(GSwordMeshPath);
	}

	if (UMaterialInterface* TrailMat = LoadObject<UMaterialInterface>(nullptr, GTrailMatPath))
	{
		Trail->SetTrailMaterial(TrailMat);
		Trail->SetTrailColor(FLinearColor(0.25f, 0.70f, 1.0f, 1.0f));
	}
	else
	{
		WarnMissing(GTrailMatPath);
		Trail->SetVisibility(false);
	}

	Trail->MinTipSpeed = TrailMinTipSpeed;
	Trail->OnGetBladeSpan.BindUObject(this, &ASaoMPAvatarProxy::GetBladeSpan);

	BuildAura();
}

void ASaoMPAvatarProxy::FitStaticMesh(UStaticMeshComponent* Component, float TargetHeightCm, float TargetRadiusCm, float CenterZ)
{
	if (!Component || !Component->GetStaticMesh())
	{
		return;
	}

	const FBoxSphereBounds Bounds = Component->GetStaticMesh()->GetBounds();
	const float Height = FMath::Max(Bounds.BoxExtent.Z * 2.0f, 1.0f);
	const float Radius = FMath::Max(FMath::Max(Bounds.BoxExtent.X, Bounds.BoxExtent.Y), 1.0f);

	const float ScaleZ = TargetHeightCm / Height;
	const float ScaleXY = TargetRadiusCm / Radius;

	Component->SetRelativeScale3D(FVector(ScaleXY, ScaleXY, ScaleZ));
	Component->SetRelativeLocation(FVector(0.0f, 0.0f, CenterZ - Bounds.Origin.Z * ScaleZ));
}

void ASaoMPAvatarProxy::AlignSword()
{
	if (!SwordMesh || !SwordMesh->GetStaticMesh())
	{
		return;
	}

	const FBoxSphereBounds Bounds = SwordMesh->GetStaticMesh()->GetBounds();

	int32 Axis = 2;
	float HalfLength = Bounds.BoxExtent.Z;
	if (Bounds.BoxExtent.X > HalfLength)
	{
		Axis = 0;
		HalfLength = Bounds.BoxExtent.X;
	}
	if (Bounds.BoxExtent.Y > HalfLength)
	{
		Axis = 1;
		HalfLength = Bounds.BoxExtent.Y;
	}

	FVector AxisVector = FVector::ZeroVector;
	AxisVector[Axis] = 1.0f;

	const FQuat Align = FQuat::FindBetweenNormals(AxisVector, FVector::UpVector);
	const float Scale = SwordLengthCm / FMath::Max(HalfLength * 2.0f, 1.0f);

	SwordMesh->SetRelativeScale3D(FVector(Scale));
	SwordMesh->SetRelativeRotation(Align.Rotator());

	// Пятка меча — в руку; сам меч смотрит вверх. Тогда pitch-качание плеча
	// двигает кончик по дуге и трейл получает ненулевую скорость.
	const FVector BaseLocal = Bounds.Origin - AxisVector * Bounds.BoxExtent[Axis];
	const FVector BaseRelative = Align.RotateVector(BaseLocal) * Scale;
	SwordMesh->SetRelativeLocation(FVector(10.0f, 0.0f, -8.0f) - BaseRelative);
}

bool ASaoMPAvatarProxy::GetBladeSpan(FVector& OutTip, FVector& OutBase) const
{
	if (!SwordMesh || !SwordMesh->GetStaticMesh())
	{
		return false;
	}

	const FBoxSphereBounds Bounds = SwordMesh->GetStaticMesh()->GetBounds();

	int32 Axis = 2;
	float HalfLength = Bounds.BoxExtent.Z;
	if (Bounds.BoxExtent.X > HalfLength)
	{
		Axis = 0;
		HalfLength = Bounds.BoxExtent.X;
	}
	if (Bounds.BoxExtent.Y > HalfLength)
	{
		Axis = 1;
		HalfLength = Bounds.BoxExtent.Y;
	}

	FVector LocalBase = Bounds.Origin;
	FVector LocalTip = Bounds.Origin;
	LocalBase[Axis] -= Bounds.BoxExtent[Axis];
	LocalTip[Axis] += Bounds.BoxExtent[Axis];

	const FTransform WorldTransform = SwordMesh->GetComponentTransform();
	OutBase = WorldTransform.TransformPosition(LocalBase);
	OutTip = WorldTransform.TransformPosition(LocalTip);
	return true;
}

void ASaoMPAvatarProxy::BuildAura()
{
	if (!Aura)
	{
		return;
	}

	UMaterialInterface* TrailMat = LoadObject<UMaterialInterface>(nullptr, GTrailMatPath);
	if (!TrailMat)
	{
		Aura->SetVisibility(false);
		return;
	}

	UMaterialInstanceDynamic* AuraMaterial = UMaterialInstanceDynamic::Create(TrailMat, this);
	if (AuraMaterial)
	{
		AuraMaterial->SetVectorParameterValue(TEXT("TrailColor"), FLinearColor(0.15f, 0.45f, 1.0f, 1.0f));
		AuraMaterial->SetScalarParameterValue(TEXT("TrailIntensity"), 0.55f);
		Aura->SetMaterial(0, AuraMaterial);
	}

	const int32 Segments = 12;
	const int32 Rings = 8;

	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	Vertices.Reserve((Rings + 1) * (Segments + 1));
	Normals.Reserve((Rings + 1) * (Segments + 1));
	UVs.Reserve((Rings + 1) * (Segments + 1));
	Colors.Reserve((Rings + 1) * (Segments + 1));
	Tangents.Reserve((Rings + 1) * (Segments + 1));

	for (int32 Ring = 0; Ring <= Rings; ++Ring)
	{
		const float V = static_cast<float>(Ring) / static_cast<float>(Rings);
		const float Phi = V * PI;

		for (int32 Segment = 0; Segment <= Segments; ++Segment)
		{
			const float U = static_cast<float>(Segment) / static_cast<float>(Segments);
			const float Theta = U * 2.0f * PI;

			const FVector Normal(
				FMath::Sin(Phi) * FMath::Cos(Theta),
				FMath::Sin(Phi) * FMath::Sin(Theta),
				FMath::Cos(Phi));

			Vertices.Add(Normal * AuraRadiusCm);
			Normals.Add(Normal);
			UVs.Add(FVector2D(U, V));
			// Низкая альфа: аура должна грузить overdraw, но не закрывать тело.
			Colors.Add(FLinearColor(0.15f, 0.45f, 1.0f, 0.10f));
			Tangents.Add(FProcMeshTangent(1.0f, 0.0f, 0.0f));
		}
	}

	for (int32 Ring = 0; Ring < Rings; ++Ring)
	{
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			const int32 I0 = Ring * (Segments + 1) + Segment;
			const int32 I1 = I0 + 1;
			const int32 I2 = I0 + (Segments + 1);
			const int32 I3 = I2 + 1;

			// Наружная сторона: (I0, I2, I1) и (I1, I2, I3).
			Triangles.Add(I0);
			Triangles.Add(I2);
			Triangles.Add(I1);

			Triangles.Add(I1);
			Triangles.Add(I2);
			Triangles.Add(I3);
		}
	}

	Aura->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UVs, Colors, Tangents, false);
	Aura->SetRelativeLocation(FVector(0.0f, 0.0f, 85.0f));
}

void ASaoMPAvatarProxy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	AgeSeconds += DeltaSeconds;

	if (SwordPivot)
	{
		const float SwingAngle = SwingAmplitudeDeg * FMath::Sin(AgeSeconds * SwingSpeedRad);
		SwordPivot->SetRelativeRotation(FRotator(SwingAngle, 0.0f, 0.0f));
	}

	if (Aura)
	{
		const float Pulse = 1.0f + 0.04f * FMath::Sin(AgeSeconds * 2.6f);
		Aura->SetRelativeScale3D(FVector(Pulse));
	}
}

int32 ASaoMPAvatarProxy::GetTrailSamples() const
{
	return Trail ? Trail->GetNumSamples() : 0;
}

FString ASaoMPAvatarProxy::GetStatusString() const
{
	const FVector Location = GetActorLocation();

	return FString::Printf(
		TEXT("#%d loc=(%.0f,%.0f,%.0f) yaw=%.0f ready=%d trail=%d anim=%d sword=%d aura=%d"),
		Index, Location.X, Location.Y, Location.Z, FacingYaw,
		bAssetsReady ? 1 : 0,
		GetTrailSamples(),
		(RightHand && RightHand->GetAnimInstance()) ? 1 : 0,
		(SwordMesh && SwordMesh->GetStaticMesh()) ? 1 : 0,
		(Aura && Aura->GetNumSections() > 0) ? 1 : 0);
}