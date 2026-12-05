// Copyright Epic Games, Inc. All Rights Reserved.

#include "Hostility/SaoHostilityComponent.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Health/HealthComponent.h"
#include "Hostility/SaoHostilityMarkerComponent.h"
#include "Hostility/SaoHostilitySubsystem.h"
#include "Hostility/SaoHostilityWorldSubsystem.h"
#include "Hostility/SaoMobCharacter.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoHostilityComponent, Log, All);

USaoHostilityComponent::USaoHostilityComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.0f;
}

void USaoHostilityComponent::BeginPlay()
{
	Super::BeginPlay();

	// Здоровье — общий UHealthComponent проекта (HUD/мобы/враждебность видят один пул HP).
	Health = GetOwner() ? GetOwner()->FindComponentByClass<UHealthComponent>() : nullptr;
	if (Health)
	{
		Health->OnDamaged.AddDynamic(this, &USaoHostilityComponent::HandleHealthDamaged);
		Health->OnDeath.AddDynamic(this, &USaoHostilityComponent::HandleHealthDied);
	}
	else
	{
		UE_LOG(LogSaoHostilityComponent, Warning,
			TEXT("%s: no UHealthComponent — damage and death events will be ignored"), *GetNameSafe(GetOwner()));
	}

	Marker = GetOwner() ? GetOwner()->FindComponentByClass<USaoHostilityMarkerComponent>() : nullptr;

	if (Role == ESaoHostilityRole::Mob)
	{
		MobColor = InitialMobColor;
		CachedColor = MobColor;
	}
	else
	{
		ResolvePersonId();
		CachedColor = GetColor();

		// Люди попадают в реестр: по нему красные мобы ищут ближайшую жертву.
		if (USaoHostilityWorldSubsystem* WorldSubsystem = USaoHostilityWorldSubsystem::Get(this))
		{
			WorldSubsystem->RegisterPerson(this);
		}
	}

	SyncMarker();
}

void USaoHostilityComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Health)
	{
		Health->OnDamaged.RemoveDynamic(this, &USaoHostilityComponent::HandleHealthDamaged);
		Health->OnDeath.RemoveDynamic(this, &USaoHostilityComponent::HandleHealthDied);
	}

	if (USaoHostilityWorldSubsystem* WorldSubsystem = USaoHostilityWorldSubsystem::Get(this))
	{
		WorldSubsystem->UnregisterPerson(this);
	}

	Super::EndPlay(EndPlayReason);
}

void USaoHostilityComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (Role != ESaoHostilityRole::Person)
	{
		return;
	}

	if (PersonId.IsEmpty())
	{
		ResolvePersonId();
	}

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (Now >= NextPollTime)
	{
		NextPollTime = Now + FMath::Max(0.05, static_cast<double>(ColorPollInterval));
		const ESaoHostilityColor LiveColor = GetColor();
		if (LiveColor != CachedColor)
		{
			ApplyColor(LiveColor);
		}
	}
}

ESaoHostilityColor USaoHostilityComponent::GetColor() const
{
	if (Role == ESaoHostilityRole::Mob)
	{
		return MobColor;
	}

	if (const USaoHostilitySubsystem* Subsystem = USaoHostilitySubsystem::Get(this))
	{
		const FString Id = GetPersonId();
		return Subsystem->GetPersonColor(Id.IsEmpty() ? GetNameSafe(GetOwner()) : Id);
	}

	return ESaoHostilityColor::Green;
}

void USaoHostilityComponent::SetRole(ESaoHostilityRole NewRole)
{
	if (Role == NewRole)
	{
		return;
	}

	Role = NewRole;
	if (Role == ESaoHostilityRole::Mob)
	{
		MobColor = InitialMobColor;
		CachedColor = MobColor;
		if (USaoHostilityWorldSubsystem* WorldSubsystem = USaoHostilityWorldSubsystem::Get(this))
		{
			WorldSubsystem->UnregisterPerson(this);
		}
	}
	else
	{
		ResolvePersonId();
		CachedColor = GetColor();
		if (USaoHostilityWorldSubsystem* WorldSubsystem = USaoHostilityWorldSubsystem::Get(this))
		{
			WorldSubsystem->RegisterPerson(this);
		}
	}

	SyncMarker();
}

void USaoHostilityComponent::SetMobColor(ESaoHostilityColor NewColor)
{
	SetRole(ESaoHostilityRole::Mob);
	if (!HasBegunPlay())
	{
		InitialMobColor = NewColor;
	}

	MobColor = NewColor;
	ApplyColor(NewColor);
}

