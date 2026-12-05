// Copyright Epic Games, Inc. All Rights Reserved.

#include "Hostility/SaoHostilityWorldSubsystem.h"

#include "Combat/SaoDamage.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Health/HealthComponent.h"
#include "Hostility/SaoHostilityCharacter.h"
#include "Hostility/SaoHostilityComponent.h"
#include "Hostility/SaoHostilityMarkerComponent.h"
#include "Hostility/SaoHostilitySubsystem.h"
#include "Hostility/SaoMobCharacter.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/OutputDevice.h"
#include "Misc/Parse.h"
#include "Net/SaoNet.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoHostilityWorld, Log, All);

namespace
{
	constexpr int32 DemoPeopleCount = 3;
	constexpr float DemoBootstrapInterval = 0.5f;

	USaoHostilityWorldSubsystem* FindWorldSubsystem(UWorld* World)
	{
		return World ? World->GetSubsystem<USaoHostilityWorldSubsystem>() : nullptr;
	}

	/** "1"/"quit" в аргументах команды. */
	bool WantsQuit(const TArray<FString>& Args)
	{
		return Args.Num() > 0 && (Args[0] == TEXT("1") || Args[0].Equals(TEXT("quit"), ESearchCase::IgnoreCase));
	}
}

// =========================================================================== lifecycle

void USaoHostilityWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	UE_LOG(LogSaoHostilityWorld, Log, TEXT("Hostility world subsystem initialised for %s"), *GetNameSafe(GetWorld()));
}

void USaoHostilityWorldSubsystem::Deinitialize()
{
	Persons.Reset();
	DemoActors.Reset();
	BootstrappedPawn.Reset();
	PlayerHostility.Reset();
	Super::Deinitialize();
}

TStatId USaoHostilityWorldSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USaoHostilityWorldSubsystem, STATGROUP_Tickables);
}

USaoHostilityWorldSubsystem* USaoHostilityWorldSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject)
	{
		return nullptr;
	}

	if (const UWorld* World = WorldContextObject->GetWorld())
	{
		return World->GetSubsystem<USaoHostilityWorldSubsystem>();
	}

	return nullptr;
}

void USaoHostilityWorldSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	// Игровые часы: жёлтый статус держится 2 игровых дня и снимается сам.
	if (USaoHostilitySubsystem* Rules = USaoHostilitySubsystem::Get(this))
	{
		Rules->AdvanceGameTime(DeltaTime);
	}

	BootstrapAccumulator += DeltaTime;
	if (BootstrapAccumulator >= DemoBootstrapInterval)
	{
		BootstrapAccumulator = 0.0f;
		BootstrapPlayers();
	}
}

// =========================================================================== registry

void USaoHostilityWorldSubsystem::RegisterPerson(USaoHostilityComponent* Person)
{
	if (!Person)
	{
		return;
	}

	Persons.RemoveAll([](const TWeakObjectPtr<USaoHostilityComponent>& Weak)
	{
		return !Weak.IsValid();
	});

	const bool bAlreadyRegistered = Persons.ContainsByPredicate([Person](const TWeakObjectPtr<USaoHostilityComponent>& Weak)
	{
		return Weak.Get() == Person;
	});

	if (!bAlreadyRegistered)
	{
		Persons.Add(Person);
	}
}

void USaoHostilityWorldSubsystem::UnregisterPerson(USaoHostilityComponent* Person)
{
	Persons.RemoveAll([Person](const TWeakObjectPtr<USaoHostilityComponent>& Weak)
	{
		return !Weak.IsValid() || Weak.Get() == Person;
	});
}

int32 USaoHostilityWorldSubsystem::GetRegisteredPersonCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<USaoHostilityComponent>& Weak : Persons)
	{
		if (Weak.IsValid())
		{
			++Count;
		}
	}
	return Count;
}

