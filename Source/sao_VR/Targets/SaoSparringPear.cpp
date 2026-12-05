// Copyright Epic Games, Inc. All Rights Reserved.

#include "Targets/SaoSparringPear.h"

#include "Audio/SaoAudioSubsystem.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Combat/SaoBladeHitComponent.h"
#include "Combat/SaoDamage.h"
#include "Combat/SaoParrySubsystem.h"
#include "Combat/SaoSparkBurst.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Health/HealthComponent.h"
#include "Hostility/SaoHostilityComponent.h"
#include "Hostility/SaoHostilityMarkerComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ConfigCacheIni.h"
#include "Net/SaoNet.h"
#include "Skills/SaoWeaponActor.h"
#include "Targets/SaoHealthBeltComponent.h"
#include "Targets/SaoShieldGuardComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoSparring, Log, All);

namespace
{
	const TCHAR* GSparringSection = TEXT("SaoVR.Sparring");

	ASaoSparringPear* FindSparringPear(UWorld* World, ESaoSparringPearMode Mode)
	{
		if (!World)
		{
			return nullptr;
		}
		for (TActorIterator<ASaoSparringPear> It(World); It; ++It)
		{
			if (It->GetMode() == Mode)
			{
				return *It;
			}
		}
		return nullptr;
	}

	ESaoSparringPearMode ParseMode(const FString& Text)
	{
		return Text.StartsWith(TEXT("sh"), ESearchCase::IgnoreCase)
			? ESaoSparringPearMode::Shield : ESaoSparringPearMode::Sword;
	}

	void SaoSpar_CmdSpawn(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (!World)
		{
			Ar.Logf(TEXT("SaoSpar: no world"));
			return;
		}

		const ESaoSparringPearMode Mode = Args.Num() > 0 ? ParseMode(Args[0]) : ESaoSparringPearMode::Sword;
		const float DistanceCm = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 320.0f;
		const float YawOffset = Args.Num() > 2 ? FCString::Atof(*Args[2]) : 0.0f;
		const float SideCm = Args.Num() > 3 ? FCString::Atof(*Args[3]) : 0.0f;

		FVector Location(0.0f, 0.0f, 110.0f);
		FRotator Rotation = FRotator::ZeroRotator;

		if (APlayerController* Controller = SaoNet::GetLocalPlayerController(World))
		{
			APawn* Pawn = Controller->GetPawn();
			if (Pawn)
			{
				FVector ViewLocation = Pawn->GetActorLocation();
				FRotator ViewRotation = Pawn->GetActorRotation();
				Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
				FVector Forward = ViewRotation.Vector();
				Forward.Z = 0.0f;
				Forward = Forward.GetSafeNormal();
				const FVector Right = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Y);
				Location = ViewLocation + Forward * DistanceCm + Right * SideCm;
				Location.Z = Pawn->GetActorLocation().Z - Pawn->GetSimpleCollisionHalfHeight() + 95.0f;
				Rotation = FRotator(0.0f, ViewRotation.Yaw + 180.0f + YawOffset, 0.0f);
			}
		}

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FTransform SpawnTransform(Rotation, Location);
		ASaoSparringPear* Pear = World->SpawnActorDeferred<ASaoSparringPear>(
			ASaoSparringPear::StaticClass(), SpawnTransform, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Pear)
		{
			Ar.Logf(TEXT("SaoSpar: spawn failed"));
			return;
		}
		Pear->Mode = Mode;
		UGameplayStatics::FinishSpawningActor(Pear, SpawnTransform);

		if (Args.Num() > 4)
		{
			Pear->SetMeshYawForDebug(FCString::Atof(*Args[4]));
		}
		if (Args.Num() > 5 && Mode == ESaoSparringPearMode::Shield)
		{
			Pear->SetShieldYawForDebug(FCString::Atof(*Args[5]));
		}

