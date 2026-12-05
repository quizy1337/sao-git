// Copyright Epic Games, Inc. All Rights Reserved.

#include "Hostility/SaoMobCharacter.h"

#include "Audio/SaoAudioSubsystem.h"
#include "Combat/SaoDamage.h"
#include "Combat/SaoMobDeathComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Health/HealthComponent.h"
#include "Hostility/SaoHostilityComponent.h"
#include "Hostility/SaoHostilityMarkerComponent.h"
#include "Hostility/SaoHostilityWorldSubsystem.h"
#include "HUD/SaoKillResultComponent.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoMob, Log, All);

ASaoMobCharacter::ASaoMobCharacter()
{
	// Моб крупнее человека: капсула 110 см в диаметре, 200 см в высоту.
	GetCapsuleComponent()->InitCapsuleSize(55.0f, 100.0f);

	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->MaxWalkSpeed = ChaseSpeedCmS;
		Move->bOrientRotationToMovement = false;
	}

	if (BodyMesh)
	{
		static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		if (SphereMesh.Succeeded())
		{
			BodyMesh->SetStaticMesh(SphereMesh.Object);
		}
		// Тело-заглушка меньше капсулы: ромб на середине тела (+30 см) должен быть виден,
		// а не тонуть в меше. На боевые параметры размер тела не влияет.
		BodyMesh->SetRelativeScale3D(FVector(0.55f, 0.55f, 0.55f));
	}

	if (HealthComponent)
	{
		HealthComponent->MaxHealth = 120.0f;
	}

	if (Hostility)
	{
		Hostility->Role = ESaoHostilityRole::Mob;
		Hostility->InitialMobColor = ESaoHostilityColor::Green;
	}

	if (Marker)
	{
		// Ромб моба виден всем, включая локального игрока.
		Marker->bHideForLocalPlayer = false;
	}

	MobDeathComponent = CreateDefaultSubobject<USaoMobDeathComponent>(TEXT("MobDeathComponent"));
}

void ASaoMobCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->MaxWalkSpeed = ChaseSpeedCmS;
	}
}

void ASaoMobCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (MobDeathComponent)
	{
		MobDeathComponent->ResetDeath();
	}
	bPendingKillNotification = false;
	LastDeathKiller.Reset();
	LastDeathKillerController.Reset();
	Super::EndPlay(EndPlayReason);
}

void ASaoMobCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HealthComponent && HealthComponent->IsDead())
	{
		return;
	}
	TickAggression(DeltaSeconds);
}

void ASaoMobCharacter::HandleDied(AActor* Killer, AController* KillerController)
{
	Super::HandleDied(Killer, KillerController);

	LastDeathKiller = Killer;
	LastDeathKillerController = KillerController;
	bPendingKillNotification = true;

	if (!MobDeathComponent)
	{
		HideMobCorpse();
		return;
	}

	// База скрыла актор сразу; возвращаем видимость на время залагивания и глитча.
	SetActorHiddenInGame(false);
	if (BodyMesh)
	{
		BodyMesh->SetVisibility(true, true);
	}
	if (Marker)
	{
		Marker->SetVisibility(true, true);
	}

	MobDeathComponent->BeginDeath(BodyMesh,
		FSimpleDelegate::CreateUObject(this, &ASaoMobCharacter::HideMobCorpse));
}

void ASaoMobCharacter::HideMobCorpse()
{
	SetActorHiddenInGame(true);
	if (BodyMesh)
	{
		BodyMesh->SetVisibility(false, true);
	}
	if (Marker)
	{
		Marker->SetVisibility(false, true);
	}

	if (bPendingKillNotification)
	{
		bPendingKillNotification = false;
		FSaoMobKillReward Reward;
		Reward.Exp = RewardExp;
		Reward.Col = RewardCol;
		Reward.Items = RewardItems;
		Reward = USaoKillResultComponent::ResolveRewardConfig(TEXT("Mob"), Reward);
		Reward.MobName = GetName();
		USaoKillResultComponent::NotifyMobKilled(
			this, LastDeathKiller.Get(), LastDeathKillerController.Get(), Reward);
		LastDeathKiller.Reset();
		LastDeathKillerController.Reset();
	}
}