AActor* USaoHostilityWorldSubsystem::FindNearestPerson(const FVector& Location, float MaxRadiusCm, const AActor* Exclude) const
{
	AActor* Best = nullptr;
	float BestDistanceSq = FMath::Square(FMath::Max(0.0f, MaxRadiusCm));

	for (const TWeakObjectPtr<USaoHostilityComponent>& Weak : Persons)
	{
		USaoHostilityComponent* Candidate = Weak.Get();
		if (!Candidate || Candidate->GetRole() != ESaoHostilityRole::Person)
		{
			continue;
		}

		AActor* CandidateActor = Candidate->GetOwner();
		if (!CandidateActor || CandidateActor == Exclude)
		{
			continue;
		}

		if (const UHealthComponent* CandidateHealth = CandidateActor->FindComponentByClass<UHealthComponent>())
		{
			if (CandidateHealth->IsDead())
			{
				continue;
			}
		}

		const FVector Delta = CandidateActor->GetActorLocation() - Location;
		const float DistanceSq = FVector(Delta.X, Delta.Y, 0.0f).SizeSquared();
		if (DistanceSq <= BestDistanceSq)
		{
			BestDistanceSq = DistanceSq;
			Best = CandidateActor;
		}
	}

	return Best;
}

// ========================================================================== bootstrap

APawn* USaoHostilityWorldSubsystem::GetLocalPlayerPawn() const
{
	const UWorld* World = GetWorld();
	const APlayerController* PC = SaoNet::GetLocalPlayerController(World);
	return PC ? PC->GetPawn() : nullptr;
}

USaoHostilityComponent* USaoHostilityWorldSubsystem::GetPlayerHostility() const
{
	if (PlayerHostility.IsValid())
	{
		return PlayerHostility.Get();
	}

	if (const APawn* Pawn = GetLocalPlayerPawn())
	{
		USaoHostilityComponent* Found = Pawn->FindComponentByClass<USaoHostilityComponent>();
		const_cast<USaoHostilityWorldSubsystem*>(this)->PlayerHostility = Found;
		return Found;
	}

	return nullptr;
}

USaoHostilityComponent* USaoHostilityWorldSubsystem::EnsurePlayerHostility()
{
	if (USaoHostilityComponent* Existing = GetPlayerHostility())
	{
		return Existing;
	}

	BootstrapPlayers();
	return GetPlayerHostility();
}

void USaoHostilityWorldSubsystem::BootstrapPlayers()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (!Pawn)
		{
			continue;
		}

		if (USaoHostilityComponent* Existing = Pawn->FindComponentByClass<USaoHostilityComponent>())
		{
			BootstrappedPawn = Pawn;
			PlayerHostility = Existing;
			continue;
		}

		// Порядок важен: здоровье -> ромб -> враждебность (её BeginPlay ищет оба компонента).
		// Здоровье обычно уже висит на пешке (общий UHealthComponent проекта) — свой не дублируем.
		if (!Pawn->FindComponentByClass<UHealthComponent>())
		{
			UHealthComponent* Health = NewObject<UHealthComponent>(Pawn, TEXT("SaoHostilityHealth"));
			Health->MaxHealth = 100.0f;
			Pawn->AddInstanceComponent(Health);
			Health->RegisterComponent();
		}

		USaoHostilityMarkerComponent* Marker = NewObject<USaoHostilityMarkerComponent>(Pawn, TEXT("SaoHostilityMarker"));
		Marker->Anchor = ESaoMarkerAnchor::Auto;
		Marker->HeightAboveAnchorCm = 42.0f;
		Marker->MarkerWidthCm = 25.2f;
		Marker->MarkerAspectRatio = 1.5f;
		// Свой ромб над головой игроку в VR не нужен: он видит только чужие.
		Marker->bHideForLocalPlayer = true;
		Pawn->AddInstanceComponent(Marker);
		Marker->RegisterComponent();
		if (USceneComponent* Root = Pawn->GetRootComponent())
		{
			Marker->AttachToComponent(Root, FAttachmentTransformRules::KeepRelativeTransform);
		}

		USaoHostilityComponent* Hostility = NewObject<USaoHostilityComponent>(Pawn, TEXT("SaoHostility"));
		Hostility->Role = ESaoHostilityRole::Person;
		Hostility->ColorPollInterval = 0.2f;
		Pawn->AddInstanceComponent(Hostility);
		Hostility->RegisterComponent();
		Hostility->OnOwnerDied.AddDynamic(this, &USaoHostilityWorldSubsystem::HandlePlayerDied);
		Hostility->RefreshFromAuthority();

		BootstrappedPawn = Pawn;
		PlayerHostility = Hostility;

		UE_LOG(LogSaoHostilityWorld, Log,
			TEXT("Bootstrap: attached health/hostility/marker to player pawn %s (person '%s')"),
			*Pawn->GetName(), *Hostility->GetPersonId());
	}
}

