// Copyright Epic Games, Inc. All Rights Reserved.

#include "Perf/SaoEntityCull.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Net/SaoNet.h"
#include "Stats/Stats.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoCull, Log, All);

namespace
{
	/** Тег актора уровня: подхватывается без правки его C++/BP. */
	const FName CullTag(TEXT("Sao.Cull"));
}

// ===========================================================================
// USaoEntityCullComponent
// ===========================================================================

USaoEntityCullComponent::USaoEntityCullComponent()
{
	// Тикает подсистема, а не компонент: иначе «далёкий» актор всё равно просыпается
	// каждый кадр, и смысл каллинга пропадает.
	PrimaryComponentTick.bCanEverTick = false;
}

void USaoEntityCullComponent::BeginPlay()
{
	Super::BeginPlay();

	if (UWorld* World = GetWorld())
	{
		if (USaoEntityCullSubsystem* Cull = World->GetSubsystem<USaoEntityCullSubsystem>())
		{
			Cull->RegisterComponent(this);
		}
	}
}

void USaoEntityCullComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (USaoEntityCullSubsystem* Cull = World->GetSubsystem<USaoEntityCullSubsystem>())
		{
			// Возврат состояния обязателен: иначе после EndPlay/PIE-выхода акторы
			// остаются скрытыми или без тика.
			Cull->UnregisterComponent(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

// ===========================================================================
// USaoEntityCullSubsystem
// ===========================================================================

bool USaoEntityCullSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	// Только игра и PIE: в редакторском мире тикать незачем.
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void USaoEntityCullSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	FAutoConsoleCommand* StatusCommand = new FAutoConsoleCommand(
		TEXT("SaoCull.Status"),
		TEXT("SaoCull.Status — сколько сущностей под каллингом, из них далеко/скрыто."),
		FConsoleCommandDelegate::CreateLambda([this]()
		{
			int32 Total = 0;
			int32 Far = 0;
			int32 Hidden = 0;
			GetStats(Total, Far, Hidden);
			UE_LOG(LogSaoCull, Display,
				TEXT("SAOCULL status total=%d far=%d hidden=%d interval=%.2fs"),
				Total, Far, Hidden, CheckIntervalSeconds);
		}));
	StatusCommandHandle = StatusCommand;

	// Без этого флага UTickableWorldSubsystem::Tick может прийти до Initialize и
	// GetWorld() будет пустым; тогда первый же тег-скан ничего не найдёт и не повторится.
	bWorldReady = true;
}

void USaoEntityCullSubsystem::Deinitialize()
{
	if (FAutoConsoleCommand* Command = StatusCommandHandle)
	{
		delete Command;
		StatusCommandHandle = nullptr;
	}

	// Мир уходит: возвращаем всем акторам исходное состояние.
	for (FEntry& Entry : Entries)
	{
		if (AActor* Actor = Entry.Actor.Get())
		{
			Actor->SetActorHiddenInGame(Entry.bBaseHidden);
			if (Entry.bCullTick)
			{
				Actor->SetActorTickEnabled(Entry.bBaseTickEnabled);
				Actor->CustomTimeDilation = 1.0f;
			}
		}
	}
	Entries.Reset();
	bWorldReady = false;

	Super::Deinitialize();
}

bool USaoEntityCullSubsystem::IsTickable() const
{
	// Нет зарегистрированных сущностей — подсистема не должна стоить ни такта.
	// Один проход нужен только чтобы подхватить акторы с тегом Sao.Cull.
	return bWorldReady && (Entries.Num() > 0 || !bScannedTags);
}

TStatId USaoEntityCullSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USaoEntityCullSubsystem, STATGROUP_Tickables);
}

void USaoEntityCullSubsystem::RegisterComponent(USaoEntityCullComponent* Component)
{
	AActor* Owner = Component ? Component->GetOwner() : nullptr;
	if (!Owner)
	{
		return;
	}

	for (const FEntry& Existing : Entries)
	{
		if (Existing.Actor.Get() == Owner)
		{
			return;	// уже под управлением (компонент + тег): дубликат не нужен
		}
	}

	FEntry Entry;
	Entry.Actor = Owner;
	Entry.Component = Component;
	Entry.NearbyCm = Component->GetNearbyDistanceCm();
	Entry.HiddenCm = Component->GetHiddenDistanceCm();
	Entry.FarDilation = Component->GetFarTimeDilation();
	Entry.bCullTick = Component->IsCullTickEnabled();
	Entry.bBaseTickEnabled = Owner->IsActorTickEnabled();
	Entry.bBaseHidden = Owner->IsHidden();

	Entries.Add(Entry);

	UE_LOG(LogSaoCull, Verbose, TEXT("registered %s near=%.0fcm hidden=%.0fcm"),
		*Owner->GetName(), Entry.NearbyCm, Entry.HiddenCm);
}

void USaoEntityCullSubsystem::UnregisterComponent(USaoEntityCullComponent* Component)
{
	AActor* Owner = Component ? Component->GetOwner() : nullptr;
	if (!Owner)
	{
		return;
	}

	for (int32 Index = Entries.Num() - 1; Index >= 0; --Index)
	{
		if (Entries[Index].Actor.Get() != Owner)
		{
			continue;
		}

		const FEntry& Entry = Entries[Index];
		Owner->SetActorHiddenInGame(Entry.bBaseHidden);
		if (Entry.bCullTick)
		{
			Owner->SetActorTickEnabled(Entry.bBaseTickEnabled);
			Owner->CustomTimeDilation = 1.0f;
		}
		Entries.RemoveAtSwap(Index);
	}
}