void ASaoMobCharacter::Respawn()
{
	if (MobDeathComponent)
	{
		MobDeathComponent->ResetDeath();
	}
	bPendingKillNotification = false;
	LastDeathKiller.Reset();
	LastDeathKillerController.Reset();
	if (BodyMesh)
	{
		BodyMesh->SetVisibility(true, true);
	}

	RetaliateTarget.Reset();
	CachedNearbyPerson.Reset();
	NextNearbySearchTime = 0.0;
	NextAttackTime = 0.0;

	if (Hostility && Hostility->GetRole() == ESaoHostilityRole::Mob)
	{
		Hostility->SetMobColor(Hostility->InitialMobColor);
	}

	Super::Respawn();
}

bool ASaoMobCharacter::IsAliveTarget(const AActor* Target)
{
	if (!IsValid(Target))
	{
		return false;
	}

	const UHealthComponent* TargetHealth = Target->FindComponentByClass<UHealthComponent>();
	return !TargetHealth || !TargetHealth->IsDead();
}

void ASaoMobCharacter::OnEscalatedToRed(AActor* Attacker)
{
	RetaliateTarget = Attacker;
	CachedNearbyPerson.Reset();
	NextNearbySearchTime = 0.0;

	UE_LOG(LogSaoMob, Log, TEXT("%s escalated to red, retaliating against %s"),
		*GetName(), *GetNameSafe(Attacker));
}

void ASaoMobCharacter::SetRetaliateTarget(AActor* Target)
{
	RetaliateTarget = Target;
	CachedNearbyPerson.Reset();
	NextNearbySearchTime = 0.0;
}

AActor* ASaoMobCharacter::FindNearestPerson() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	if (const USaoHostilityWorldSubsystem* WorldSubsystem = World->GetSubsystem<USaoHostilityWorldSubsystem>())
	{
		return WorldSubsystem->FindNearestPerson(GetActorLocation(), AggroRadiusCm, this);
	}

	return nullptr;
}

void ASaoMobCharacter::TickAggression(float DeltaSeconds)
{
	if (!Hostility || !SaoHostilityRules::IsHostileColor(Hostility->GetColor()))
	{
		// Зелёный и жёлтый мобы сами не нападают.
		return;
	}

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	AActor* Target = IsAliveTarget(RetaliateTarget.Get()) ? RetaliateTarget.Get() : nullptr;

	if (!Target)
	{
		if (!IsAliveTarget(CachedNearbyPerson.Get()) || Now >= NextNearbySearchTime)
		{
			CachedNearbyPerson = FindNearestPerson();
			NextNearbySearchTime = Now + 0.5;
		}
		Target = CachedNearbyPerson.Get();
	}

	if (!Target)
	{
		return;
	}

	FVector ToTarget = Target->GetActorLocation() - GetActorLocation();
	ToTarget.Z = 0.0f;
	const float Distance = ToTarget.Size();
	if (Distance > KINDA_SMALL_NUMBER)
	{
		const FVector Direction = ToTarget / Distance;
		SetActorRotation(FRotator(0.0f, Direction.Rotation().Yaw, 0.0f));

		if (Distance > AttackRangeCm)
		{
			// bForce = true: у моба нет AIController, а APawn::AddMovementInput
			// без контроллера игнорирует ввод (обычный путь — через контроллер).
			AddMovementInput(Direction, 1.0f, /*bForce=*/true);
			return;
		}
	}

	if (World && Now >= NextAttackTime)
	{
		PerformAttack(Target);
	}
}

void ASaoMobCharacter::PerformAttack(AActor* Target)
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	NextAttackTime = Now + FMath::Max(0.1, static_cast<double>(AttackIntervalSeconds));

	SaoDamage::Apply(Target, AttackDamage, GetController(), this);
	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfxAt(ESaoSound::MobAttack, GetActorLocation(), 1.0f, 0.08f);
	}
	UE_LOG(LogSaoMob, Log, TEXT("%s hits %s for %.1f"), *GetName(), *GetNameSafe(Target), AttackDamage);
}