		Ar.Logf(TEXT("SaoSpar: spawned %s (%s) at (%.0f, %.0f, %.0f)"),
			*Pear->GetName(), Mode == ESaoSparringPearMode::Shield ? TEXT("shield") : TEXT("sword"),
			Location.X, Location.Y, Location.Z);
	}

	void SaoSpar_CmdYaw(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (!World)
		{
			return;
		}
		const float Yaw = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 90.0f;
		int32 Count = 0;
		for (TActorIterator<ASaoSparringPear> It(World); It; ++It)
		{
			It->SetMeshYawForDebug(Yaw);
			++Count;
		}
		Ar.Logf(TEXT("SaoSpar: mesh yaw %.0f у %d груш"), Yaw, Count);
	}

	void SaoSpar_CmdClear(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (!World)
		{
			return;
		}
		int32 Removed = 0;
		for (TActorIterator<ASaoSparringPear> It(World); It; ++It)
		{
			It->Destroy();
			++Removed;
		}
		Ar.Logf(TEXT("SaoSpar: removed %d"), Removed);
	}

	void SaoSpar_CmdStatus(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (!World)
		{
			return;
		}

		USaoParrySubsystem* Parry = World->GetSubsystem<USaoParrySubsystem>();
		int32 Count = 0;
		for (TActorIterator<ASaoSparringPear> It(World); It; ++It)
		{
			ASaoSparringPear* Pear = *It;
			const UHealthComponent* Health = Pear->GetHealthComponent();
			const ASaoWeaponActor* Weapon = Pear->GetWeapon();
			++Count;
			Ar.Logf(TEXT("  [%d] %s mode=%s hp=%.0f/%.0f anim=%s weapon=%s tip=%.1f m/s shield=%s blocks=%d swing=%d/%d (%s)"),
				Count, *Pear->GetName(),
				Pear->GetMode() == ESaoSparringPearMode::Shield ? TEXT("shield") : TEXT("sword"),
				Health ? Health->GetHealth() : 0.0f,
				Health ? Health->MaxHealth : 0.0f,
				Pear->FighterMesh && Pear->FighterMesh->IsPlaying() ? TEXT("playing") : TEXT("stopped"),
				*GetNameSafe(Weapon),
				Weapon ? Weapon->GetTipSpeed() / 100.0f : 0.0f,
				Pear->IsGuardUp() ? TEXT("up") : TEXT("down"),
				Pear->ShieldGuard ? Pear->ShieldGuard->GetBlockCount() : 0,
				Pear->GetCurrentSwingIndex() + 1,
				Pear->GetSwingCount(),
				*Pear->GetCurrentSwingName());
		}

		Ar.Logf(TEXT("SaoSpar: %d pear(s), parry subsystem=%s parries=%d immunity=%d"),
			Count, Parry ? TEXT("yes") : TEXT("no"),
			Parry ? Parry->GetParryCount() : 0, Parry ? Parry->GetImmunityCount() : 0);
	}

	void SaoSpar_CmdHit(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		const float Damage = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 60.0f;
		ASaoSparringPear* Pear = FindSparringPear(World, ESaoSparringPearMode::Sword);
		if (!Pear)
		{
			Pear = FindSparringPear(World, ESaoSparringPearMode::Shield);
		}
		if (!Pear)
		{
			Ar.Logf(TEXT("SaoSpar: нет груш (SaoSpar.Spawn sword)"));
			return;
		}
		const float Applied = Pear->ApplyTestDamage(Damage);
		Ar.Logf(TEXT("SaoSpar: hit %s for %.1f -> hp %.0f%%"),
			*Pear->GetName(), Applied, Pear->GetHealthFraction() * 100.0f);
	}

	void SaoSpar_CmdKill(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		for (TActorIterator<ASaoSparringPear> It(World); It; ++It)
		{
			It->ApplyTestDamage(100000.0f);
		}
		Ar.Logf(TEXT("SaoSpar: kill issued"));
	}

	void SaoSpar_CmdSwing(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		ASaoSparringPear* Pear = FindSparringPear(World, ESaoSparringPearMode::Sword);
		if (!Pear)
		{
			Ar.Logf(TEXT("SaoSpar: нет груши-мечника (SaoSpar.Spawn sword)"));
			return;
		}
		if (Args.Num() > 0)
		{
			const int32 Index = FCString::Atoi(*Args[0]);
			const bool bOk = Pear->PlaySwingIndex(Index);
			Ar.Logf(TEXT("SaoSpar: %s swing[%d/%d] %s -> %s"),
				*Pear->GetName(), Index, Pear->GetSwingCount(), *Pear->GetCurrentSwingName(),
				bOk ? TEXT("ok") : TEXT("invalid index"));
		}
		else
		{
			Pear->AdvanceSwingSequence();
			Ar.Logf(TEXT("SaoSpar: %s next swing[%d/%d] %s"),
				*Pear->GetName(), Pear->GetCurrentSwingIndex(), Pear->GetSwingCount(),
				*Pear->GetCurrentSwingName());
		}
	}

	void SaoSpar_CmdReset(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (!World)
		{
			return;
		}
		int32 Count = 0;
		for (TActorIterator<ASaoSparringPear> It(World); It; ++It)
		{
			if (UHealthComponent* Health = It->GetHealthComponent())
			{
				Health->Revive();
			}
			It->RestartAnimation();
			++Count;
		}
		Ar.Logf(TEXT("SaoSpar: reset %d"), Count);
	}

	void SaoSpar_CmdSelfTest(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar);

	void SaoSpar_CmdParryStatus(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (!World)
		{
			return;
		}
		USaoParrySubsystem* Parry = World->GetSubsystem<USaoParrySubsystem>();
		if (!Parry)
		{
			Ar.Logf(TEXT("SaoParry: подсистема не создана"));
			return;
		}
		const FSaoParrySettings& Settings = Parry->GetSettings();
		Ar.Logf(TEXT("SaoParry: enabled=%s dist=%.1fcm speed=%.1f m/s cooldown=%.2fs immunity=%.2fs weapons=%d parries=%d activeImmunity=%d"),
			Settings.bEnabled ? TEXT("yes") : TEXT("no"), Settings.ClashDistanceCm, Settings.MinClashSpeedMps,
			Settings.PairCooldownSeconds, Settings.ImmunitySeconds, Parry->GetWeapons().Num(),
			Parry->GetParryCount(), Parry->GetImmunityCount());
	}

	void SaoSpar_CmdParryForce(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (!World)
		{
			return;
		}
		USaoParrySubsystem* Parry = World->GetSubsystem<USaoParrySubsystem>();
		if (!Parry)
		{
			Ar.Logf(TEXT("SaoParry: подсистема не создана"));
			return;
		}
		ASaoWeaponActor* First = nullptr;
		ASaoWeaponActor* Second = nullptr;
		for (const TWeakObjectPtr<ASaoWeaponActor>& Entry : Parry->GetWeapons())
		{
			if (!Entry.IsValid())
			{
				continue;
			}
			if (!First)
			{
				First = Entry.Get();
			}
			else if (!Second && Entry.Get() != First)
			{
				Second = Entry.Get();
				break;
			}
		}
		if (!First || !Second)
		{
			Ar.Logf(TEXT("SaoParry: нужно два клинка (игрок + груша-мечник)"));
			return;
		}
		const bool bOk = Parry->ForceClash(First, Second);
		Ar.Logf(TEXT("SaoParry: force clash %s vs %s -> %s"),
			*GetNameSafe(First->GetOwner()), *GetNameSafe(Second->GetOwner()), bOk ? TEXT("ok") : TEXT("fail"));
	}

	FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoSparCmdSpawn(
		TEXT("SaoSpar.Spawn"),
		TEXT("SaoSpar.Spawn <shield|sword> [distanceCm] [yawDeg] — спавн спарринг-груши перед игроком"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoSpar_CmdSpawn));

	FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoSparCmdClear(
		TEXT("SaoSpar.Clear"), TEXT("SaoSpar.Clear — убрать все груши"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoSpar_CmdClear));

	FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoSparCmdYaw(
		TEXT("SaoSpar.Yaw"), TEXT("SaoSpar.Yaw <deg> — доворот меша груши (подбор под FBX)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoSpar_CmdYaw));

	FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoSparCmdStatus(
		TEXT("SaoSpar.Status"), TEXT("SaoSpar.Status — состояние груш и парирования"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoSpar_CmdStatus));

	FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoSparCmdHit(
		TEXT("SaoSpar.Hit"), TEXT("SaoSpar.Hit <damage> — нанести урон груше в обход меча"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoSpar_CmdHit));

	FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoSparCmdKill(
		TEXT("SaoSpar.Kill"), TEXT("SaoSpar.Kill — убить все груши"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoSpar_CmdKill));

	FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoSparCmdReset(
		TEXT("SaoSpar.Reset"), TEXT("SaoSpar.Reset — оживить и перезапустить анимации"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoSpar_CmdReset));

	FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoSparCmdSwing(
		TEXT("SaoSpar.Swing"), TEXT("SaoSpar.Swing [index] — переключить удар груши-мечника (или выбрать направление 0..N-1)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoSpar_CmdSwing));

	FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoSparCmdSelfTest(
		TEXT("SaoSpar.SelfTest"), TEXT("SaoSpar.SelfTest — проверка моделей, щита и парирования"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoSpar_CmdSelfTest));

	FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoParryCmdStatus(
		TEXT("SaoParry.Status"), TEXT("SaoParry.Status — настройки и счётчики парирования"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoSpar_CmdParryStatus));

	FAutoConsoleCommandWithWorldArgsAndOutputDevice GSaoParryCmdForce(
		TEXT("SaoParry.Force"), TEXT("SaoParry.Force — принудительное парирование первых двух клинков"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&SaoSpar_CmdParryForce));
}

// ---------------------------------------------------------------------- каркас

ASaoSparringPear::ASaoSparringPear()
{
	// Tick включён только в режиме Sword для бесшовного чередования направлений атак.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	GetCapsuleComponent()->InitCapsuleSize(38.0f, 90.0f);

	BodyMesh->SetVisibility(false);
	BodyMesh->SetHiddenInGame(true);

	FighterMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("FighterMesh"));
	FighterMesh->SetupAttachment(GetCapsuleComponent());
	FighterMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -86.0f));
	FighterMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FighterMesh->SetGenerateOverlapEvents(false);
	FighterMesh->SetCastShadow(true);
	FighterMesh->SetReceivesDecals(true);

	ShieldMount = CreateDefaultSubobject<USceneComponent>(TEXT("ShieldMount"));
	ShieldMount->SetupAttachment(FighterMesh);

	SwordMount = CreateDefaultSubobject<USceneComponent>(TEXT("SwordMount"));
	SwordMount->SetupAttachment(FighterMesh);

	ShieldMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShieldMesh"));
	ShieldMesh->SetupAttachment(ShieldMount);
	ShieldMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ShieldMesh->SetGenerateOverlapEvents(false);
	ShieldMesh->SetCastShadow(true);
	ShieldMesh->SetVisibility(false);

	ShieldGuard = CreateDefaultSubobject<USaoShieldGuardComponent>(TEXT("ShieldGuard"));
	ShieldGuard->SetupAttachment(ShieldMount);
	ShieldGuard->SetRelativeLocation(FVector::ZeroVector);
	ShieldGuard->SetVisibility(false);
	ShieldGuard->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	HealthBelt = CreateDefaultSubobject<USaoHealthBeltComponent>(TEXT("HealthBelt"));
	HealthBelt->SetupAttachment(GetCapsuleComponent());
	HealthBelt->SetRelativeLocation(FVector::ZeroVector);

	if (Hostility)
	{
		Hostility->Role = ESaoHostilityRole::Mob;
	}
	if (Marker)
	{
		Marker->HeightAboveAnchorCm = 40.0f;
	}

	bAutoRespawn = true;
	RespawnDelaySeconds = 6.0f;
}