void USaoEntityCullSubsystem::GetStats(int32& OutTotal, int32& OutFar, int32& OutHidden) const
{
	OutTotal = Entries.Num();
	OutFar = 0;
	OutHidden = 0;
	for (const FEntry& Entry : Entries)
	{
		OutFar += Entry.bIsFar ? 1 : 0;
		OutHidden += Entry.bIsHidden ? 1 : 0;
	}
}

void USaoEntityCullSubsystem::AddTaggedActorsOnce()
{
	if (bScannedTags)
	{
		return;
	}
	bScannedTags = true;

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Один проход по акторам на старте мира: тег — это opt-in без правки класса.
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor || !Actor->ActorHasTag(CullTag))
		{
			continue;
		}

		const bool bKnown = Entries.ContainsByPredicate(
			[Actor](const FEntry& Entry) { return Entry.Actor.Get() == Actor; });
		if (bKnown)
		{
			continue;
		}

		FEntry Entry;
		Entry.Actor = Actor;
		Entry.NearbyCm = DefaultNearbyCm;
		Entry.HiddenCm = DefaultHiddenCm;
		Entry.FarDilation = DefaultFarDilation;
		Entry.bBaseTickEnabled = Actor->IsActorTickEnabled();
		Entry.bBaseHidden = Actor->IsHidden();
		Entries.Add(Entry);
	}

	UE_LOG(LogSaoCull, Log, TEXT("tag scan: %d actor(s) with tag %s"),
		Entries.Num(), *CullTag.ToString());
}

bool USaoEntityCullSubsystem::IsCulledLocallyControlledPawn(const AActor* Actor, const AActor* ViewPawn)
{
	// Игрока не прячем и не замедляем никогда: это не оптимизация, а поломка управления.
	return Actor && ViewPawn && Actor == ViewPawn;
}

void USaoEntityCullSubsystem::ApplyState(FEntry& Entry, bool bFar, bool bHidden, bool bForce)
{
	AActor* Actor = Entry.Actor.Get();
	if (!Actor)
	{
		return;
	}

	if (bForce || Entry.bIsFar != bFar)
	{
		if (Entry.bCullTick)
		{
			Actor->SetActorTickEnabled(!bFar ? Entry.bBaseTickEnabled : false);
			// CustomTimeDilation, а не SetActorTickInterval: замедляется и анимация,
			// и CharacterMovement, без рывка при возврате в ближнюю зону.
			Actor->CustomTimeDilation = bFar ? Entry.FarDilation : 1.0f;
		}
		Entry.bIsFar = bFar;
	}

	if (bForce || Entry.bIsHidden != bHidden)
	{
		if (Entry.HiddenCm > 0.0f)
		{
			Actor->SetActorHiddenInGame(bHidden ? true : Entry.bBaseHidden);
		}
		Entry.bIsHidden = bHidden;
	}
}

void USaoEntityCullSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	TimeAccumulator += DeltaTime;
	if (TimeAccumulator < CheckIntervalSeconds)
	{
		return;
	}
	TimeAccumulator = 0.0f;

	AddTaggedActorsOnce();

	if (Entries.Num() == 0)
	{
		return;
	}

	UWorld* World = GetWorld();
	APlayerController* PC = SaoNet::GetLocalPlayerController(World);
	if (!PC)
	{
		return;
	}

	// Поза глаз, а не пешки: в VR решает камера (HMD), иначе дистанции «плывут».
	FVector ViewLocation = FVector::ZeroVector;
	FRotator ViewRotation = FRotator::ZeroRotator;
	PC->GetPlayerViewPoint(ViewLocation, ViewRotation);

	const AActor* ViewPawn = PC->GetPawn();
	int32 FarCount = 0;
	int32 HiddenCount = 0;
	int32 RemovedDead = 0;

	for (int32 Index = Entries.Num() - 1; Index >= 0; --Index)
	{
		FEntry& Entry = Entries[Index];
		AActor* Actor = Entry.Actor.Get();
		if (!Actor)
		{
			Entries.RemoveAtSwap(Index);
			++RemovedDead;
			continue;
		}

		if (IsCulledLocallyControlledPawn(Actor, ViewPawn))
		{
			continue;
		}

		// Компонент мог поменять дистанции в рантайме (тумблеры отладки) — читаем заново.
		if (const USaoEntityCullComponent* Component = Entry.Component.Get())
		{
			Entry.NearbyCm = Component->GetNearbyDistanceCm();
			Entry.HiddenCm = Component->GetHiddenDistanceCm();
			Entry.FarDilation = Component->GetFarTimeDilation();
			Entry.bCullTick = Component->IsCullTickEnabled();
		}

		const float Distance = FVector::Dist(Actor->GetActorLocation(), ViewLocation);
		const bool bFar = Distance > Entry.NearbyCm;
		const bool bHidden = Entry.HiddenCm > 0.0f && Distance > Entry.HiddenCm;

		ApplyState(Entry, bFar, bHidden, false);

		FarCount += bFar ? 1 : 0;
		HiddenCount += bHidden ? 1 : 0;
	}

	if (RemovedDead > 0)
	{
		UE_LOG(LogSaoCull, Verbose, TEXT("dropped %d dead entr(ies)"), RemovedDead);
	}

	// Раз в ~8 с пишем состояние в лог: по нему видно, что каллинг живой, без stat-ов.
	LogAccumulator += CheckIntervalSeconds;
	if (LogAccumulator >= 8.0f)
	{
		LogAccumulator = 0.0f;
		UE_LOG(LogSaoCull, Log, TEXT("SAOCULL tick total=%d far=%d hidden=%d"),
			Entries.Num(), FarCount, HiddenCount);
	}
}