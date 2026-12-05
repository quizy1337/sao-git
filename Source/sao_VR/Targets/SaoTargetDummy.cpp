// Copyright Epic Games, Inc. All Rights Reserved.

#include "Targets/SaoTargetDummy.h"

#include "Audio/SaoAudioSubsystem.h"
#include "Combat/SaoDamage.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Health/HealthComponent.h"
#include "Hostility/SaoHostilityComponent.h"
#include "Hostility/SaoHostilityMarkerComponent.h"
#include "Misc/ConfigCacheIni.h"
#include "Net/SaoNet.h"
#include "Targets/SaoHealthBeltComponent.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoTarget, Log, All);

namespace
{
	ASaoTargetDummy* FindFirstTarget(UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}

		for (TActorIterator<ASaoTargetDummy> It(World); It; ++It)
		{
			return *It;
		}
		return nullptr;
	}

	FString BeltColorToText(const USaoHealthBeltComponent* Belt)
	{
		if (!Belt)
		{
			return TEXT("n/a");
		}
		const FLinearColor Color = Belt->GetTierColor();
		return FString::Printf(TEXT("(%.2f %.2f %.2f)"), Color.R, Color.G, Color.B);
	}

	// ---------------------------------------------------------------- console

	void SaoTarget_CmdSpawn(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (!World)
		{
			Ar.Logf(TEXT("SaoTarget: no world"));
			return;
		}

		APlayerController* PlayerController = SaoNet::GetLocalPlayerController(World);
		APawn* Pawn = PlayerController ? PlayerController->GetPawn() : nullptr;

		const float DistanceCm = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 350.0f;
		const float YawOffset = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.0f;

		FVector SpawnLocation(0.0f, 0.0f, 210.0f);
		FRotator SpawnRotation = FRotator::ZeroRotator;

		if (Pawn)
		{
			// Направление — по взгляду (HMD), а не по yaw капсулы пешки: в VR
			// игрок часто смотрит не туда, куда повёрнуто тело.
			FVector ViewLocation = Pawn->GetActorLocation();
			FRotator ViewRotation = Pawn->GetActorRotation();
			if (PlayerController)
			{
				PlayerController->GetPlayerViewPoint(ViewLocation, ViewRotation);
			}

			FVector Forward = ViewRotation.Vector();
			Forward.Z = 0.0f;
			Forward = Forward.GetSafeNormal();

			SpawnLocation = ViewLocation + Forward * DistanceCm;
			SpawnLocation.Z = Pawn->GetActorLocation().Z - Pawn->GetSimpleCollisionHalfHeight() + 100.0f;
			// Мишень разворачиваем щитом к игроку.
			SpawnRotation = FRotator(0.0f, ViewRotation.Yaw + 180.0f + YawOffset, 0.0f);
		}

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		ASaoTargetDummy* Target = World->SpawnActor<ASaoTargetDummy>(
			ASaoTargetDummy::StaticClass(), SpawnLocation, SpawnRotation, SpawnParams);

		if (!Target)
		{
			Ar.Logf(TEXT("SaoTarget: spawn failed"));
			return;
		}

		Ar.Logf(TEXT("SaoTarget: spawned %s at (%.0f, %.0f, %.0f)"), *Target->GetName(),
			SpawnLocation.X, SpawnLocation.Y, SpawnLocation.Z);
	}

	void SaoTarget_CmdHit(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		ASaoTargetDummy* Target = FindFirstTarget(World);
		if (!Target)
		{
			Ar.Logf(TEXT("SaoTarget: no target in the world (SaoTarget.Spawn)"));
			return;
		}

		const float Damage = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 50.0f;
		const float Applied = Target->ApplyTestDamage(Damage);

		const UHealthComponent* Health = Target->GetHealthComponent();
		Ar.Logf(TEXT("SaoTarget: hit %s for %.1f -> hp %.0f%%, belt %s"),
			*Target->GetName(), Applied, Health ? Health->GetHealthPercent() * 100.0f : 0.0f,
			*BeltColorToText(Target->HealthBelt));
	}

	void SaoTarget_CmdStatus(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (!World)
		{
			Ar.Logf(TEXT("SaoTarget: no world"));
			return;
		}

		int32 Count = 0;
		for (TActorIterator<ASaoTargetDummy> It(World); It; ++It)
		{
			const ASaoTargetDummy* Target = *It;
			const UHealthComponent* Health = Target->GetHealthComponent();
			const USaoHealthBeltComponent* Belt = Target->HealthBelt;

			Ar.Logf(TEXT("  [%d] %s hp=%.0f/%.0f (%.0f%%) dead=%s belt=%.0f%% radius=%.2fcm arc=%.2fcm yaw=%.1f colour=%s"),
				Count + 1,
				*Target->GetName(),
				Health ? Health->GetHealth() : 0.0f,
				Health ? Health->GetMaxHealth() : 0.0f,
				Health ? Health->GetHealthPercent() * 100.0f : 0.0f,
				(Health && Health->IsDead()) ? TEXT("yes") : TEXT("no"),
				Belt ? Belt->GetHealthFraction() * 100.0f : 0.0f,
				Belt ? Belt->GetBeltRadiusCm() : 0.0f,
				Belt ? USaoHealthBeltComponent::ComputeArcLengthCm(Belt->GetBeltRadiusCm(), Belt->ArcFraction) : 0.0f,
				Belt ? Belt->GetComponentRotation().Yaw : 0.0f,
				*BeltColorToText(Belt));
			++Count;
		}

		if (Count == 0)
		{
			Ar.Logf(TEXT("SaoTarget: no targets in the world"));
		}
		else
		{
			Ar.Logf(TEXT("SaoTarget: %d target(s)"), Count);
		}
	}

	void SaoTarget_CmdReset(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		int32 Count = 0;
		if (World)
		{
			for (TActorIterator<ASaoTargetDummy> It(World); It; ++It)
			{
				It->ResetTargetHealth();
				++Count;
			}
		}
		Ar.Logf(TEXT("SaoTarget: reset %d target(s)"), Count);
	}

	void SaoTarget_CmdSelfTest(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		int32 Passed = 0;
		int32 Failed = 0;

		auto Check = [&Passed, &Failed, &Ar](bool bCondition, const TCHAR* What)
		{
			if (bCondition)
			{
				++Passed;
				Ar.Logf(TEXT("  PASS  %s"), What);
			}
			else
			{
				++Failed;
				Ar.Logf(TEXT("  FAIL  %s"), What);
			}
		};

		auto SameColor = [](const FLinearColor& A, const FLinearColor& B)
		{
			return FMath::IsNearlyEqual(A.R, B.R, 0.002f)
				&& FMath::IsNearlyEqual(A.G, B.G, 0.002f)
				&& FMath::IsNearlyEqual(A.B, B.B, 0.002f);
		};

		// 1. Геометрия: дуга 1/3 кольца радиусом 50 см (0.5 м) — 104.7 см,
		//    и актуальный размер (-35% длины дуги -> 78° на радиусе 42.5 см) — 57.86 см.
		const float ArcLength = USaoHealthBeltComponent::ComputeArcLengthCm(50.0f, 1.0f / 3.0f);
		Check(FMath::IsNearlyEqual(ArcLength, 104.71975f, 0.01f),
			TEXT("belt arc at radius 50 cm and 1/3 ring is 104.72 cm"));
		Check(FMath::IsNearlyEqual(ArcLength * 3.0f, 2.0f * PI * 50.0f, 0.01f),
			TEXT("three arcs close back to a full 50 cm ring"));
		const float ScaledArcLength = USaoHealthBeltComponent::ComputeArcLengthCm(42.5f, 0.65f / 3.0f);
		Check(FMath::IsNearlyEqual(ScaledArcLength, 57.85767f, 0.02f),
			TEXT("belt arc at radius 42.5 cm and 78 deg (-35%) is 57.86 cm"));

		// 2. Пороги цвета: 50% и 20% — границы (на границе ещё «старший» цвет).
		const FLinearColor Green = USaoHealthBeltComponent::GetTierColorForFraction(1.0f);
		const FLinearColor Yellow = USaoHealthBeltComponent::GetTierColorForFraction(0.35f);
		const FLinearColor Red = USaoHealthBeltComponent::GetTierColorForFraction(0.1f);
		Check(!SameColor(Green, Yellow) && !SameColor(Yellow, Red) && !SameColor(Green, Red),
			TEXT("three HP tiers have distinct colours"));
		Check(SameColor(Green, USaoHealthBeltComponent::GetTierColorForFraction(0.5f)),
			TEXT("50% is still green"));
		Check(SameColor(Yellow, USaoHealthBeltComponent::GetTierColorForFraction(0.49f)),
			TEXT("49% is yellow"));
		Check(SameColor(Yellow, USaoHealthBeltComponent::GetTierColorForFraction(0.2f)),
			TEXT("20% is still yellow"));
		Check(SameColor(Red, USaoHealthBeltComponent::GetTierColorForFraction(0.19f)),
			TEXT("19% is red"));

		// 3. Ориентация: игрок слева смотрит в +X -> экранное «вправо» = +Y (yaw 90).
		const float BeltBias = USaoHealthBeltComponent::DefaultBeltYawBiasDeg;

		// Пояс повёрнут по оси влево от «строго справа» (bias 65°), чтобы не прятаться на правой половине.
		const float YawLeft = USaoHealthBeltComponent::ComputeBeltYawDegrees(
			FVector::ZeroVector, FVector(-100.0f, 0.0f, 0.0f), BeltBias);
		Check(FMath::IsNearlyEqual(FMath::UnwindDegrees(YawLeft), FMath::UnwindDegrees(90.0f + BeltBias), 0.1f),
			TEXT("belt is rotated left from the player's right side (yaw 90+bias for +X view)"));

		const float YawSouth = USaoHealthBeltComponent::ComputeBeltYawDegrees(
			FVector::ZeroVector, FVector(0.0f, -100.0f, 0.0f), BeltBias);
		Check(FMath::IsNearlyEqual(FMath::UnwindDegrees(YawSouth), FMath::UnwindDegrees(180.0f + BeltBias), 0.1f),
			TEXT("belt follows the player around (yaw 180+bias for +Y view)"));

		// 4. Дефолты матового белого стекла и уменьшенного (-35%) пояса.
		const USaoHealthBeltComponent* BeltCDO = GetDefault<USaoHealthBeltComponent>();
		Check(BeltCDO && BeltCDO->TrackColor.R >= 0.9f && BeltCDO->TrackColor.G >= 0.9f && BeltCDO->TrackColor.B >= 0.9f,
			TEXT("belt empty track colour is white"));
		Check(BeltCDO && BeltCDO->TrackOpacity > 0.1f && BeltCDO->TrackOpacity < 0.8f,
			TEXT("belt empty track opacity is semi-transparent"));
		Check(BeltCDO && FMath::IsNearlyEqual(BeltCDO->BeltHeightCm, 5.525f, 0.01f),
			TEXT("belt height default is 5.525 cm (-35% from 8.5 cm)"));
		Check(BeltCDO && FMath::IsNearlyEqual(BeltCDO->ArcFraction, 0.65f / 3.0f, 0.002f),
			TEXT("belt arc fraction default is 78 deg (-35% from 120 deg)"));

		Ar.Logf(TEXT("[SaoTarget.SelfTest] PASS %d, FAIL %d"), Passed, Failed);
	}

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoTargetCmdSpawn(
		TEXT("SaoTarget.Spawn"),
		TEXT("SaoTarget.Spawn [distance=350] [yawOffset=0] — spawns a training target in front of the player."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoTarget_CmdSpawn));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoTargetCmdHit(
		TEXT("SaoTarget.Hit"),
		TEXT("SaoTarget.Hit [damage=50] — damages the first training target (bypasses the sword)."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoTarget_CmdHit));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoTargetCmdStatus(
		TEXT("SaoTarget.Status"),
		TEXT("SaoTarget.Status — prints all training targets, HP and belt state."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoTarget_CmdStatus));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoTargetCmdReset(
		TEXT("SaoTarget.Reset"),
		TEXT("SaoTarget.Reset — revives all training targets to full HP."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoTarget_CmdReset));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoTargetCmdSelfTest(
		TEXT("SaoTarget.SelfTest"),
		TEXT("SaoTarget.SelfTest — checks the belt geometry, HP colour thresholds and right-side orientation."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoTarget_CmdSelfTest));
}

