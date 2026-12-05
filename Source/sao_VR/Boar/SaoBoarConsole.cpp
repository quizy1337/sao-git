// Copyright Epic Games, Inc. All Rights Reserved.
//
// Консольные команды кабана — нужны автотестам PlaytestRig:
//   SaoBoar.Spawn [distanceCm]  — поставить кабана перед игроком на пол;
//   SaoBoar.Status              — список кабанов (HP, состояние, дистанция);
//   SaoBoar.Dead [name]         — убить указанного/ближайшего (проверка осколков и респавна).
//
// Почему отдельным файлом, а не в SaoBoarCharacter.cpp: класс кабана не должен
// знать про тестовый канал; команды — это отладочный слой, как SaoTarget.*.

#include "Boar/SaoBoarCharacter.h"

#include "Combat/SaoDamage.h"
#include "Combat/SaoMobDeathComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Health/HealthComponent.h"
#include "Net/SaoNet.h"
#include "Targets/SaoHealthBeltComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoBoarConsole, Log, All);

namespace
{
	UWorld* BoarConsoleWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if ((Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE) && Context.World())
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	APawn* BoarConsolePlayerPawn(UWorld* World)
	{
		APlayerController* PC = SaoNet::GetLocalPlayerController(World);
		return PC ? PC->GetPawn() : nullptr;
	}

	ASaoBoarCharacter* FindBoarByName(UWorld* World, const FString& Name)
	{
		for (TActorIterator<ASaoBoarCharacter> It(World); It; ++It)
		{
			if (It->GetName().Equals(Name, ESearchCase::IgnoreCase))
			{
				return *It;
			}
		}
		return nullptr;
	}

	ASaoBoarCharacter* FindNearestBoar(UWorld* World, const FVector& From)
	{
		ASaoBoarCharacter* Best = nullptr;
		float BestDistance = TNumericLimits<float>::Max();
		for (TActorIterator<ASaoBoarCharacter> It(World); It; ++It)
		{
			const float Distance = static_cast<float>(FVector::Dist(It->GetActorLocation(), From));
			if (Distance < BestDistance)
			{
				BestDistance = Distance;
				Best = *It;
			}
		}
		return Best;
	}

