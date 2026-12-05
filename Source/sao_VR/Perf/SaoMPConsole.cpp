// Copyright Epic Games, Inc. All Rights Reserved.
//
// Консольные команды синтетических MP-аватаров:
//   SaoMP.Spawn <N> [distCm]  — очистить и поставить N аватаров перед игроком;
//   SaoMP.Clear               — убрать всех;
//   SaoMP.Status              — счетчики, состояние компонентов и последний кадр RHI;
//   SaoMP.SelfTest            — спавн 8 + проверка компонентов и живого трейла.
//
// Почему FAutoConsoleCommand, а не UFUNCTION(Exec): те же причины, что в
// SaoCombatConsole.cpp — команда должна находиться независимо от того, кто
// обрабатывает строку (GEngine->Exec или Pawn->ProcessConsoleExec), и работать
// из -ExecCmds на старте -game, без инъекции ввода.

#include "Perf/SaoMPAvatarProxy.h"

#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "Net/SaoNet.h"
#include "RHIStats.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY(LogSaoMP);

namespace
{
	UWorld* SaoMPGetGameWorld()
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

	int32 SaoMPClearInternal(UWorld* World)
	{
		int32 Removed = 0;
		if (!World)
		{
			return Removed;
		}

		for (TActorIterator<ASaoMPAvatarProxy> It(World); It; ++It)
		{
			It->Destroy();
			++Removed;
		}
		return Removed;
	}

	/**
	 * Ставит Count прокси веером ±45° на дистанциях 220..800 см (или на DistCm).
	 * Возвращает число успешно заспавненных; OutSource — "player" или "playerstart".
	 */
	int32 SaoMPSpawnInternal(UWorld* World, int32 Count, float DistCm, FString& OutSource)
	{
		OutSource = TEXT("none");
		if (!World || Count <= 0)
		{
			return 0;
		}

		APlayerController* PC = SaoNet::GetLocalPlayerController(World);
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;

		FVector FeetLocation = FVector::ZeroVector;
		FRotator ViewRotation = FRotator::ZeroRotator;

		if (PC && Pawn)
		{
			FVector ViewLocation = FVector::ZeroVector;
			PC->GetPlayerViewPoint(ViewLocation, ViewRotation);

			FeetLocation = Pawn->GetActorLocation();
			if (const ACharacter* Character = Cast<ACharacter>(Pawn))
			{
				if (const UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
				{
					FeetLocation.Z -= Capsule->GetScaledCapsuleHalfHeight();
				}
			}
			OutSource = TEXT("player");
		}
		else
		{
			// На старте -ExecCmds пешка может быть еще не создана. PlayerStart
			// дает точку и yaw; Z все равно исправляется трассировкой до пола.
			for (TActorIterator<APlayerStart> It(World); It; ++It)
			{
				FeetLocation = It->GetActorLocation();
				ViewRotation = It->GetActorRotation();
				OutSource = TEXT("playerstart");
				break;
			}
		}

		if (OutSource == TEXT("none"))
		{
			UE_LOG(LogSaoMP, Error, TEXT("SaoMP spawn: нет ни пешки, ни PlayerStart"));
			return 0;
		}

		const bool bHasPawn = Pawn != nullptr;
		int32 Spawned = 0;

		for (int32 AvatarIndex = 0; AvatarIndex < Count; ++AvatarIndex)
		{
			const float Alpha = (Count > 1) ? static_cast<float>(AvatarIndex) / static_cast<float>(Count - 1) : 0.0f;
			const float Angle = (Count > 1) ? FMath::Lerp(-45.0f, 45.0f, Alpha) : 0.0f;
			const float Distance = (DistCm > 0.0f) ? DistCm : FMath::Lerp(220.0f, 800.0f, Alpha);

			const FVector Direction = FRotator(0.0f, ViewRotation.Yaw + Angle, 0.0f).Vector();
			FVector SpawnPoint = FeetLocation + Direction * Distance;

			// Пол под точкой: площадь/улица/плита полигона. Трассировка вниз,
			// чтобы аватар не висел в воздухе и не проваливался.
			const FVector TraceStart = SpawnPoint + FVector(0.0f, 0.0f, 300.0f);
			const FVector TraceEnd = SpawnPoint - FVector(0.0f, 0.0f, 500.0f);

			FCollisionQueryParams QueryParams(FName(TEXT("SaoMPSpawnTrace")), false, Pawn);
			FHitResult GroundHit;
			if (World->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, ECC_Visibility, QueryParams))
			{
				SpawnPoint.Z = GroundHit.ImpactPoint.Z + 1.0f;
			}
			else
			{
				SpawnPoint.Z = FeetLocation.Z;
			}

			const float FacingYaw = ViewRotation.Yaw + Angle + 180.0f;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			SpawnParams.Owner = Pawn;

			ASaoMPAvatarProxy* Proxy = World->SpawnActor<ASaoMPAvatarProxy>(
				ASaoMPAvatarProxy::StaticClass(), SpawnPoint, FRotator(0.0f, FacingYaw, 0.0f), SpawnParams);
			if (Proxy)
			{
				Proxy->InitProxy(AvatarIndex, SpawnPoint, FacingYaw);
				++Spawned;
			}
		}

		const FString DistText = (DistCm > 0.0f) ? FString::Printf(TEXT("%.0f"), DistCm) : FString(TEXT("pattern"));
		UE_LOG(LogSaoMP, Display, TEXT("SaoMP spawn n=%d ok=%d dist=%s source=%s"),
			Count, Spawned, *DistText, *OutSource);

		return Spawned;
	}