ASaoTargetDummy::ASaoTargetDummy()
{
	PrimaryActorTick.bCanEverTick = true;

	// Стойка-мишень: капсула шире прежней (30 см), чтобы меч попадал по телу,
	// а не по воздуху рядом с тонким столбом.
	GetCapsuleComponent()->InitCapsuleSize(30.0f, 100.0f);

	if (Hostility)
	{
		Hostility->Role = ESaoHostilityRole::Mob;
		Hostility->InitialMobColor = ESaoHostilityColor::Red;
		Hostility->bEscalateWhenDamaged = false;
	}

	if (Marker)
	{
		Marker->Anchor = ESaoMarkerAnchor::AboveHead;
		Marker->HeightAboveAnchorCm = 30.0f;
	}

	bAutoRespawn = true;
	RespawnDelaySeconds = 3.0f;

	// Опорная точка качания — на полу, под центром капсулы.
	HitPivot = CreateDefaultSubobject<USceneComponent>(TEXT("HitPivot"));
	HitPivot->SetupAttachment(GetCapsuleComponent());
	HitPivot->SetRelativeLocation(FVector(0.0f, 0.0f, -100.0f));

	// Тело: торс 44 см диаметром и 80 см высотой (100..180 см от пола).
	if (BodyMesh)
	{
		BodyMesh->SetupAttachment(HitPivot);
		BodyMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 140.0f));
		BodyMesh->SetRelativeScale3D(FVector(0.44f, 0.44f, 0.8f));
		BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BodyMesh->SetGenerateOverlapEvents(false);
		BodyMesh->SetCastShadow(true);
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	// Ноги/стойка: 16 см диаметром, 100 см высотой (0..100 см).
	LegsMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LegsMesh"));
	LegsMesh->SetupAttachment(HitPivot);
	LegsMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 50.0f));
	LegsMesh->SetRelativeScale3D(FVector(0.16f, 0.16f, 1.0f));
	LegsMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	LegsMesh->SetGenerateOverlapEvents(false);
	LegsMesh->SetCastShadow(true);
	if (CylinderMesh.Succeeded())
	{
		LegsMesh->SetStaticMesh(CylinderMesh.Object);
	}

	CrossBar = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CrossBar"));
	CrossBar->SetupAttachment(HitPivot);
	CrossBar->SetRelativeLocation(FVector(0.0f, 0.0f, 165.0f));
	CrossBar->SetRelativeRotation(FRotator(0.0f, 0.0f, 90.0f));
	CrossBar->SetRelativeScale3D(FVector(0.12f, 0.12f, 1.6f));
	CrossBar->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CrossBar->SetGenerateOverlapEvents(false);
	CrossBar->SetCastShadow(true);
	if (CylinderMesh.Succeeded())
	{
		CrossBar->SetStaticMesh(CylinderMesh.Object);
	}

	HeadMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeadMesh"));
	HeadMesh->SetupAttachment(HitPivot);
	HeadMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 197.0f));
	HeadMesh->SetRelativeScale3D(FVector(0.34f, 0.34f, 0.34f));
	HeadMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeadMesh->SetGenerateOverlapEvents(false);
	HeadMesh->SetCastShadow(true);
	if (SphereMesh.Succeeded())
	{
		HeadMesh->SetStaticMesh(SphereMesh.Object);
	}

	// Щит-мишень на груди: 70 см; пояс 10 см висит на ~100 см ниже щита.
	TargetBoard = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TargetBoard"));
	TargetBoard->SetupAttachment(HitPivot);
	TargetBoard->SetRelativeLocation(FVector(22.0f, 0.0f, 130.0f));
	TargetBoard->SetRelativeRotation(FRotator(90.0f, 0.0f, 0.0f));
	TargetBoard->SetRelativeScale3D(FVector(0.7f, 0.7f, 0.04f));
	TargetBoard->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TargetBoard->SetGenerateOverlapEvents(false);
	TargetBoard->SetCastShadow(true);
	if (CylinderMesh.Succeeded())
	{
		TargetBoard->SetStaticMesh(CylinderMesh.Object);
	}

	// ------------------------------------------------------------------ модель
	// Мишень-«груша» на деревянной ножке: один статический меш (3 LOD) из
	// Tools/target_pear, собранный как game-ready ассет. Примитивы выше остаются
	// запасным вариантом: если ассет не импортирован, мишень выглядит как раньше,
	// а не пустой.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> PearAsset(
		TEXT("/Game/SaoAssets/Targets/SM_PearDummy.SM_PearDummy"));

	PearMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PearMesh"));
	PearMesh->SetupAttachment(HitPivot);
	PearMesh->SetRelativeLocation(FVector::ZeroVector);      // низ меша = пол (HitPivot на полу)
	PearMesh->SetRelativeScale3D(FVector(1.14f, 1.14f, 1.14f)); // 1.75 м -> 2.0 м под капсулу
	// Меш собран с мишенью на локальной +Y; старый щит смотрел вдоль +X — доворачиваем.
	PearMesh->SetRelativeRotation(FRotator(0.0f, -68.0f, 0.0f));
	PearMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PearMesh->SetGenerateOverlapEvents(false);
	PearMesh->SetCastShadow(true);

	if (PearAsset.Succeeded())
	{
		PearMesh->SetStaticMesh(PearAsset.Object);

		// Примитивы больше не нужны — прячем их целиком.
		UStaticMeshComponent* Parts[] = { BodyMesh, LegsMesh, CrossBar, HeadMesh, TargetBoard };
		for (UStaticMeshComponent* Part : Parts)
		{
			if (Part)
			{
				Part->SetVisibility(false);
				Part->SetHiddenInGame(true);
			}
		}

		// Меш 175 см * 1.14 = 199.5 см (почти вровень с капсулой 200 см):
		// поднимаем ромб над верхушкой груши, чтобы нижний угол не тонул в меше.
		if (Marker)
		{
			Marker->HeightAboveAnchorCm = 42.0f;
		}

		UE_LOG(LogSaoTarget, Log, TEXT("ASaoTargetDummy: using SM_PearDummy (game-ready mesh, 175 cm)"));
	}
	else
	{
		PearMesh->SetVisibility(false);
		UE_LOG(LogSaoTarget, Warning,
			TEXT("ASaoTargetDummy: /Game/SaoAssets/Targets/SM_PearDummy not found — primitive dummy in use"));
	}

	// HP-пояс ставится в центр капсулы — это ровно середина роста сущности.
	HealthBelt = CreateDefaultSubobject<USaoHealthBeltComponent>(TEXT("HealthBelt"));
	HealthBelt->SetupAttachment(GetCapsuleComponent());
	HealthBelt->SetRelativeLocation(FVector::ZeroVector);
}