void USaoHostilityWorldSubsystem::RefreshAllPersons()
{
	for (const TWeakObjectPtr<USaoHostilityComponent>& Weak : Persons)
	{
		if (USaoHostilityComponent* Person = Weak.Get())
		{
			Person->RefreshFromAuthority();
		}
	}
}

void USaoHostilityWorldSubsystem::HandlePlayerDied(AActor* Killer)
{
	UE_LOG(LogSaoHostilityWorld, Log, TEXT("Player died (killer=%s); demo respawn in 3 s"), *GetNameSafe(Killer));

	APawn* Pawn = BootstrappedPawn.Get();
	UHealthComponent* Health = Pawn ? Pawn->FindComponentByClass<UHealthComponent>() : nullptr;
	if (!Pawn || !Health)
	{
		return;
	}

	FTimerDelegate ReviveDelegate = FTimerDelegate::CreateWeakLambda(this, [this, Pawn, Health]()
	{
		if (!IsValid(Pawn) || !IsValid(Health))
		{
			return;
		}

		Health->Revive();
		if (USaoHostilityComponent* Hostility = Pawn->FindComponentByClass<USaoHostilityComponent>())
		{
			Hostility->RefreshFromAuthority();
		}
		UE_LOG(LogSaoHostilityWorld, Log, TEXT("Player revived"));
	});

	GetWorld()->GetTimerManager().SetTimer(PlayerReviveTimer, ReviveDelegate, 3.0f, false);
}

// =============================================================================== demo