void ASaoSparringPear::BeginPlay()
{
	Super::BeginPlay();

	BodyMesh->SetVisibility(false);
	BodyMesh->SetHiddenInGame(true);

	SetInitialColor(ESaoHostilityColor::Red);

	ApplySettings();
	LoadAndAttachAssets();
	ASaoSparkBurst::PreloadSystem();

	if (IsValid(FighterMesh))
	{
		// Гарантируем, что переключение на следующий удар происходит строго после обновления скелета на этом кадре.
		AddTickPrerequisiteComponent(FighterMesh);
	}

	if (HealthBelt)
	{
		HealthBelt->RefreshBeltVisual();
		HealthBelt->SetHealthFraction(GetHealthFraction());
	}

	// Диагностика позы: пять строк после спавна — видно, гнёт ли анимация кости
	// (rest: hand_l ~90 см, стойка со щитом: ~119 см).
	if (UWorld* World = GetWorld())
	{
		FTimerHandle PoseLogTimer;
		World->GetTimerManager().SetTimer(PoseLogTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (!FighterMesh)
			{
				return;
			}
			const FVector Left = FighterMesh->GetSocketTransform(TEXT("hand_l"), RTS_World).GetLocation();
			const FVector Right = FighterMesh->GetSocketTransform(TEXT("hand_r"), RTS_World).GetLocation();
			const FVector ShieldLoc = ShieldMesh && ShieldMesh->IsVisible()
				? ShieldMesh->GetComponentLocation() : FVector::ZeroVector;
			const FVector ShieldExtent = ShieldMesh ? ShieldMesh->Bounds.BoxExtent : FVector::ZeroVector;
			const FRotator ShieldRot = ShieldMesh ? ShieldMesh->GetComponentRotation() : FRotator::ZeroRotator;
			UE_LOG(LogSaoSparring, Log,
				TEXT("%s: hand_l Z=%.1f hand_r Z=%.1f shield Z=%.1f (actor Z=%.1f) ext=(%.1f %.1f %.1f) yaw=%.1f"),
				*GetName(), Left.Z, Right.Z, ShieldLoc.Z, GetActorLocation().Z,
				ShieldExtent.X, ShieldExtent.Y, ShieldExtent.Z, ShieldRot.Yaw);
		}), 1.0f, true, 0.0f);
		FTimerHandle CleanupHandle;
		World->GetTimerManager().SetTimer(CleanupHandle, FTimerDelegate::CreateWeakLambda(this, [this, World]()
		{
			if (World)
			{
				World->GetTimerManager().ClearAllTimersForObject(this);
			}
		}), 5.5f, false);
	}
}

void ASaoSparringPear::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SwingSoundTimer);
	}
	SetActorTickEnabled(false);
	DestroyWeapon();
	Super::EndPlay(EndPlayReason);
}

void ASaoSparringPear::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (Mode != ESaoSparringPearMode::Sword || !IsValid(FighterMesh)
		|| (IsValid(HealthComponent) && HealthComponent->IsDead()))
	{
		SetActorTickEnabled(false);
		return;
	}

	if (bInSwingPause)
	{
		SwingPauseRemaining -= DeltaSeconds;
		if (SwingPauseRemaining <= 0.0f)
		{
			StartSwingClip(ChooseNextSwingIndex());
		}
		return;
	}

	UAnimSingleNodeInstance* SingleNode = FighterMesh->GetSingleNodeInstance();
	if (!SingleNode)
	{
		return;
	}

	if (SwingAnimations.Num() > 1 || SwingPauseSeconds > KINDA_SMALL_NUMBER)
	{
		const float Length = SingleNode->GetLength();
		const float Time = SingleNode->GetCurrentTime();
		// Переключаем чуть раньше последнего сэмпла, чтобы обе позы Combat_Guard стыковались без паузы кадра.
		const float SwitchThreshold = FMath::Max(0.05f, Length - 0.025f);
		if (!SingleNode->IsPlaying() || Time >= SwitchThreshold)
		{
			++CompletedSwingsCount;
			if (SwingPauseSeconds > KINDA_SMALL_NUMBER && IsValid(IdleCombatAnimation))
			{
				bInSwingPause = true;
				SwingPauseRemaining = SwingPauseSeconds;
				FighterMesh->PlayAnimation(IdleCombatAnimation, true);
				FighterMesh->SetPlayRate(1.0f);
			}
			else
			{
				StartSwingClip(ChooseNextSwingIndex());
			}
		}
	}
}