void ASaoTargetDummy::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	LoadSettings();
}

void ASaoTargetDummy::BeginPlay()
{
	Super::BeginPlay();

	// Прячем примитивы здесь, а не только в конструкторе: у акторов, уже сохранённых
	// в уровне, bVisible компонентов приходит из данных уровня и перебивает CDO.
	if (PearMesh && PearMesh->GetStaticMesh())
	{
		UStaticMeshComponent* Parts[] = { BodyMesh, LegsMesh, CrossBar, HeadMesh, TargetBoard };
		for (UStaticMeshComponent* Part : Parts)
		{
			if (Part)
			{
				Part->SetVisibility(false);
				Part->SetHiddenInGame(true);
			}
		}
	}

	if (HealthComponent)
	{
		HealthComponent->OnDamaged.AddDynamic(this, &ASaoTargetDummy::HandleDamaged);
	}

	ResetHitReaction();
}

void ASaoTargetDummy::LoadSettings()
{
	const TCHAR* Section = TEXT("SaoVR.Targets");

	float MaxHealth = 300.0f;
	GConfig->GetFloat(Section, TEXT("MaxHealth"), MaxHealth, GGameIni);

	if (HealthComponent)
	{
		HealthComponent->MaxHealth = FMath::Max(1.0f, MaxHealth);
		HealthComponent->CurrentHealth = HealthComponent->MaxHealth;
	}

	GConfig->GetBool(Section, TEXT("AutoRespawn"), bAutoRespawn, GGameIni);
	GConfig->GetFloat(Section, TEXT("RespawnDelay"), RespawnDelaySeconds, GGameIni);

	if (HealthBelt)
	{
		GConfig->GetFloat(Section, TEXT("BeltRadiusCm"), HealthBelt->BeltRadiusCm, GGameIni);
		GConfig->GetFloat(Section, TEXT("ArcFraction"), HealthBelt->ArcFraction, GGameIni);
		GConfig->GetFloat(Section, TEXT("BeltHeightCm"), HealthBelt->BeltHeightCm, GGameIni);
		GConfig->GetFloat(Section, TEXT("BorderCm"), HealthBelt->BorderCm, GGameIni);
		GConfig->GetFloat(Section, TEXT("BeltYawBiasDeg"), HealthBelt->BeltYawBiasDeg, GGameIni);
		GConfig->GetFloat(Section, TEXT("TrackOpacity"), HealthBelt->TrackOpacity, GGameIni);
		GConfig->GetFloat(Section, TEXT("TrackColorR"), HealthBelt->TrackColor.R, GGameIni);
		GConfig->GetFloat(Section, TEXT("TrackColorG"), HealthBelt->TrackColor.G, GGameIni);
		GConfig->GetFloat(Section, TEXT("TrackColorB"), HealthBelt->TrackColor.B, GGameIni);

		HealthBelt->BeltRadiusCm = FMath::Max(5.0f, HealthBelt->BeltRadiusCm);
		HealthBelt->ArcFraction = FMath::Clamp(HealthBelt->ArcFraction, 0.05f, 1.0f);
		HealthBelt->BeltHeightCm = FMath::Max(0.5f, HealthBelt->BeltHeightCm);
		HealthBelt->BeltYawBiasDeg = FMath::Clamp(HealthBelt->BeltYawBiasDeg, -80.0f, 80.0f);
		HealthBelt->TrackOpacity = FMath::Clamp(HealthBelt->TrackOpacity, 0.0f, 1.0f);

		// Обновить масштаб сетки и материал уже с настройками из ini (OnRegister
		// успел собрать их на дефолтах CDO).
		HealthBelt->RefreshBeltVisual();
		HealthBelt->SetHealthFraction(HealthComponent ? HealthComponent->GetHealthPercent() : 1.0f);
	}
}