	void SaoBoarSpawn(const TArray<FString>& Args, UWorld* World)
	{
		World = World ? World : BoarConsoleWorld();
		APawn* Player = BoarConsolePlayerPawn(World);
		if (!World || !Player)
		{
			UE_LOG(LogSaoBoarConsole, Display, TEXT("[SaoBoar.Spawn] no-world-or-player"));
			return;
		}

		const float DistanceCm = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 500.0f;
		const FVector PlayerLocation = Player->GetActorLocation();
		const FVector Forward = Player->GetActorForwardVector();
		const FVector Target = PlayerLocation + Forward * FMath::Clamp(DistanceCm, 100.0f, 5000.0f);
		const FVector PlayerFeet = PlayerLocation - FVector(0.0f, 0.0f, Player->GetSimpleCollisionHalfHeight());

		// Ищем пол под точкой: спавнить кабана в воздухе нельзя — он повиснет.
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SaoBoarSpawn), false, Player);
		const FVector TraceStart = FVector(Target.X, Target.Y, PlayerFeet.Z + 250.0f);
		const FVector TraceEnd = FVector(Target.X, Target.Y, PlayerFeet.Z - 400.0f);
		World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, Params);
		const float GroundZ = Hit.bBlockingHit ? static_cast<float>(Hit.ImpactPoint.Z) : static_cast<float>(PlayerFeet.Z);

		FVector SpawnLocation(Target.X, Target.Y, GroundZ + 72.0f);
		FRotator SpawnRotation = (PlayerLocation - SpawnLocation).Rotation();
		SpawnRotation.Pitch = 0.0f;
		SpawnRotation.Roll = 0.0f;

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASaoBoarCharacter* Boar = World->SpawnActor<ASaoBoarCharacter>(ASaoBoarCharacter::StaticClass(), SpawnLocation, SpawnRotation, SpawnParams);
		if (!Boar)
		{
			UE_LOG(LogSaoBoarConsole, Display, TEXT("[SaoBoar.Spawn] failed at (%.0f %.0f %.0f)"), SpawnLocation.X, SpawnLocation.Y, SpawnLocation.Z);
			return;
		}

		UE_LOG(LogSaoBoarConsole, Log, TEXT("SaoBoar: spawned %s at (%.0f %.0f %.0f) dist=%.0f ground=%.0f"),
			*Boar->GetName(), SpawnLocation.X, SpawnLocation.Y, SpawnLocation.Z,
			static_cast<float>(FVector::Dist2D(PlayerLocation, SpawnLocation)), GroundZ);
	}

	void SaoBoarFreeze(const TArray<FString>& Args, UWorld* World)
	{
		World = World ? World : BoarConsoleWorld();
		if (!World)
		{
			UE_LOG(LogSaoBoarConsole, Display, TEXT("[SaoBoar.Freeze] no-world"));
			return;
		}

		ASaoBoarCharacter* Boar = Args.Num() > 0 ? FindBoarByName(World, Args[0]) : nullptr;
		if (!Boar)
		{
			if (APawn* Player = BoarConsolePlayerPawn(World))
			{
				Boar = FindNearestBoar(World, Player->GetActorLocation());
			}
		}
		if (!Boar)
		{
			UE_LOG(LogSaoBoarConsole, Display, TEXT("[SaoBoar.Freeze] no-boar"));
			return;
		}

		const bool bFreeze = Args.Num() < 2 || Args[1] != TEXT("0");
		if (UCharacterMovementComponent* Move = Boar->GetCharacterMovement())
		{
			if (bFreeze)
			{
				Move->StopMovementImmediately();
				Move->DisableMovement();
			}
			else
			{
				Move->SetMovementMode(MOVE_Walking);
			}
		}

		UE_LOG(LogSaoBoarConsole, Display, TEXT("[SaoBoar.Freeze] name=%s frozen=%d"), *Boar->GetName(), bFreeze ? 1 : 0);
	}

	void SaoBoarEyeGlow(const TArray<FString>& Args, UWorld* World)
	{
		World = World ? World : BoarConsoleWorld();
		if (!World)
		{
			return;
		}

		const bool bOn = Args.Num() > 0 && Args[0] != TEXT("0");
		ASaoBoarCharacter* Boar = Args.Num() > 1 ? FindBoarByName(World, Args[1]) : nullptr;
		if (!Boar)
		{
			if (APawn* Player = BoarConsolePlayerPawn(World))
			{
				Boar = FindNearestBoar(World, Player->GetActorLocation());
			}
		}
		if (!Boar)
		{
			UE_LOG(LogSaoBoarConsole, Display, TEXT("[SaoBoar.EyeGlow] no-boar"));
			return;
		}

		Boar->SetEyeGlowVisible(bOn);
		UE_LOG(LogSaoBoarConsole, Display, TEXT("[SaoBoar.EyeGlow] name=%s eyes=%d"),
			*Boar->GetName(), Boar->IsEyeGlowVisible() ? 1 : 0);
	}

	void SaoBoarStatus(const TArray<FString>& /*Args*/, UWorld* World)
	{
		World = World ? World : BoarConsoleWorld();
		if (!World)
		{
			UE_LOG(LogSaoBoarConsole, Display, TEXT("[SaoBoar.Status] no-world"));
			return;
		}

		int32 Count = 0;
		for (TActorIterator<ASaoBoarCharacter> It(World); It; ++It)
		{
			const UHealthComponent* Health = It->GetHealthComponent();
			const FVector Pending = It->GetPendingMovementInputVector();
			AController* Ctrl = It->GetController();
			const UPrimitiveComponent* Capsule = It->GetCapsuleComponent();
			const USaoMobDeathComponent* DeathComp = It->GetMobDeathComponent();
			const TCHAR* DeathPhaseStr = DeathComp
				? USaoMobDeathComponent::PhaseToString(DeathComp->GetDeathPhase())
				: TEXT("none");
			const USaoHealthBeltComponent* Belt = It->GetHealthBelt();
			const bool bBeltVisible = Belt && Belt->IsVisible() && !Belt->bHiddenInGame;
			UE_LOG(LogSaoBoarConsole, Display,
				TEXT("[SaoBoar.Status] %s hp=%.1f/%.1f state=%d loc=(%.0f %.0f %.0f) vel=%.0f maxSpeed=%.0f ctrl=%s ctrlTick=%d awake=%d input=(%.2f %.2f %.2f) ignored=%d profile=%s col=%d ground=%d anim=%s/%.2f skel=%d death=%s hidden=%d beltVis=%d beltFrac=%.2f dmg=%.0f eyes=%d"),
				*It->GetName(),
				Health ? Health->GetHealth() : -1.0f,
				Health ? Health->GetMaxHealth() : -1.0f,
				static_cast<int32>(It->GetBrainState()),
				It->GetActorLocation().X, It->GetActorLocation().Y, It->GetActorLocation().Z,
				static_cast<float>(It->GetVelocity().Size2D()),
				It->GetCharacterMovement() ? It->GetCharacterMovement()->MaxWalkSpeed : -1.0f,
				*GetNameSafe(Ctrl),
				(Ctrl && Ctrl->IsActorTickEnabled()) ? 1 : 0,
				It->IsBrainAwake() ? 1 : 0,
				Pending.X, Pending.Y, Pending.Z,
				It->IsMoveInputIgnored() ? 1 : 0,
				Capsule ? *Capsule->GetCollisionProfileName().ToString() : TEXT("none"),
				Capsule ? static_cast<int32>(Capsule->GetCollisionEnabled()) : -1,
				It->GetCharacterMovement() && It->GetCharacterMovement()->IsMovingOnGround() ? 1 : 0,
				// anim=<клип>/<скорость> и skel=1 только если скелетный меш реально есть:
				// это единственный способ из лога понять, что кабан не в заглушке.
				*It->GetCurrentAnimName(), It->GetCurrentAnimRate(),
				(It->GetBoarSkeletalMesh() && It->GetBoarSkeletalMesh()->IsVisible()) ? 1 : 0,
				DeathPhaseStr,
				It->IsHidden() ? 1 : 0,
				bBeltVisible ? 1 : 0,
				Belt ? Belt->GetHealthFraction() : -1.0f,
				It->GetAttackDamage(),
				It->IsEyeGlowVisible() ? 1 : 0);
			++Count;
		}
		UE_LOG(LogSaoBoarConsole, Display, TEXT("[SaoBoar.Status] count=%d"), Count);
	}

	void SaoBoarDead(const TArray<FString>& Args, UWorld* World)
	{
		World = World ? World : BoarConsoleWorld();
		if (!World)
		{
			UE_LOG(LogSaoBoarConsole, Display, TEXT("[SaoBoar.Dead] no-world"));
			return;
		}

		ASaoBoarCharacter* Boar = nullptr;
		if (Args.Num() > 0)
		{
			Boar = FindBoarByName(World, Args[0]);
		}
		if (!Boar)
		{
			if (APawn* Player = BoarConsolePlayerPawn(World))
			{
				Boar = FindNearestBoar(World, Player->GetActorLocation());
			}
		}
		if (!Boar)
		{
			UE_LOG(LogSaoBoarConsole, Display, TEXT("[SaoBoar.Dead] no-boar"));
			return;
		}

		if (UHealthComponent* Health = Boar->GetHealthComponent())
		{
			const float Before = Health->GetHealth();
			SaoDamage::ApplyToComponent(Health, Before + 1000.0f, nullptr, nullptr);
			UE_LOG(LogSaoBoarConsole, Display, TEXT("[SaoBoar.Dead] %s hp %.1f -> %.1f"),
				*Boar->GetName(), Before, Health->GetHealth());
		}
	}

	FAutoConsoleCommandWithWorldAndArgs GSaoBoarSpawnCommand(
		TEXT("SaoBoar.Spawn"),
		TEXT("Заспавнить кабана перед игроком: SaoBoar.Spawn [distanceCm]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoBoarSpawn));

	FAutoConsoleCommandWithWorldAndArgs GSaoBoarFreezeCommand(
		TEXT("SaoBoar.Freeze"),
		TEXT("Заморозить/разморозить движение кабана для тестов: SaoBoar.Freeze [name] [0|1]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoBoarFreeze));

	FAutoConsoleCommandWithWorldAndArgs GSaoBoarStatusCommand(
		TEXT("SaoBoar.Status"),
		TEXT("Список кабанов: HP, состояние, позиция"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoBoarStatus));

	FAutoConsoleCommandWithWorldAndArgs GSaoBoarEyeGlowCommand(
		TEXT("SaoBoar.EyeGlow"),
		TEXT("Зажечь/погасить красные глаза кабана: SaoBoar.EyeGlow <0|1> [name]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoBoarEyeGlow));

	FAutoConsoleCommandWithWorldAndArgs GSaoBoarDeadCommand(
		TEXT("SaoBoar.Dead"),
		TEXT("Убить кабана: SaoBoar.Dead [name] (без имени — ближайший)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoBoarDead));
}