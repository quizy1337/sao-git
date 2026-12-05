// Copyright Epic Games, Inc. All Rights Reserved.

#include "Hostility/SaoHostilityCharacter.h"

#include "Combat/SaoDamage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Health/HealthComponent.h"
#include "Hostility/SaoHostilityComponent.h"
#include "Hostility/SaoHostilityMarkerComponent.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoHostilityCharacter, Log, All);

ASaoHostilityCharacter::ASaoHostilityCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// Тело человека по умолчанию: капсула как у игрока.
	GetCapsuleComponent()->InitCapsuleSize(34.0f, 88.0f);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;
	AutoPossessAI = EAutoPossessAI::Disabled;

	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		// Без AIController CharacterMovement по умолчанию не тикает: мобы должны
		// ходить сами, а демо-персонажи — падать на пол.
		Move->bRunPhysicsWithNoController = true;
		Move->bOrientRotationToMovement = false;
		Move->MaxWalkSpeed = 200.0f;
		Move->BrakingDecelerationWalking = 2000.0f;
	}

	// Скелетного меша у демо-персонажей нет: тело — примитив движка.
	if (USkeletalMeshComponent* SkeletalMesh = GetMesh())
	{
		SkeletalMesh->SetVisibility(false);
		SkeletalMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(GetCapsuleComponent());
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyMesh->SetGenerateOverlapEvents(false);
	BodyMesh->SetCastShadow(false);
	BodyMesh->SetRelativeLocation(FVector::ZeroVector);
	BodyMesh->SetRelativeScale3D(FVector(0.36f, 0.36f, 1.72f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMesh.Succeeded())
	{
		BodyMesh->SetStaticMesh(CylinderMesh.Object);
	}

	HealthComponent = CreateDefaultSubobject<UHealthComponent>(TEXT("HealthComponent"));
	HealthComponent->MaxHealth = 100.0f;

	Hostility = CreateDefaultSubobject<USaoHostilityComponent>(TEXT("Hostility"));
	Hostility->Role = ESaoHostilityRole::Person;
	Hostility->ColorPollInterval = 0.2f;

	Marker = CreateDefaultSubobject<USaoHostilityMarkerComponent>(TEXT("HostilityMarker"));
	Marker->SetupAttachment(GetCapsuleComponent());
	Marker->HeightAboveAnchorCm = 42.0f;
	Marker->MarkerWidthCm = 25.2f;
	Marker->MarkerAspectRatio = 1.5f;
}

void ASaoHostilityCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (HealthComponent)
	{
		HealthComponent->OnDeath.AddDynamic(this, &ASaoHostilityCharacter::HandleDied);
	}
}

void ASaoHostilityCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RespawnTimer);
	}

	Super::EndPlay(EndPlayReason);
}

float ASaoHostilityCharacter::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent,
	AController* EventInstigator, AActor* DamageCauser)
{
	const float ActualDamage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);

	if (HealthComponent && ActualDamage > 0.0f)
	{
		SaoDamage::ApplyToComponent(HealthComponent, ActualDamage, DamageCauser, EventInstigator);
	}

	return ActualDamage;
}

void ASaoHostilityCharacter::SetInitialColor(ESaoHostilityColor NewColor)
{
	if (Hostility && Hostility->GetRole() == ESaoHostilityRole::Mob)
	{
		Hostility->InitialMobColor = NewColor;
		Hostility->SetMobColor(NewColor);
	}
}

void ASaoHostilityCharacter::HandleDied(AActor* Killer, AController* KillerController)
{
	UE_LOG(LogSaoHostilityCharacter, Log, TEXT("%s died (killer=%s), respawn=%s"),
		*GetName(), *GetNameSafe(Killer), bAutoRespawn ? TEXT("yes") : TEXT("no"));

	SetActorHiddenInGame(true);
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->StopMovementImmediately();
		Move->DisableMovement();
	}

	if (bAutoRespawn)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(RespawnTimer, this, &ASaoHostilityCharacter::Respawn,
				FMath::Max(0.5f, RespawnDelaySeconds), false);
		}
	}
}

void ASaoHostilityCharacter::Respawn()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RespawnTimer);
	}

	if (HealthComponent)
	{
		HealthComponent->Revive();
	}

	SetActorHiddenInGame(false);
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	}
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->SetMovementMode(MOVE_Walking);
	}

	if (Marker)
	{
		Marker->SetVisibility(true, true);
	}

	UE_LOG(LogSaoHostilityCharacter, Log, TEXT("%s respawned"), *GetName());
}