void ASaoTargetDummy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const float Dt = FMath::Clamp(DeltaSeconds, 0.0f, 0.05f);
	if (Dt <= 0.0f || !HitPivot)
	{
		return;
	}

	// Пружина с демпфированием: качание вокруг основания, без AnimBP.
	WobblePitchVelocity += (-HitWobbleStiffness * WobblePitchDeg - HitWobbleDamping * WobblePitchVelocity) * Dt;
	WobblePitchDeg += WobblePitchVelocity * Dt;

	WobbleRollVelocity += (-HitWobbleStiffness * WobbleRollDeg - HitWobbleDamping * WobbleRollVelocity) * Dt;
	WobbleRollDeg += WobbleRollVelocity * Dt;

	if (FMath::Abs(WobblePitchDeg) < 0.01f && FMath::Abs(WobblePitchVelocity) < 0.01f)
	{
		WobblePitchDeg = 0.0f;
		WobblePitchVelocity = 0.0f;
	}
	if (FMath::Abs(WobbleRollDeg) < 0.01f && FMath::Abs(WobbleRollVelocity) < 0.01f)
	{
		WobbleRollDeg = 0.0f;
		WobbleRollVelocity = 0.0f;
	}

	HitPivot->SetRelativeRotation(FRotator(WobblePitchDeg, 0.0f, WobbleRollDeg));
}