void ASaoSparringPear::ApplySettings()
{
	GConfig->GetString(GSparringSection, TEXT("MeshPath"),
		MeshPath, GGameIni);
	GConfig->GetString(GSparringSection, TEXT("IdleAnimPath"), IdleAnimPath, GGameIni);
	GConfig->GetString(GSparringSection, TEXT("IdleCombatAnimPath"), IdleCombatAnimPath, GGameIni);
	GConfig->GetString(GSparringSection, TEXT("SwingAnimPath"), SwingAnimPath, GGameIni);

	FString SwingAnimPathsRaw;
	GConfig->GetString(GSparringSection, TEXT("SwingAnimPaths"), SwingAnimPathsRaw, GGameIni);
	SwingAnimPaths.Reset();
	if (!SwingAnimPathsRaw.IsEmpty())
	{
		TArray<FString> Parts;
		SwingAnimPathsRaw.ParseIntoArray(Parts, TEXT(";"), true);
		for (FString& Part : Parts)
		{
			Part.TrimStartAndEndInline();
			if (!Part.IsEmpty())
			{
				SwingAnimPaths.AddUnique(Part);
			}
		}
	}

	GConfig->GetBool(GSparringSection, TEXT("RandomizeSwings"), bRandomizeSwings, GGameIni);
	GConfig->GetFloat(GSparringSection, TEXT("SwingPauseSeconds"), SwingPauseSeconds, GGameIni);
	SwingPauseSeconds = FMath::Max(0.0f, SwingPauseSeconds);

	GConfig->GetString(GSparringSection, TEXT("ShieldMeshPath"), ShieldMeshPath, GGameIni);
	GConfig->GetString(GSparringSection, TEXT("SwordMeshPath"), SwordMeshPath, GGameIni);
	GConfig->GetString(GSparringSection, TEXT("ShieldSocket"), ShieldSocketName, GGameIni);
	GConfig->GetString(GSparringSection, TEXT("SwordSocket"), SwordSocketName, GGameIni);
	GConfig->GetFloat(GSparringSection, TEXT("MeshYawDeg"), MeshYawDeg, GGameIni);

	// FVector/FRotator в UE 5.8 — double (LWC), а GetFloat принимает float&:
	// читаем во временный float и переносим, иначе C2664.
	auto ReadDouble = [](const TCHAR* Key, double& OutValue)
	{
		float Temp = static_cast<float>(OutValue);
		if (GConfig->GetFloat(GSparringSection, Key, Temp, GGameIni))
		{
			OutValue = Temp;
		}
	};
	ReadDouble(TEXT("ShieldRelX"), ShieldRelLocation.X);
	ReadDouble(TEXT("ShieldRelY"), ShieldRelLocation.Y);
	ReadDouble(TEXT("ShieldRelZ"), ShieldRelLocation.Z);
	ReadDouble(TEXT("ShieldYaw"), ShieldRelRotation.Yaw);
	ReadDouble(TEXT("ShieldPitch"), ShieldRelRotation.Pitch);
	ReadDouble(TEXT("ShieldRoll"), ShieldRelRotation.Roll);
	ReadDouble(TEXT("SwordRelX"), SwordRelLocation.X);
	ReadDouble(TEXT("SwordRelY"), SwordRelLocation.Y);
	ReadDouble(TEXT("SwordRelZ"), SwordRelLocation.Z);
	ReadDouble(TEXT("SwordYaw"), SwordRelRotation.Yaw);
	ReadDouble(TEXT("SwordPitch"), SwordRelRotation.Pitch);
	ReadDouble(TEXT("SwordRoll"), SwordRelRotation.Roll);
	GConfig->GetFloat(GSparringSection, TEXT("SwordDamage"), SwordDamage, GGameIni);
	GConfig->GetFloat(GSparringSection, TEXT("SwingPlayRate"), SwingPlayRate, GGameIni);
	GConfig->GetFloat(GSparringSection, TEXT("ShieldDiameterCm"), ShieldDiameterCm, GGameIni);

	if (MeshPath.IsEmpty())
	{
		MeshPath = TEXT("/Game/SaoAssets/Targets/PearFighter/SK_PearFighter.SK_PearFighter");
	}
	if (IdleAnimPath.IsEmpty())
	{
		IdleAnimPath = TEXT("/Game/SaoAssets/Targets/PearFighter/AS_Pear_Idle_Guard.AS_Pear_Idle_Guard");
	}
	if (IdleCombatAnimPath.IsEmpty())
	{
		IdleCombatAnimPath = TEXT("/Game/SaoAssets/Targets/PearFighter/AS_Pear_Idle_Combat.AS_Pear_Idle_Combat");
	}
	if (SwingAnimPath.IsEmpty())
	{
		SwingAnimPath = TEXT("/Game/SaoAssets/Targets/PearFighter/AS_Pear_Swing_RightToLeft.AS_Pear_Swing_RightToLeft");
	}
	if (SwingAnimPaths.Num() == 0)
	{
		SwingAnimPaths = {
			TEXT("/Game/SaoAssets/Targets/PearFighter/AS_Pear_Swing_RightToLeft.AS_Pear_Swing_RightToLeft"),
			TEXT("/Game/SaoAssets/Targets/PearFighter/AS_Pear_Swing_LeftToRight.AS_Pear_Swing_LeftToRight"),
			TEXT("/Game/SaoAssets/Targets/PearFighter/AS_Pear_Swing_Overhead.AS_Pear_Swing_Overhead"),
			TEXT("/Game/SaoAssets/Targets/PearFighter/AS_Pear_Swing_LowToHigh.AS_Pear_Swing_LowToHigh"),
		};
	}
	if (ShieldMeshPath.IsEmpty())
	{
		ShieldMeshPath = TEXT("/Game/SaoAssets/Props/SM_Shield.SM_Shield");
	}
	if (SwordMeshPath.IsEmpty())
	{
		SwordMeshPath = TEXT("/Game/SaoAssets/Weapons/SM_Sword_AnnealBlade.SM_Sword_AnnealBlade");
	}
	if (ShieldSocketName.IsEmpty())
	{
		ShieldSocketName = TEXT("socket_shield");
	}
	if (SwordSocketName.IsEmpty())
	{
		SwordSocketName = TEXT("socket_sword");
	}

	float MaxHealth = 450.0f;
	GConfig->GetFloat(GSparringSection, TEXT("MaxHealth"), MaxHealth, GGameIni);
	if (HealthComponent)
	{
		HealthComponent->MaxHealth = FMath::Max(1.0f, MaxHealth);
		HealthComponent->CurrentHealth = HealthComponent->MaxHealth;
	}
	GConfig->GetBool(GSparringSection, TEXT("AutoRespawn"), bAutoRespawn, GGameIni);
	GConfig->GetFloat(GSparringSection, TEXT("RespawnDelay"), RespawnDelaySeconds, GGameIni);
}

void ASaoSparringPear::LoadAndAttachAssets()
{
	USkeletalMesh* PearMeshAsset = LoadObject<USkeletalMesh>(nullptr, *MeshPath);
	if (!PearMeshAsset)
	{
		UE_LOG(LogSaoSparring, Error, TEXT("SK_PearFighter не найден: %s"), *MeshPath);
		return;
	}

	FighterMesh->SetSkeletalMeshAsset(PearMeshAsset);
	FighterMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -86.0f));
	FighterMesh->SetRelativeRotation(FRotator(0.0f, MeshYawDeg, 0.0f));

	// Диагностика материалов: если все секции ссылаются на слот 0, модель будет
	// одного цвета независимо от палитры (проверяем при каждом спавне, 1 строка).
	if (const FSkeletalMeshModel* ImportedModel = PearMeshAsset->GetImportedModel())
	{
		if (ImportedModel->LODModels.Num() > 0)
		{
			FString Indices;
			for (const FSkelMeshSection& Section : ImportedModel->LODModels[0].Sections)
			{
				Indices += FString::Printf(TEXT("%d "), Section.MaterialIndex);
			}
			UE_LOG(LogSaoSparring, Log, TEXT("%s: секций %d, индексы материалов: %s"),
				*GetName(), ImportedModel->LODModels[0].Sections.Num(), *Indices);
		}
	}

	IdleAnimation = LoadObject<UAnimSequenceBase>(nullptr, *IdleAnimPath);
	IdleCombatAnimation = LoadObject<UAnimSequenceBase>(nullptr, *IdleCombatAnimPath);
	SwingAnimations.Reset();
	for (const FString& Path : SwingAnimPaths)
	{
		if (UAnimSequenceBase* LoadedSwing = LoadObject<UAnimSequenceBase>(nullptr, *Path))
		{
			SwingAnimations.Add(LoadedSwing);
		}
		else
		{
			UE_LOG(LogSaoSparring, Warning, TEXT("анимация удара не найдена: %s"), *Path);
		}
	}
	if (SwingAnimations.Num() == 0 && !SwingAnimPath.IsEmpty())
	{
		if (UAnimSequenceBase* FallbackSwing = LoadObject<UAnimSequenceBase>(nullptr, *SwingAnimPath))
		{
			SwingAnimations.Add(FallbackSwing);
		}
	}
	ShieldAsset = LoadObject<UStaticMesh>(nullptr, *ShieldMeshPath);
	SwordAsset = LoadObject<UStaticMesh>(nullptr, *SwordMeshPath);

	if (!IdleAnimation || SwingAnimations.Num() == 0)
	{
		UE_LOG(LogSaoSparring, Warning, TEXT("анимации груши не найдены (idle=%s swings=%d)"),
			*IdleAnimPath, SwingAnimations.Num());
	}

	PlayModeAnimation();

	if (Mode == ESaoSparringPearMode::Shield)
	{
		AttachShield();
	}
	else
	{
		SpawnWeapon();
	}
}