	void HandleSaoMPSpawn(const TArray<FString>& Args, UWorld* World)
	{
		UWorld* TargetWorld = World ? World : SaoMPGetGameWorld();
		if (!TargetWorld)
		{
			UE_LOG(LogSaoMP, Warning, TEXT("SaoMP.Spawn: нет игрового мира"));
			return;
		}

		int32 Count = 8;
		float DistCm = 0.0f;
		if (Args.Num() > 0)
		{
			Count = FMath::Clamp(FCString::Atoi(*Args[0]), 0, 32);
		}
		if (Args.Num() > 1)
		{
			DistCm = FMath::Max(FCString::Atof(*Args[1]), 0.0f);
		}

		const int32 Removed = SaoMPClearInternal(TargetWorld);
		UE_LOG(LogSaoMP, Display, TEXT("SaoMP clear removed=%d"), Removed);

		FString Source;
		SaoMPSpawnInternal(TargetWorld, Count, DistCm, Source);
	}

	void HandleSaoMPClear(const TArray<FString>& Args, UWorld* World)
	{
		UWorld* TargetWorld = World ? World : SaoMPGetGameWorld();
		if (!TargetWorld)
		{
			UE_LOG(LogSaoMP, Warning, TEXT("SaoMP.Clear: нет игрового мира"));
			return;
		}

		const int32 Removed = SaoMPClearInternal(TargetWorld);
		UE_LOG(LogSaoMP, Display, TEXT("SaoMP clear removed=%d"), Removed);
	}

	void HandleSaoMPStatus(const TArray<FString>& Args, UWorld* World)
	{
		UWorld* TargetWorld = World ? World : SaoMPGetGameWorld();
		if (!TargetWorld)
		{
			UE_LOG(LogSaoMP, Warning, TEXT("SaoMP.Status: нет игрового мира"));
			return;
		}

		int32 Count = 0;
		int32 Ready = 0;
		int32 TrailAlive = 0;

		for (TActorIterator<ASaoMPAvatarProxy> It(TargetWorld); It; ++It)
		{
			++Count;
			if (It->IsReady())
			{
				++Ready;
			}
			if (It->GetTrailSamples() > 0)
			{
				++TrailAlive;
			}
			UE_LOG(LogSaoMP, Display, TEXT("SaoMP avatar %s"), *It->GetStatusString());
		}

		UE_LOG(LogSaoMP, Display,
			TEXT("SaoMP status avatars=%d ready=%d trail_alive=%d draws_last=%u prims_last=%u"),
			Count, Ready, TrailAlive,
			static_cast<uint32>(GNumDrawCallsRHI[0]),
			static_cast<uint32>(GNumPrimitivesDrawnRHI[0]));
	}

	void HandleSaoMPSelfTest(const TArray<FString>& Args, UWorld* World)
	{
		UWorld* TargetWorld = World ? World : SaoMPGetGameWorld();
		if (!TargetWorld)
		{
			UE_LOG(LogSaoMP, Error, TEXT("[SaoMP.SelfTest] FAIL: нет игрового мира"));
			return;
		}

		SaoMPClearInternal(TargetWorld);

		FString Source;
		const int32 Spawned = SaoMPSpawnInternal(TargetWorld, 8, 0.0f, Source);
		if (Spawned != 8)
		{
			UE_LOG(LogSaoMP, Error, TEXT("[SaoMP.SelfTest] FAIL: spawn ok=%d need=8"), Spawned);
			return;
		}

		// Трейл пишется только после нескольких кадров качания меча: проверяем
		// не сразу, а через 1.5 с, иначе ложный FAIL на нормальной геометрии.
		TWeakObjectPtr<UWorld> WeakWorld(TargetWorld);
		FTimerHandle TimerHandle;
		TargetWorld->GetTimerManager().SetTimer(TimerHandle, [WeakWorld]()
		{
			UWorld* TimerWorld = WeakWorld.Get();
			if (!TimerWorld)
			{
				return;
			}

			int32 Pass = 0;
			int32 Fail = 0;
			for (TActorIterator<ASaoMPAvatarProxy> It(TimerWorld); It; ++It)
			{
				const bool bOk = It->IsReady() && It->GetTrailSamples() > 0;
				if (bOk)
				{
					++Pass;
				}
				else
				{
					++Fail;
					UE_LOG(LogSaoMP, Warning, TEXT("[SaoMP.SelfTest] avatar %s"), *It->GetStatusString());
				}
			}

			UE_LOG(LogSaoMP, Display, TEXT("[SaoMP.SelfTest] PASS %d FAIL %d"), Pass, Fail);
			SaoMPClearInternal(TimerWorld);
		}, 1.5f, false);
	}

	static FAutoConsoleCommandWithWorldAndArgs GSaoMPSpawnCommand(
		TEXT("SaoMP.Spawn"),
		TEXT("SaoMP.Spawn <N> [distCm] — очистить и поставить N синтетических аватаров перед игроком."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&HandleSaoMPSpawn));

	static FAutoConsoleCommandWithWorldAndArgs GSaoMPClearCommand(
		TEXT("SaoMP.Clear"),
		TEXT("SaoMP.Clear — убрать всех синтетических аватаров."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&HandleSaoMPClear));

	static FAutoConsoleCommandWithWorldAndArgs GSaoMPStatusCommand(
		TEXT("SaoMP.Status"),
		TEXT("SaoMP.Status — состояние аватаров, трейлов и последнего кадра RHI."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&HandleSaoMPStatus));

	static FAutoConsoleCommandWithWorldAndArgs GSaoMPSelfTestCommand(
		TEXT("SaoMP.SelfTest"),
		TEXT("SaoMP.SelfTest — спавн 8 аватаров, проверка компонентов и живого трейла, затем очистка."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&HandleSaoMPSelfTest));
}