void ASaoTargetDummy::HandleDamaged(float DamageAmount, AActor* DamageCauser, AController* InstigatorController)
{
	if (DamageAmount <= 0.0f)
	{
		return;
	}

	const float MaxHealth = HealthComponent ? FMath::Max(1.0f, HealthComponent->GetMaxHealth()) : 100.0f;
	const float Impulse = HitWobbleImpulseDegPerSec
		* FMath::Clamp(DamageAmount / MaxHealth * 4.0f, 0.3f, 1.0f);

	const float Sign = ((HitCounter++ % 2) == 0) ? 1.0f : -1.0f;
	WobblePitchVelocity += Impulse * Sign;
	WobbleRollVelocity += Impulse * 0.45f * -Sign;

	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfxAt(ESaoSound::HitWood, GetActorLocation(),
			FMath::Clamp(DamageAmount / 35.0f, 0.45f, 1.0f));
	}
}

void ASaoTargetDummy::ResetHitReaction()
{
	WobblePitchDeg = 0.0f;
	WobblePitchVelocity = 0.0f;
	WobbleRollDeg = 0.0f;
	WobbleRollVelocity = 0.0f;
	HitCounter = 0;

	if (HitPivot)
	{
		HitPivot->SetRelativeRotation(FRotator::ZeroRotator);
	}
}

float ASaoTargetDummy::GetHealthFraction() const
{
	return HealthComponent ? HealthComponent->GetHealthPercent() : 0.0f;
}

float ASaoTargetDummy::GetEntityHeightCm() const
{
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	return Capsule ? Capsule->GetScaledCapsuleHalfHeight() * 2.0f : 200.0f;
}

void ASaoTargetDummy::ResetTargetHealth()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RespawnTimer);
	}

	Respawn();
	ResetHitReaction();
}

float ASaoTargetDummy::ApplyTestDamage(float Amount)
{
	if (!HealthComponent || Amount <= 0.0f)
	{
		return 0.0f;
	}

	return SaoDamage::ApplyToComponent(HealthComponent, Amount, this, GetInstigatorController());
}