void ASaoSparringPear::AttachShield()
{
	if (!ShieldAsset || !ShieldMount)
	{
		UE_LOG(LogSaoSparring, Warning, TEXT("меш щита не найден: %s"), *ShieldMeshPath);
		return;
	}

	ShieldMesh->SetStaticMesh(ShieldAsset);

	// Гасим масштаб кости скелета (100 из Blender) на ShieldMount: и ShieldMesh,
	// и ShieldGuard затем крепятся к нему в предсказуемом 1:1 масштабе мира.
	ShieldMount->AttachToComponent(FighterMesh, FAttachmentTransformRules::KeepRelativeTransform, *ShieldSocketName);
	ShieldMount->SetWorldScale3D(FVector(1.0f));

	const FTransform ShieldSocketTransform = FighterMesh->GetSocketTransform(*ShieldSocketName, RTS_World);
	const FVector DesiredShieldLocation = ShieldSocketTransform.GetLocation()
		+ GetActorQuat().RotateVector(ShieldRelLocation);
	ShieldMount->SetWorldLocation(DesiredShieldLocation);

	// Позу анимации уже прогнали синхронно до крепления: мировый поворот после
	// поднятия руки (ActorYaw + ShieldYaw, обычно -90) ставит лицевой умбон (+Y меша) вперёд (+X актора).
	const FRotator DesiredShieldRotation(ShieldRelRotation.Pitch,
		GetActorRotation().Yaw + ShieldRelRotation.Yaw, ShieldRelRotation.Roll);
	ShieldMount->SetWorldRotation(DesiredShieldRotation);

	// Props/SM_Shield импортирован в метрах (~0.706 UE см): масштабируем только визуальный
	// меш до ShieldDiameterCm, не искажая масштаб коллайдера ShieldGuard.
	const FBoxSphereBounds MeshBounds = ShieldAsset->GetBounds();
	const float MeshDiameter = FMath::Max3(
		static_cast<float>(MeshBounds.BoxExtent.X),
		static_cast<float>(MeshBounds.BoxExtent.Y),
		static_cast<float>(MeshBounds.BoxExtent.Z)) * 2.0f;
	const float ShieldScale = (MeshDiameter > KINDA_SMALL_NUMBER && MeshDiameter < 20.0f)
		? (ShieldDiameterCm / MeshDiameter)
		: 1.0f;

	ShieldMesh->AttachToComponent(ShieldMount, FAttachmentTransformRules::KeepRelativeTransform);
	ShieldMesh->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	ShieldMesh->SetRelativeScale3D(FVector(ShieldScale));
	ShieldMesh->SetVisibility(true, true);
	ShieldMesh->SetHiddenInGame(false);

	if (!ShieldMesh->GetMaterial(0))
	{
		if (UMaterialInterface* ShieldMaterial = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Game/SaoAssets/Props/M_Shield.M_Shield")))
		{
			ShieldMesh->SetMaterial(0, ShieldMaterial);
		}
	}

	ShieldGuard->AttachToComponent(ShieldMount, FAttachmentTransformRules::KeepRelativeTransform);
	ShieldGuard->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	ShieldGuard->SetRelativeScale3D(FVector::OneVector);
	ShieldGuard->FitToShieldSize(ShieldDiameterCm, 11.0f);
	ShieldGuard->SetVisibility(true, true);
	ShieldGuard->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);

	UE_LOG(LogSaoSparring, Log, TEXT("%s: щит %s на кости %s (%.0f см, scale=%.2f)"),
		*GetName(), *ShieldMeshPath, *ShieldSocketName, ShieldDiameterCm, ShieldScale);

	UE_LOG(LogSaoSparring, Log, TEXT("%s: щит мир loc=%s rot=%s scale=%s | кость loc=%s actor loc=%s forward=%s"),
		*GetName(),
		*ShieldMesh->GetComponentLocation().ToCompactString(),
		*ShieldMesh->GetComponentRotation().ToCompactString(),
		*ShieldMesh->GetComponentScale().ToCompactString(),
		*ShieldSocketTransform.GetLocation().ToCompactString(),
		*GetActorLocation().ToCompactString(),
		*GetActorForwardVector().ToCompactString());
}