void USaoHostilityComponent::SetPersonId(const FString& NewId)
{
	PersonId = NewId;
	if (Role == ESaoHostilityRole::Person)
	{
		RefreshFromAuthority();
	}
}

FString USaoHostilityComponent::GetPersonId() const
{
	return PersonId;
}

void USaoHostilityComponent::ResolvePersonId()
{
	if (!PersonId.IsEmpty())
	{
		return;
	}

	if (const APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		if (const APlayerState* PlayerState = Pawn->GetPlayerState())
		{
			const FString PlayerName = PlayerState->GetPlayerName();
			if (!PlayerName.IsEmpty())
			{
				PersonId = PlayerName;
				return;
			}
		}
	}

	PersonId = GetNameSafe(GetOwner());
}

bool USaoHostilityComponent::IsHostile() const
{
	return SaoHostilityRules::IsHostileColor(GetColor());
}

void USaoHostilityComponent::RefreshFromAuthority()
{
	if (Role == ESaoHostilityRole::Mob)
	{
		CachedColor = MobColor;
		SyncMarker();
		return;
	}

	if (PersonId.IsEmpty())
	{
		ResolvePersonId();
	}
	ApplyColor(GetColor());
}

void USaoHostilityComponent::ApplyColor(ESaoHostilityColor NewColor)
{
	const ESaoHostilityColor OldColor = CachedColor;
	CachedColor = NewColor;

	if (OldColor == NewColor)
	{
		SyncMarker();
		return;
	}

	if (Role == ESaoHostilityRole::Mob)
	{
		MobColor = NewColor;
	}

	UE_LOG(LogSaoHostilityComponent, Log, TEXT("%s (%s '%s'): colour %s -> %s"),
		*GetNameSafe(GetOwner()), SaoHostilityRoleName(Role), *GetPersonId(),
		SaoHostilityColorName(OldColor), SaoHostilityColorName(NewColor));

	OnColorChanged.Broadcast(OldColor, NewColor);
	SyncMarker();
}

void USaoHostilityComponent::SyncMarker()
{
	if (!Marker)
	{
		Marker = GetOwner() ? GetOwner()->FindComponentByClass<USaoHostilityMarkerComponent>() : nullptr;
	}

	if (Marker)
	{
		Marker->SetMarkerColor(CachedColor);
	}
}

void USaoHostilityComponent::HandleHealthDamaged(float Damage, AActor* DamageCauser, AController* InstigatorController)
{
	if (Role != ESaoHostilityRole::Mob)
	{
		// У людей цвет зависит только от убийств, не от полученного урона.
		return;
	}

	LastAttacker = DamageCauser ? DamageCauser : (InstigatorController ? InstigatorController->GetPawn() : nullptr);

	// Мстит только жёлтый: зелёный остаётся мирным, красный уже нападает.
	if (bEscalateWhenDamaged && GetColor() == ESaoHostilityColor::Yellow)
	{
		ApplyColor(ESaoHostilityColor::Red);

		if (ASaoMobCharacter* Mob = Cast<ASaoMobCharacter>(GetOwner()))
		{
			Mob->OnEscalatedToRed(LastAttacker.Get());
		}
	}
}

void USaoHostilityComponent::HandleHealthDied(AActor* Killer, AController* KillerController)
{
	if (Role == ESaoHostilityRole::Person)
	{
		USaoHostilityComponent* KillerHostility = Killer ? Killer->FindComponentByClass<USaoHostilityComponent>() : nullptr;
		if (!KillerHostility && KillerController)
		{
			if (APawn* KillerPawn = KillerController->GetPawn())
			{
				KillerHostility = KillerPawn->FindComponentByClass<USaoHostilityComponent>();
			}
		}

		if (KillerHostility && KillerHostility != this && KillerHostility->Role == ESaoHostilityRole::Person)
		{
			if (USaoHostilitySubsystem* Subsystem = USaoHostilitySubsystem::Get(this))
			{
				Subsystem->ReportPersonKilled(KillerHostility->GetPersonId(), GetPersonId());
			}
			KillerHostility->RefreshFromAuthority();
		}
		else
		{
			UE_LOG(LogSaoHostilityComponent, Log, TEXT("%s: person died, killer '%s' is not a person — reputation unchanged"),
				*GetPersonId(), *GetNameSafe(Killer));
		}
	}
	else
	{
		UE_LOG(LogSaoHostilityComponent, Log, TEXT("%s: mob died (killer=%s) — reputation not affected"),
			*GetNameSafe(GetOwner()), *GetNameSafe(Killer));
	}

	OnOwnerDied.Broadcast(Killer);
}