void USaoHostilityWorldSubsystem::SpawnDemo()
{
	ClearDemo();

	UWorld* World = GetWorld();
	APawn* Player = GetLocalPlayerPawn();
	if (!World || !Player)
	{
		UE_LOG(LogSaoHostilityWorld, Warning, TEXT("SpawnDemo: no local player pawn, demo not spawned"));
		return;
	}

	const FVector Base = Player->GetActorLocation();
	const FRotator Facing(0.0f, Player->GetActorRotation().Yaw, 0.0f);
	const FRotator FacingBack(0.0f, Facing.Yaw + 180.0f, 0.0f);

	auto Spot = [&Base, &Facing](float Forward, float Right)
	{
		return Base + Facing.RotateVector(FVector(Forward, Right, 0.0f));
	};

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.Owner = Player;

	static const float PersonForward[DemoPeopleCount] = { 280.0f, 400.0f, 520.0f };
	static const float PersonRight[DemoPeopleCount] = { -110.0f, 0.0f, 110.0f };
	for (int32 Index = 0; Index < DemoPeopleCount; ++Index)
	{
		ASaoHostilityCharacter* Person = World->SpawnActor<ASaoHostilityCharacter>(
			ASaoHostilityCharacter::StaticClass(), Spot(PersonForward[Index], PersonRight[Index]), FacingBack, Params);
		if (!Person)
		{
			continue;
		}

		if (USaoHostilityComponent* Hostility = Person->GetHostilityComponent())
		{
			Hostility->SetPersonId(FString::Printf(TEXT("demo_person_%d"), Index + 1));
		}
		Person->bAutoRespawn = true;
		DemoActors.Add(Person);
	}

	static const ESaoHostilityColor MobColors[3] = {
		ESaoHostilityColor::Green, ESaoHostilityColor::Yellow, ESaoHostilityColor::Red };
	static const float MobRight[3] = { -220.0f, 0.0f, 220.0f };
	for (int32 Index = 0; Index < 3; ++Index)
	{
		ASaoMobCharacter* Mob = World->SpawnActor<ASaoMobCharacter>(
			ASaoMobCharacter::StaticClass(), Spot(700.0f, MobRight[Index]), FacingBack, Params);
		if (!Mob)
		{
			continue;
		}

		Mob->SetInitialColor(MobColors[Index]);
		Mob->bAutoRespawn = true;
		DemoActors.Add(Mob);
	}

	// Демо-людям выдаём разную репутацию через ту же подсистему, что и в игре:
	// person 1 — зелёный, person 2 — жёлтый (1 убийство), person 3 — красный (3+).
	if (USaoHostilitySubsystem* Rules = USaoHostilitySubsystem::Get(this))
	{
		Rules->ReportPersonKilled(TEXT("demo_person_2"), TEXT("demo_victim_a"));
		Rules->ReportPersonKilled(TEXT("demo_person_3"), TEXT("demo_victim_b"));
		Rules->ReportPersonKilled(TEXT("demo_person_3"), TEXT("demo_victim_c"));
		Rules->ReportPersonKilled(TEXT("demo_person_3"), TEXT("demo_victim_d"));
	}

	RefreshAllPersons();

	UE_LOG(LogSaoHostilityWorld, Log,
		TEXT("Demo spawned: %d actors. Indices 1..3 — people (green/yellow/red), 4..6 — mobs (green/yellow/red)"),
		DemoActors.Num());
}

void USaoHostilityWorldSubsystem::ClearDemo()
{
	for (const TWeakObjectPtr<AActor>& Weak : DemoActors)
	{
		if (AActor* Actor = Weak.Get())
		{
			Actor->Destroy();
		}
	}
	DemoActors.Reset();
}

int32 USaoHostilityWorldSubsystem::GetDemoActorCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AActor>& Weak : DemoActors)
	{
		if (Weak.IsValid())
		{
			++Count;
		}
	}
	return Count;
}

AActor* USaoHostilityWorldSubsystem::GetDemoActor(int32 OneBasedIndex) const
{
	const int32 Index = OneBasedIndex - 1;
	return DemoActors.IsValidIndex(Index) ? DemoActors[Index].Get() : nullptr;
}

bool USaoHostilityWorldSubsystem::DamageDemoActor(int32 OneBasedIndex, float Damage, AActor* Causer, AController* Instigator)
{
	AActor* Target = GetDemoActor(OneBasedIndex);
	if (!Target)
	{
		UE_LOG(LogSaoHostilityWorld, Warning, TEXT("DamageDemoActor: no demo actor %d"), OneBasedIndex);
		return false;
	}

	SaoDamage::Apply(Target, Damage, Instigator, Causer);
	return true;
}

int32 USaoHostilityWorldSubsystem::KillDemoPeople(int32 Count, AController* KillerController, AActor* Killer)
{
	int32 Killed = 0;
	for (int32 Index = 1; Index <= DemoPeopleCount && Killed < Count; ++Index)
	{
		AActor* Person = GetDemoActor(Index);
		if (!Person)
		{
			continue;
		}

		const UHealthComponent* PersonHealth = Person->FindComponentByClass<UHealthComponent>();
		if (PersonHealth && PersonHealth->IsDead())
		{
			continue;
		}

		if (DamageDemoActor(Index, 99999.0f, Killer, KillerController))
		{
			++Killed;
		}
	}
	return Killed;
}