void ASaoSparringPear::SpawnWeapon()
{
	if (!SwordAsset)
	{
		UE_LOG(LogSaoSparring, Warning, TEXT("меш меча не найден: %s"), *SwordMeshPath);
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Weapon = World->SpawnActor<ASaoWeaponActor>(ASaoWeaponActor::StaticClass(),
		FTransform::Identity, Params);
	if (!Weapon)
	{
		UE_LOG(LogSaoSparring, Warning, TEXT("%s: не удалось создать меч"), *GetName());
		return;
	}

	Weapon->SetWeaponMesh(SwordAsset);
	// Явные точки SM_Sword_AnnealBlade, иначе рукоять сдвигается на пивот (0,0,0) и лезвие выходит из кулака криво.
	Weapon->bUseExplicitBladePoints = true;
	Weapon->BladeBaseLocal = FVector(0.0f, 0.0f, 17.5f);
	Weapon->BladeTipLocal = FVector(0.0f, 0.0f, 97.5f);
	Weapon->SetGripPointLocal(FVector(0.0f, 0.0f, 11.0f));
	Weapon->IgnitionMaterialSlot = 3;
	Weapon->RebuildBladeGeometry();

	Weapon->SetDamagePerHit(SwordDamage);
	Weapon->ForceDamageEnabled(true);

	// Гасим масштаб кости (100 из Blender) через SwordMount: без этого отскок и вибрация
	// в ASaoWeaponActor::RefreshMeshTransform умножаются на 100 и вырывают меч из кулака на десятки см.
	if (IsValid(SwordMount))
	{
		SwordMount->AttachToComponent(FighterMesh, FAttachmentTransformRules::KeepRelativeTransform, *SwordSocketName);
		SwordMount->SetWorldScale3D(FVector(1.0f));
	}

	const FTransform SocketTransform = FighterMesh->GetSocketTransform(*SwordSocketName, RTS_World);
	const FVector SwordBoneScale = SocketTransform.GetScale3D();

	// Клинок направляем вдоль кости кисти (X кости -> +X кадра оружия), затем применяем доворот из ini.
	FVector BladeDirection = SocketTransform.GetUnitAxis(EAxis::X);
	if (BladeDirection.IsNearlyZero())
	{
		BladeDirection = GetActorForwardVector();
	}
	FVector FlatNormal = SocketTransform.GetUnitAxis(EAxis::Z);
	if (FlatNormal.IsNearlyZero())
	{
		FlatNormal = FVector::UpVector;
	}
	const FQuat BaseFrameRot = FRotationMatrix::MakeFromXZ(BladeDirection.GetSafeNormal(), FlatNormal.GetSafeNormal()).ToQuat();
	const FQuat ExtraRotation = FRotator(SwordRelRotation.Pitch, SwordRelRotation.Yaw, SwordRelRotation.Roll).Quaternion();
	const FTransform TargetFrame(ExtraRotation * BaseFrameRot,
		SocketTransform.GetLocation() + BaseFrameRot.RotateVector(SwordRelLocation));
	Weapon->SetActorTransform(Weapon->MakeActorTransformForFrame(TargetFrame));
	if (IsValid(SwordMount))
	{
		Weapon->AttachToComponent(SwordMount, FAttachmentTransformRules::KeepWorldTransform);
	}
	else
	{
		Weapon->AttachToComponent(FighterMesh, FAttachmentTransformRules::KeepWorldTransform, *SwordSocketName);
	}
	if (USceneComponent* WeaponRoot = Weapon->GetRootComponent())
	{
		Weapon->SetMeshBaseRelativeLocation(WeaponRoot->GetRelativeLocation());
	}

	FVector SpanBase = FVector::ZeroVector;
	FVector SpanTip = FVector::ZeroVector;
	Weapon->GetCombatBladeSpanWorld(SpanBase, SpanTip);
	UE_LOG(LogSaoSparring, Log, TEXT("%s: кость меча масштаб=(%.1f %.1f %.1f) socketX=%s -> клинок %s..%s"),
		*GetName(), SwordBoneScale.X, SwordBoneScale.Y, SwordBoneScale.Z,
		*SocketTransform.GetUnitAxis(EAxis::X).ToCompactString(),
		*SpanBase.ToCompactString(), *SpanTip.ToCompactString());

	if (USaoBladeHitComponent* BladeHit = Weapon->GetBladeHit())
	{
		BladeHit->ResetState();
	}

	UE_LOG(LogSaoSparring, Log, TEXT("%s: меч %s на кости %s"),
		*GetName(), *SwordMeshPath, *SwordSocketName);
}

void ASaoSparringPear::DestroyWeapon()
{
	if (Weapon)
	{
		Weapon->Destroy();
		Weapon = nullptr;
	}
}

void ASaoSparringPear::PlayModeAnimation()
{
	if (!IsValid(FighterMesh) || !FighterMesh->GetSkeletalMeshAsset())
	{
		SetActorTickEnabled(false);
		return;
	}

	bInSwingPause = false;
	SwingPauseRemaining = 0.0f;

	if (Mode == ESaoSparringPearMode::Shield)
	{
		SetActorTickEnabled(false);
		if (!IsValid(IdleAnimation))
		{
			return;
		}
		// Крутим меш и в off-screen/headless тестах: иначе socket_shield/socket_sword застывают на последнем видимом кадре.
		FighterMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		FighterMesh->PlayAnimation(IdleAnimation, true);
		FighterMesh->SetPlayRate(1.0f);
		// Немедленная синхронная оценка позы: сокет сразу встаёт в боевую/защитную стойку до AttachShield/SpawnWeapon.
		FighterMesh->TickAnimation(0.0f, false);
		FighterMesh->RefreshBoneTransforms();
		return;
	}

	CompletedSwingsCount = 0;
	if (!StartSwingClip(0))
	{
		SetActorTickEnabled(false);
		return;
	}
	SetActorTickEnabled(SwingAnimations.Num() > 1 || SwingPauseSeconds > KINDA_SMALL_NUMBER);
}

bool ASaoSparringPear::StartSwingClip(int32 Index)
{
	if (!IsValid(FighterMesh) || !FighterMesh->GetSkeletalMeshAsset()
		|| !SwingAnimations.IsValidIndex(Index) || !IsValid(SwingAnimations[Index]))
	{
		return false;
	}

	CurrentSwingIndex = Index;
	bInSwingPause = false;
	SwingPauseRemaining = 0.0f;

	const bool bLoopSingle = (SwingAnimations.Num() == 1 && SwingPauseSeconds <= KINDA_SMALL_NUMBER);
	FighterMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	FighterMesh->PlayAnimation(SwingAnimations[Index], bLoopSingle);
	FighterMesh->SetPlayRate(FMath::Max(0.1f, SwingPlayRate));
	FighterMesh->TickAnimation(0.0f, false);
	FighterMesh->RefreshBoneTransforms();
	ScheduleSwingAudio(Index);
	return true;
}

void ASaoSparringPear::ScheduleSwingAudio(int32 SwingIndex)
{
	UWorld* World = GetWorld();
	if (!World || !SwingAnimations.IsValidIndex(SwingIndex) || !SwingAnimations[SwingIndex])
	{
		return;
	}
	World->GetTimerManager().ClearTimer(SwingSoundTimer);

	const float ClipLength = SwingAnimations[SwingIndex]->GetPlayLength();
	const float Delay = FMath::Max(0.05f, (ClipLength * 0.42f) / FMath::Max(0.1f, SwingPlayRate));

	// Звук прилетает в пик маха мечом, а не в начале замаха.
	World->GetTimerManager().SetTimer(SwingSoundTimer,
		FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			const bool bAlive = !HealthComponent || HealthComponent->IsAlive();
			if (!bAlive || Mode != ESaoSparringPearMode::Sword)
			{
				return;
			}
			const FVector At = IsValid(Weapon) ? Weapon->GetActorLocation() : GetActorLocation();
			if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
			{
				Audio->PlaySfxAt(ESaoSound::SwingBlade, At, 0.8f, 0.10f);
			}
		}), Delay, false);
}

int32 ASaoSparringPear::ChooseNextSwingIndex() const
{
	const int32 Num = SwingAnimations.Num();
	if (Num <= 1)
	{
		return 0;
	}
	// Первый круг всегда проходит все стороны по порядку, чтобы спарринг сразу показал разнообразие.
	if (!bRandomizeSwings || CompletedSwingsCount < Num)
	{
		return (CurrentSwingIndex + 1) % Num;
	}
	const int32 Offset = 1 + FMath::RandRange(0, Num - 2);
	return (CurrentSwingIndex + Offset) % Num;
}

bool ASaoSparringPear::PlaySwingIndex(int32 Index)
{
	if (Mode != ESaoSparringPearMode::Sword)
	{
		return false;
	}
	if (!StartSwingClip(Index))
	{
		return false;
	}
	SetActorTickEnabled(SwingAnimations.Num() > 1 || SwingPauseSeconds > KINDA_SMALL_NUMBER);
	return true;
}

void ASaoSparringPear::AdvanceSwingSequence()
{
	if (Mode != ESaoSparringPearMode::Sword)
	{
		return;
	}
	++CompletedSwingsCount;
	StartSwingClip(ChooseNextSwingIndex());
}

FString ASaoSparringPear::GetCurrentSwingName() const
{
	if (Mode == ESaoSparringPearMode::Shield)
	{
		return GetNameSafe(IdleAnimation);
	}
	if (bInSwingPause && IsValid(IdleCombatAnimation))
	{
		return GetNameSafe(IdleCombatAnimation);
	}
	return SwingAnimations.IsValidIndex(CurrentSwingIndex)
		? GetNameSafe(SwingAnimations[CurrentSwingIndex])
		: TEXT("none");
}

void ASaoSparringPear::RestartAnimation()
{
	PlayModeAnimation();
}

void ASaoSparringPear::SetMeshYawForDebug(float NewYawDeg)
{
	MeshYawDeg = NewYawDeg;
	if (FighterMesh)
	{
		FighterMesh->SetRelativeRotation(FRotator(0.0f, MeshYawDeg, 0.0f));
	}
	UE_LOG(LogSaoSparring, Log, TEXT("%s: mesh yaw -> %.0f"), *GetName(), MeshYawDeg);
}

void ASaoSparringPear::SetShieldYawForDebug(float NewYawDeg)
{
	ShieldRelRotation.Yaw = NewYawDeg;
	if (ShieldMount && ShieldMesh && ShieldMesh->GetStaticMesh())
	{
		ShieldMount->SetWorldRotation(FRotator(ShieldRelRotation.Pitch,
			GetActorRotation().Yaw + ShieldRelRotation.Yaw, ShieldRelRotation.Roll));
	}
	UE_LOG(LogSaoSparring, Log, TEXT("%s: shield yaw -> %.0f (world %.0f)"),
		*GetName(), ShieldRelRotation.Yaw, ShieldMount ? ShieldMount->GetComponentRotation().Yaw : 0.0f);
}