void USaoHostilityWorldSubsystem::PrintStatus(FOutputDevice& Ar)
{
	const USaoHostilitySubsystem* Rules = USaoHostilitySubsystem::Get(this);
	const double GameTime = Rules ? Rules->GetGameTimeSeconds() : 0.0;
	const double DayLength = Rules ? Rules->GetGameDayLengthSeconds() : 0.0;
	const double Window = Rules ? Rules->GetWindowSeconds() : 0.0;

	Ar.Logf(TEXT("SaoHostility: game clock %.1f s (%.2f days, day=%.0f s), window=%.0f s, red at %d kills"),
		GameTime, DayLength > 0.0 ? GameTime / DayLength : 0.0, DayLength, Window, Rules ? Rules->KillsForRed : 0);

	APawn* Player = GetLocalPlayerPawn();
	if (const USaoHostilityComponent* LocalHostility = GetPlayerHostility())
	{
		const FString PersonId = LocalHostility->GetPersonId();
		Ar.Logf(TEXT("  player: pawn=%s person='%s' colour=%s kills=%d yellowLeft=%.1f s"),
			*GetNameSafe(Player), *PersonId, SaoHostilityColorName(LocalHostility->GetColor()),
			Rules ? Rules->GetPersonKillCount(PersonId) : 0, Rules ? Rules->GetYellowSecondsLeft(PersonId) : 0.0);
	}
	else
	{
		Ar.Logf(TEXT("  player: pawn=%s has no hostility component yet"), *GetNameSafe(Player));
	}

	const int32 DemoCount = GetDemoActorCount();
	Ar.Logf(TEXT("  demo actors: %d"), DemoCount);
	for (int32 Index = 1; Index <= DemoCount; ++Index)
	{
		AActor* Actor = GetDemoActor(Index);
		const USaoHostilityComponent* Hostility = Actor ? Actor->FindComponentByClass<USaoHostilityComponent>() : nullptr;
		const UHealthComponent* Health = Actor ? Actor->FindComponentByClass<UHealthComponent>() : nullptr;
		if (!Hostility)
		{
			continue;
		}

		Ar.Logf(TEXT("    [%d] %s role=%s colour=%s person='%s' hp=%.0f%s"),
			Index, *GetNameSafe(Actor), SaoHostilityRoleName(Hostility->GetRole()),
			SaoHostilityColorName(Hostility->GetColor()), *Hostility->GetPersonId(),
			Health ? Health->GetHealth() : 0.0, (Health && Health->IsDead()) ? TEXT(" DEAD") : TEXT(""));
	}
}

// ========================================================================== console

namespace
{
	void SaoHostility_CmdSpawn(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (USaoHostilityWorldSubsystem* WorldSubsystem = FindWorldSubsystem(World))
		{
			WorldSubsystem->SpawnDemo();
			Ar.Logf(TEXT("SaoHostility: demo stand spawned — 1..3 people, 4..6 mobs"));
		}
		else
		{
			Ar.Logf(TEXT("SaoHostility: hostility world subsystem is not available"));
		}
	}

	void SaoHostility_CmdClear(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (USaoHostilityWorldSubsystem* WorldSubsystem = FindWorldSubsystem(World))
		{
			WorldSubsystem->ClearDemo();
			Ar.Logf(TEXT("SaoHostility: demo stand cleared"));
		}
	}

	void SaoHostility_CmdHit(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		USaoHostilityWorldSubsystem* WorldSubsystem = FindWorldSubsystem(World);
		if (!WorldSubsystem)
		{
			Ar.Logf(TEXT("SaoHostility: hostility world subsystem is not available"));
			return;
		}

		const int32 Index = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
		const float Damage = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 30.0f;
		APlayerController* PC = SaoNet::GetLocalPlayerController(World);
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;

		if (WorldSubsystem->DamageDemoActor(Index, Damage, Pawn, PC))
		{
			Ar.Logf(TEXT("SaoHostility: demo[%d] hit for %.1f by player"), Index, Damage);
		}
		else
		{
			Ar.Logf(TEXT("SaoHostility: demo[%d] not found"), Index);
		}
	}