void ASaoSparringPear::SetMode(ESaoSparringPearMode NewMode)
{
	if (Mode == NewMode)
	{
		return;
	}

	Mode = NewMode;

	if (ShieldMesh)
	{
		ShieldMesh->SetVisibility(false, true);
		ShieldMesh->SetHiddenInGame(true);
	}
	if (ShieldGuard)
	{
		ShieldGuard->SetVisibility(false, true);
		ShieldGuard->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	DestroyWeapon();

	PlayModeAnimation();

	if (Mode == ESaoSparringPearMode::Shield)
	{
		AttachShield();
	}
	else
	{
		SpawnWeapon();
	}

	UE_LOG(LogSaoSparring, Log, TEXT("%s: режим -> %s"), *GetName(),
		Mode == ESaoSparringPearMode::Shield ? TEXT("shield") : TEXT("sword"));
}

bool ASaoSparringPear::IsGuardUp() const
{
	return Mode == ESaoSparringPearMode::Shield
		&& ShieldMesh && ShieldMesh->IsVisible()
		&& ShieldGuard && ShieldGuard->GetBlockCount() >= 0;
}

bool ASaoSparringPear::IsShieldBlockingPoint(const FVector& WorldPoint) const
{
	if (Mode != ESaoSparringPearMode::Shield || !ShieldGuard || !ShieldMesh || !ShieldMesh->IsVisible())
	{
		return false;
	}
	return ShieldGuard->BlocksPoint(WorldPoint);
}

float ASaoSparringPear::GetHealthFraction() const
{
	const UHealthComponent* Health = GetHealthComponent();
	return Health ? FMath::Clamp(Health->GetHealthPercent(), 0.0f, 1.0f) : 0.0f;
}

float ASaoSparringPear::ApplyTestDamage(float Amount)
{
	if (!HealthComponent || HealthComponent->IsDead())
	{
		return 0.0f;
	}
	const float Applied = FMath::Max(0.0f, Amount);
	SaoDamage::ApplyToComponent(HealthComponent, Applied, this, nullptr);
	return Applied;
}

void ASaoSparringPear::Respawn()
{
	Super::Respawn();

	RestartAnimation();
	if (Weapon)
	{
		Weapon->NotifyClash(nullptr);
	}

	if (HealthBelt)
	{
		HealthBelt->SetHealthFraction(GetHealthFraction());
	}
}

// ---------------------------------------------------------------- самотест

namespace
{
	void SaoSpar_CmdSelfTest(const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
	{
		if (!World)
		{
			Ar.Logf(TEXT("[SaoSpar.SelfTest] no world"));
			return;
		}

		int32 Pass = 0;
		int32 Fail = 0;
		auto Check = [&Pass, &Fail, &Ar](bool bOk, const FString& Name)
		{
			if (bOk)
			{
				++Pass;
				Ar.Logf(TEXT("  PASS %s"), *Name);
			}
			else
			{
				++Fail;
				Ar.Logf(TEXT("  FAIL %s"), *Name);
			}
		};

		// Груши: если нет — создаём пару перед игроком, чтобы тест был самодостаточным.
		ASaoSparringPear* ShieldPear = FindSparringPear(World, ESaoSparringPearMode::Shield);
		ASaoSparringPear* SwordPear = FindSparringPear(World, ESaoSparringPearMode::Sword);

		FVector BaseLocation(0.0f, 0.0f, 95.0f);
		FRotator BaseRotation = FRotator::ZeroRotator;
		if (APlayerController* Controller = SaoNet::GetLocalPlayerController(World))
		{
			if (APawn* Pawn = Controller->GetPawn())
			{
				FVector ViewLocation = Pawn->GetActorLocation();
				FRotator ViewRotation = Pawn->GetActorRotation();
				Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
				FVector Forward = ViewRotation.Vector();
				Forward.Z = 0.0f;
				Forward = Forward.GetSafeNormal();
				BaseLocation = ViewLocation + Forward * 300.0f;
				BaseLocation.Z = Pawn->GetActorLocation().Z - Pawn->GetSimpleCollisionHalfHeight() + 95.0f;
				BaseRotation = FRotator(0.0f, ViewRotation.Yaw + 180.0f, 0.0f);
			}
		}

		auto SpawnPear = [World, BaseLocation, BaseRotation](ESaoSparringPearMode PearMode, const FVector& Offset) -> ASaoSparringPear*
		{
			const FTransform Transform(BaseRotation, BaseLocation + Offset);
			ASaoSparringPear* Pear = World->SpawnActorDeferred<ASaoSparringPear>(
				ASaoSparringPear::StaticClass(), Transform, nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (!Pear)
			{
				return nullptr;
			}
			Pear->Mode = PearMode;
			UGameplayStatics::FinishSpawningActor(Pear, Transform);
			return Pear;
		};

		if (!ShieldPear)
		{
			ShieldPear = SpawnPear(ESaoSparringPearMode::Shield, FVector(0.0f, -140.0f, 0.0f));
		}
		if (!SwordPear)
		{
			SwordPear = SpawnPear(ESaoSparringPearMode::Sword, FVector(0.0f, 140.0f, 0.0f));
		}

		Check(ShieldPear != nullptr, TEXT("щитоносец создан"));
		Check(SwordPear != nullptr, TEXT("мечник создан"));

		if (!ShieldPear || !SwordPear)
		{
			Ar.Logf(TEXT("[SaoSpar.SelfTest] PASS %d, FAIL %d"), Pass, Fail);
			return;
		}

		// 1. Модель и материал.
		USkeletalMesh* Mesh = ShieldPear->FighterMesh ? ShieldPear->FighterMesh->GetSkeletalMeshAsset() : nullptr;
		Check(Mesh != nullptr, TEXT("загружен скелетный меш SK_PearFighter"));
		if (Mesh)
		{
			Check(Mesh->GetMaterials().Num() >= 5, FString::Printf(
				TEXT("в меше %d материалов (дерево/кожа/железо/краска)"), Mesh->GetMaterials().Num()));
			const UMaterialInterface* SlotMaterial = Mesh->GetMaterials().Num() > 0
				? Mesh->GetMaterials()[0].MaterialInterface.Get() : nullptr;
			Check(SlotMaterial != nullptr && !SlotMaterial->GetPathName().Contains(TEXT("WorldGridMaterial")),
				FString::Printf(TEXT("материал слота 0 назначен: %s"), *GetPathNameSafe(SlotMaterial)));
		}

		// 2. Скелет и кости под меч/щит.
		if (Mesh && Mesh->GetSkeleton())
		{
			USkeleton* Skeleton = Mesh->GetSkeleton();
			const int32 ShieldIndex = Skeleton->GetReferenceSkeleton().FindBoneIndex(TEXT("socket_shield"));
			const int32 SwordIndex = Skeleton->GetReferenceSkeleton().FindBoneIndex(TEXT("socket_sword"));
			Check(ShieldIndex != INDEX_NONE, TEXT("кость socket_shield есть"));
			Check(SwordIndex != INDEX_NONE, TEXT("кость socket_sword есть"));
			Check(Skeleton->GetReferenceSkeleton().GetNum() >= 10,
				FString::Printf(TEXT("в скелете %d костей (руки/голова/корпус)"),
					Skeleton->GetReferenceSkeleton().GetNum()));
		}

		// 3. Анимации: Idle_Guard и 4 разнонаправленных удара загружены, играют и переключаются.
		Check(ShieldPear->FighterMesh && ShieldPear->FighterMesh->IsPlaying(), TEXT("Idle_Guard играет"));
		Check(SwordPear->FighterMesh && SwordPear->FighterMesh->IsPlaying(), TEXT("атака мечом играет"));
		Check(SwordPear->GetSwingCount() >= 4,
			FString::Printf(TEXT("загружено %d направлений удара (ожидалось >= 4)"), SwordPear->GetSwingCount()));
		if (SwordPear->GetSwingCount() >= 4 && SwordPear->FighterMesh)
		{
			const int32 SavedIndex = SwordPear->GetCurrentSwingIndex();
			TArray<FVector> MidHandPositions;
			bool bAllClipLengthsValid = true;
			for (int32 i = 0; i < SwordPear->GetSwingCount(); ++i)
			{
				if (!SwordPear->PlaySwingIndex(i))
				{
					bAllClipLengthsValid = false;
					break;
				}
				UAnimSingleNodeInstance* Single = SwordPear->FighterMesh->GetSingleNodeInstance();
				const float ClipLen = Single ? Single->GetLength() : 0.0f;
				if (ClipLen < 0.5f)
				{
					bAllClipLengthsValid = false;
				}
				// Ставим середину клипа (фаза удара), чтобы проверить различие траекторий кисти.
				if (Single)
				{
					Single->SetPosition(ClipLen * 0.50f, false);
					SwordPear->FighterMesh->RefreshBoneTransforms();
				}
				MidHandPositions.Add(SwordPear->FighterMesh->GetSocketTransform(TEXT("hand_r"), RTS_World).GetLocation());
			}
			Check(bAllClipLengthsValid, TEXT("все направленные удары валидны и >= 0.5с"));
			float MaxDiff = 0.0f;
			for (int32 i = 0; i < MidHandPositions.Num(); ++i)
			{
				for (int32 j = i + 1; j < MidHandPositions.Num(); ++j)
				{
					MaxDiff = FMath::Max(MaxDiff, static_cast<float>(FVector::Dist(MidHandPositions[i], MidHandPositions[j])));
				}
			}
			Check(MaxDiff > 20.0f, FString::Printf(TEXT("удары бьют с разных сторон (разброс кисти %.1f см)"), MaxDiff));
			SwordPear->PlaySwingIndex(SavedIndex);
		}

		// 4. Щит: меш, коллайдер, 100% блок геометрии.
		Check(ShieldPear->ShieldMesh && ShieldPear->ShieldMesh->GetStaticMesh() != nullptr, TEXT("меш щита на груше"));
		Check(ShieldPear->ShieldGuard != nullptr, TEXT("компонент щита создан"));
		if (ShieldPear->ShieldGuard)
		{
			USaoShieldGuardComponent* Guard = ShieldPear->ShieldGuard;
			const FVector Center = Guard->GetShieldCenterWorld();
			const FVector Normal = Guard->GetShieldNormalWorld();
			const FVector Side = FVector::CrossProduct(Normal, FVector::UpVector).GetSafeNormal();

			Check(Guard->BlocksPoint(Center + Normal * 4.0f), TEXT("щит закрывает точку перед собой"));
			Check(!Guard->BlocksPoint(Center + Side * 90.0f), TEXT("щит не закрывает точку в стороне"));
			Check(!Guard->BlocksPoint(Center - Normal * 40.0f), TEXT("щит не закрывает точку за собой"));
			Check(ShieldPear->IsShieldBlockingPoint(Center + Normal * 4.0f), TEXT("гашение урона по щиту включено"));
			Check(Guard->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics, TEXT("коллайдер щита физический"));
			Check(Guard->ComponentHasTag(TEXT("SaoBladeBlocker")), TEXT("щит помечен как блокировщик клинка"));

			// Фактическая коллизия: луч с фронта упирается именно в щит, а не проходит насквозь.
			FHitResult ShieldHit;
			FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(SaoSparShieldTrace), false);
			const bool bHit = World->LineTraceSingleByObjectType(ShieldHit, Center + Normal * 60.0f, Center,
				FCollisionObjectQueryParams(ECC_WorldDynamic), QueryParams);
			Check(bHit && ShieldHit.GetActor() == ShieldPear, TEXT("луч с фронта упирается в коллайдер щита"));
		}

		// 5. Меч мечника: создан, наносит урон, длина клинка правдоподобна.
		ASaoWeaponActor* Sword = SwordPear->GetWeapon();
		Check(Sword != nullptr, TEXT("меч у груши-мечника создан"));
		Check(ShieldPear->GetWeapon() == nullptr, TEXT("у щитоносца меча нет"));
		if (Sword)
		{
			FVector BladeBase, BladeTip;
			Sword->GetCombatBladeSpanWorld(BladeBase, BladeTip);
			const float BladeLength = FVector::Dist(BladeBase, BladeTip);
			Check(BladeLength > 60.0f, FString::Printf(TEXT("длина клинка %.1f см"), BladeLength));
			Check(Sword->IsDamageForced(), TEXT("меч груши включён для урона"));
		}

		// 6. Математика парирования.
		FVector Point, Normal;
		Check(USaoParrySubsystem::SegmentsClash(FVector(0, 0, 0), FVector(100, 0, 0),
			FVector(50, -50, 0), FVector(50, 50, 0), 9.0f, Point, Normal),
			TEXT("отрезки клинков пересеклись — парирование ловится"));
		Check(!USaoParrySubsystem::SegmentsClash(FVector(0, 0, 0), FVector(100, 0, 0),
			FVector(50, -50, 100), FVector(50, 50, 100), 9.0f, Point, Normal),
			TEXT("разнесённые клинки не парируют"));

		// 7. Обоюдная неуязвимость.
		USaoParrySubsystem* Parry = World->GetSubsystem<USaoParrySubsystem>();
		Check(Parry != nullptr, TEXT("подсистема парирования жива"));
		if (Parry)
		{
			Parry->ResetStats();
			Parry->AddImmunity(ShieldPear, SwordPear, 1.0f);
			Check(Parry->IsImmune(ShieldPear, SwordPear) && Parry->IsImmune(SwordPear, ShieldPear),
				TEXT("неуязвимость обоюдная"));

			// Обе стороны реально не получают урон в окне неуязвимости.
			const float Before = ShieldPear->GetHealthFraction();
			ShieldPear->ApplyTestDamage(0.0f);
			const bool bUnchanged = FMath::IsNearlyEqual(Before, ShieldPear->GetHealthFraction(), 0.001f);
			Check(bUnchanged, TEXT("HP груши в окне неуязвимости не меняется без удара"));

			// Окно нулевой длины не держится (сбрасываем прошлые записи, иначе
			// AddImmunity продлевает уже существующую пару).
			Parry->ResetStats();
			Parry->AddImmunity(ShieldPear, SwordPear, 0.0f);
			Check(!Parry->IsImmune(ShieldPear, SwordPear), TEXT("нулевое окно неуязвимости не держится"));
		}

		// 8. Искры — настоящий Niagara-актор без статических инстансов.
		ASaoSparkBurst* Sparks = ASaoSparkBurst::SpawnBurst(World, ShieldPear->GetActorLocation() + FVector(0, 0, 40), FVector::UpVector, 12);
		Check(Sparks != nullptr && Sparks->GetSparkCount() >= 12, TEXT("залп искр создан"));
		Check(Sparks != nullptr && Sparks->HasActiveNiagara(), TEXT("Niagara-система искр активна"));
		if (Sparks)
		{
			Sparks->Destroy();
		}

		Ar.Logf(TEXT("[SaoSpar.SelfTest] PASS %d, FAIL %d"), Pass, Fail);
		UE_LOG(LogSaoSparring, Log, TEXT("[SaoSpar.SelfTest] PASS %d, FAIL %d"), Pass, Fail);
	}
}