	void SaoHostility_CmdKillPeople(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		USaoHostilityWorldSubsystem* WorldSubsystem = FindWorldSubsystem(World);
		if (!WorldSubsystem)
		{
			Ar.Logf(TEXT("SaoHostility: hostility world subsystem is not available"));
			return;
		}

		const int32 Count = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 1;
		APlayerController* PC = SaoNet::GetLocalPlayerController(World);
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		const int32 Killed = WorldSubsystem->KillDemoPeople(Count, PC, Pawn);
		Ar.Logf(TEXT("SaoHostility: player killed %d demo person(s)"), Killed);
	}

	void SaoHostility_CmdStatus(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (USaoHostilityWorldSubsystem* WorldSubsystem = FindWorldSubsystem(World))
		{
			WorldSubsystem->PrintStatus(Ar);
		}
		else
		{
			Ar.Logf(TEXT("SaoHostility: hostility world subsystem is not available"));
		}
	}

	void SaoHostility_CmdAdvance(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		USaoHostilityWorldSubsystem* WorldSubsystem = FindWorldSubsystem(World);
		USaoHostilitySubsystem* Rules = WorldSubsystem ? USaoHostilitySubsystem::Get(WorldSubsystem) : nullptr;
		if (!WorldSubsystem || !Rules)
		{
			Ar.Logf(TEXT("SaoHostility: hostility subsystem is not available"));
			return;
		}

		const double Seconds = Args.Num() > 0 ? FCString::Atod(*Args[0]) : 0.0;
		if (Seconds <= 0.0)
		{
			Ar.Logf(TEXT("SaoHostility.Advance <seconds> — move the in-game clock"));
			return;
		}

		Rules->DebugAdvanceGameTime(Seconds);
		WorldSubsystem->RefreshAllPersons();
		Ar.Logf(TEXT("SaoHostility: game clock advanced by %.1f s -> %.1f s"), Seconds, Rules->GetGameTimeSeconds());
	}

	void SaoHostility_CmdReset(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		USaoHostilityWorldSubsystem* WorldSubsystem = FindWorldSubsystem(World);
		USaoHostilitySubsystem* Rules = WorldSubsystem ? USaoHostilitySubsystem::Get(WorldSubsystem) : nullptr;
		if (!WorldSubsystem || !Rules)
		{
			Ar.Logf(TEXT("SaoHostility: hostility subsystem is not available"));
			return;
		}

		Rules->ResetAll();
		WorldSubsystem->RefreshAllPersons();
		Ar.Logf(TEXT("SaoHostility: reputation reset"));
	}
}

static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoHostilityCmdSpawn(
	TEXT("SaoHostility.Spawn"),
	TEXT("Spawns the hostility demo stand: 3 people (green/yellow/red) and 3 mobs (green/yellow/red) in front of the player."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoHostility_CmdSpawn));

static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoHostilityCmdClear(
	TEXT("SaoHostility.Clear"),
	TEXT("Removes the hostility demo stand."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoHostility_CmdClear));

static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoHostilityCmdHit(
	TEXT("SaoHostility.Hit"),
	TEXT("SaoHostility.Hit <index 1..6> [damage=30] — the player damages a demo actor."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoHostility_CmdHit));

static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoHostilityCmdKillPeople(
	TEXT("SaoHostility.KillPerson"),
	TEXT("SaoHostility.KillPerson [count=1] — the player kills demo people (counts toward reputation)."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoHostility_CmdKillPeople));

static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoHostilityCmdStatus(
	TEXT("SaoHostility.Status"),
	TEXT("Prints hostility colours, kill counters and demo stand state."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoHostility_CmdStatus));

static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoHostilityCmdAdvanceClock(
	TEXT("SaoHostility.Advance"),
	TEXT("SaoHostility.Advance <seconds> — debug: move the in-game clock forward."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoHostility_CmdAdvance));

static FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoHostilityCmdReset(
	TEXT("SaoHostility.Reset"),
	TEXT("Clears all person reputation (debug)."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoHostility_CmdReset));
