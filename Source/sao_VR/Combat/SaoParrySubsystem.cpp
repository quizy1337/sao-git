// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/SaoParrySubsystem.h"

#include "Combat/SaoBladeHitComponent.h"
#include "Combat/SaoSparkBurst.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoWeaponActor.h"
#include "Sound/SoundBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoParry, Log, All);

namespace
{
	const TCHAR* GParrySection = TEXT("SaoVR.Parry");

	const TCHAR* GClashSoundPaths[] =
	{
		TEXT("/Game/SaoAssets/Combat/Sounds/S_SteelClash_01.S_SteelClash_01"),
		TEXT("/Game/SaoAssets/Combat/Sounds/S_SteelClash_02.S_SteelClash_02"),
		TEXT("/Game/SaoAssets/Combat/Sounds/S_SteelClash_03.S_SteelClash_03"),
	};

	bool IsSameActor(const AActor* A, const AActor* B)
	{
		return A && B && (A == B);
	}

	bool IsWeaponActive(const ASaoWeaponActor* Weapon)
	{
		return Weapon && (Weapon->IsHeld() || Weapon->IsDamageForced());
	}
}

void USaoParrySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	ReloadSettings();

	ClashSounds.Reset();
	for (const TCHAR* Path : GClashSoundPaths)
	{
		if (USoundBase* Sound = LoadObject<USoundBase>(nullptr, Path))
		{
			ClashSounds.Add(Sound);
		}
	}
	ASaoSparkBurst::PreloadSystem();
	UE_LOG(LogSaoParry, Log, TEXT("ParrySubsystem init: %d sound(s), immunity %.2f s, clash %.1f cm"),
		ClashSounds.Num(), Settings.ImmunitySeconds, Settings.ClashDistanceCm);
}

void USaoParrySubsystem::Deinitialize()
{
	Weapons.Reset();
	Immunities.Reset();
	Cooldowns.Reset();
	ClashSounds.Reset();

	Super::Deinitialize();
}

USaoParrySubsystem* USaoParrySubsystem::Get(const UObject* WorldContext)
{
	if (!WorldContext || !GEngine)
	{
		return nullptr;
	}
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull);
	return World ? World->GetSubsystem<USaoParrySubsystem>() : nullptr;
}

void USaoParrySubsystem::ReloadSettings()
{
	Settings = FSaoParrySettings();
	GConfig->GetBool(GParrySection, TEXT("Enabled"), Settings.bEnabled, GGameIni);
	GConfig->GetFloat(GParrySection, TEXT("ClashDistanceCm"), Settings.ClashDistanceCm, GGameIni);
	GConfig->GetFloat(GParrySection, TEXT("MinClashSpeedMps"), Settings.MinClashSpeedMps, GGameIni);
	GConfig->GetFloat(GParrySection, TEXT("PairCooldownSeconds"), Settings.PairCooldownSeconds, GGameIni);
	GConfig->GetFloat(GParrySection, TEXT("ImmunitySeconds"), Settings.ImmunitySeconds, GGameIni);
	GConfig->GetFloat(GParrySection, TEXT("RecoilCm"), Settings.RecoilCm, GGameIni);
	GConfig->GetFloat(GParrySection, TEXT("RecoilSeconds"), Settings.RecoilSeconds, GGameIni);
	GConfig->GetFloat(GParrySection, TEXT("HapticScale"), Settings.HapticScale, GGameIni);

	Settings.ClashDistanceCm = FMath::Clamp(Settings.ClashDistanceCm, 1.0f, 40.0f);
	Settings.MinClashSpeedMps = FMath::Clamp(Settings.MinClashSpeedMps, 0.1f, 40.0f);
	Settings.PairCooldownSeconds = FMath::Clamp(Settings.PairCooldownSeconds, 0.05f, 5.0f);
	Settings.ImmunitySeconds = FMath::Clamp(Settings.ImmunitySeconds, 0.05f, 10.0f);
	Settings.RecoilCm = FMath::Clamp(Settings.RecoilCm, 0.0f, 60.0f);
	Settings.RecoilSeconds = FMath::Clamp(Settings.RecoilSeconds, 0.02f, 1.0f);
	Settings.HapticScale = FMath::Clamp(Settings.HapticScale, 0.0f, 1.0f);
}

void USaoParrySubsystem::RegisterWeapon(ASaoWeaponActor* Weapon)
{
	if (!IsValid(Weapon))
	{
		return;
	}
	Weapons.AddUnique(Weapon);
}

void USaoParrySubsystem::UnregisterWeapon(ASaoWeaponActor* Weapon)
{
	Weapons.RemoveAll([Weapon](const TWeakObjectPtr<ASaoWeaponActor>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == Weapon;
	});
}

double USaoParrySubsystem::GetTimeSeconds() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.0;
}

void USaoParrySubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!Settings.bEnabled)
	{
		return;
	}

	const double Now = GetTimeSeconds();
	Prune(Now);

	if (Weapons.Num() < 2)
	{
		return;
	}

	for (int32 FirstIndex = 0; FirstIndex < Weapons.Num(); ++FirstIndex)
	{
		ASaoWeaponActor* First = Weapons[FirstIndex].Get();
		if (!IsValid(First) || !IsWeaponActive(First))
		{
			continue;
		}

		for (int32 SecondIndex = FirstIndex + 1; SecondIndex < Weapons.Num(); ++SecondIndex)
		{
			ASaoWeaponActor* Second = Weapons[SecondIndex].Get();
			if (!IsValid(Second) || !IsWeaponActive(Second))
			{
				continue;
			}

			// Своё оружие со своим не парирует: у обоих один владелец.
			if (First->GetOwner() && First->GetOwner() == Second->GetOwner())
			{
				continue;
			}

			if (IsCoolingDown(First, Second, Now))
			{
				continue;
			}

			const float SpeedMps = FMath::Max(First->GetTipSpeed(), Second->GetTipSpeed()) / 100.0f;
			if (SpeedMps < Settings.MinClashSpeedMps)
			{
				continue;
			}

			FVector FirstBase, FirstTip, SecondBase, SecondTip;
			First->GetCombatBladeSpanWorld(FirstBase, FirstTip);
			Second->GetCombatBladeSpanWorld(SecondBase, SecondTip);

			FVector Point, Normal;
			if (!SegmentsClash(FirstBase, FirstTip, SecondBase, SecondTip,
				Settings.ClashDistanceCm, Point, Normal))
			{
				continue;
			}

			ResolveClash(First, Second, Point, Normal);
		}
	}
}

bool USaoParrySubsystem::SegmentsClash(const FVector& A0, const FVector& A1,
	const FVector& B0, const FVector& B1, float ThresholdCm, FVector& OutPoint, FVector& OutNormal)
{
	FVector PointA = FVector::ZeroVector;
	FVector PointB = FVector::ZeroVector;
	FMath::SegmentDistToSegmentSafe(A0, A1, B0, B1, PointA, PointB);

	const double Distance = FVector::Dist(PointA, PointB);
	if (Distance > ThresholdCm)
	{
		return false;
	}

	OutPoint = (PointA + PointB) * 0.5;
	FVector Normal = (PointA - PointB).GetSafeNormal();
	if (Normal.IsNearlyZero())
	{
		const FVector DirA = (A1 - A0).GetSafeNormal();
		const FVector DirB = (B1 - B0).GetSafeNormal();
		Normal = FVector::CrossProduct(DirA, DirB).GetSafeNormal();
		if (Normal.IsNearlyZero())
		{
			Normal = FVector::UpVector;
		}
	}
	OutNormal = Normal;
	return true;
}

bool USaoParrySubsystem::IsCoolingDown(const ASaoWeaponActor* First, const ASaoWeaponActor* Second, double Now) const
{
	for (const FSaoClashCooldown& Cooldown : Cooldowns)
	{
		if (!Cooldown.FirstWeapon.IsValid() || !Cooldown.SecondWeapon.IsValid())
		{
			continue;
		}
		const AActor* A = Cooldown.FirstWeapon.Get();
		const AActor* B = Cooldown.SecondWeapon.Get();
		const AActor* FirstActor = First;
		const AActor* SecondActor = Second;
		if ((A == FirstActor && B == SecondActor) || (A == SecondActor && B == FirstActor))
		{
			return Now < Cooldown.NextAllowedTime;
		}
	}
	return false;
}

void USaoParrySubsystem::MarkCooldown(const ASaoWeaponActor* First, const ASaoWeaponActor* Second, double Now)
{
	for (FSaoClashCooldown& Cooldown : Cooldowns)
	{
		const AActor* A = Cooldown.FirstWeapon.Get();
		const AActor* B = Cooldown.SecondWeapon.Get();
		const AActor* FirstActor = First;
		const AActor* SecondActor = Second;
		if ((A == FirstActor && B == SecondActor) || (A == SecondActor && B == FirstActor))
		{
			Cooldown.NextAllowedTime = Now + Settings.PairCooldownSeconds;
			return;
		}
	}

	FSaoClashCooldown Entry;
	Entry.FirstWeapon = First;
	Entry.SecondWeapon = Second;
	Entry.NextAllowedTime = Now + Settings.PairCooldownSeconds;
	Cooldowns.Add(Entry);
}

void USaoParrySubsystem::ResolveClash(ASaoWeaponActor* First, ASaoWeaponActor* Second,
	const FVector& Point, const FVector& Normal)
{
	if (!IsValid(First) || !IsValid(Second))
	{
		return;
	}

	const double Now = GetTimeSeconds();
	MarkCooldown(First, Second, Now);

	AActor* FirstOwner = First->GetOwner();
	AActor* SecondOwner = Second->GetOwner();
	if (FirstOwner && SecondOwner)
	{
		AddImmunity(FirstOwner, SecondOwner, Settings.ImmunitySeconds);
	}

	PlayEffects(First, Second, Point, Normal);

	// Отскок: каждый клинок получает толчок от другого, а не «в сторону».
	const FVector FirstDir = (First->GetBladeMidWorld() - Second->GetBladeMidWorld()).GetSafeNormal();
	const FVector SecondDir = -FirstDir;
	First->StartClashRecoil(FirstDir.IsNearlyZero() ? Normal : FirstDir, Settings.RecoilCm, Settings.RecoilSeconds);
	Second->StartClashRecoil(SecondDir.IsNearlyZero() ? -Normal : SecondDir, Settings.RecoilCm, Settings.RecoilSeconds);

	// Удар отменяем у обоих: иначе после отскока клинок «доедет» и нанесёт урон
	// случайным касанием — ровно то, что quizy просил исключить.
	First->NotifyClash(SecondOwner);
	Second->NotifyClash(FirstOwner);

	ParryCount++;
	LastParryTime = Now;
	LastParryPoint = Point;

	UE_LOG(LogSaoParry, Log,
		TEXT("[playtest] PARRY #%d %s vs %s at (%.1f %.1f %.1f) speed=%.1f/%.1f m/s immunity=%.2f s"),
		ParryCount, *GetNameSafe(FirstOwner), *GetNameSafe(SecondOwner),
		Point.X, Point.Y, Point.Z, First->GetTipSpeed() / 100.0f, Second->GetTipSpeed() / 100.0f, Settings.ImmunitySeconds);

	OnBladeParried.Broadcast(First, Second, Point, Normal);
}

void USaoParrySubsystem::PlayEffects(ASaoWeaponActor* First, ASaoWeaponActor* Second,
	const FVector& Point, const FVector& Normal)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	ASaoSparkBurst::SpawnBurst(World, Point, Normal, 18, 560.0f, 0.45f);

	if (ClashSounds.Num() > 0)
	{
		USoundBase* Sound = ClashSounds[FMath::RandRange(0, ClashSounds.Num() - 1)];
		UGameplayStatics::PlaySoundAtLocation(World, Sound, Point, FRotator::ZeroRotator,
			1.0f, FMath::FRandRange(0.94f, 1.06f));
	}

	auto ShakeOwner = [this](ASaoWeaponActor* Weapon)
	{
		if (!Weapon)
		{
			return;
		}
		if (APawn* Pawn = Cast<APawn>(Weapon->GetAttachParentActor()))
		{
			if (USaoSkillComponent* Skills = Pawn->FindComponentByClass<USaoSkillComponent>())
			{
				Skills->PlayHaptic(Weapon->GetHeldHand(), Settings.HapticScale);
			}
		}
	};
	ShakeOwner(First);
	ShakeOwner(Second);
}

void USaoParrySubsystem::AddImmunity(AActor* First, AActor* Second, float Seconds)
{
	if (!First || !Second || First == Second)
	{
		return;
	}
	const double Now = GetTimeSeconds();
	const double Expiry = Now + FMath::Max(0.0f, Seconds);

	for (FSaoParryImmunity& Entry : Immunities)
	{
		const AActor* A = Entry.First.Get();
		const AActor* B = Entry.Second.Get();
		if ((A == First && B == Second) || (A == Second && B == First))
		{
			Entry.ExpirySeconds = FMath::Max(Entry.ExpirySeconds, Expiry);
			return;
		}
	}

	FSaoParryImmunity Entry;
	Entry.First = First;
	Entry.Second = Second;
	Entry.ExpirySeconds = Expiry;
	Immunities.Add(Entry);

	if (Immunities.Num() > 64)
	{
		Prune(Now);
	}
}

bool USaoParrySubsystem::IsImmune(const AActor* First, const AActor* Second) const
{
	if (!First || !Second || First == Second)
	{
		return false;
	}
	const double Now = GetTimeSeconds();
	for (const FSaoParryImmunity& Entry : Immunities)
	{
		const AActor* A = Entry.First.Get();
		const AActor* B = Entry.Second.Get();
		if ((A == First && B == Second) || (A == Second && B == First))
		{
			return Entry.ExpirySeconds > Now;
		}
	}
	return false;
}

int32 USaoParrySubsystem::GetImmunityCount() const
{
	const double Now = GetTimeSeconds();
	int32 Count = 0;
	for (const FSaoParryImmunity& Entry : Immunities)
	{
		if (Entry.ExpirySeconds > Now && Entry.First.IsValid() && Entry.Second.IsValid())
		{
			++Count;
		}
	}
	return Count;
}

bool USaoParrySubsystem::ForceClash(ASaoWeaponActor* First, ASaoWeaponActor* Second, const FVector& PointOverride)
{
	if (!IsValid(First) || !IsValid(Second) || First == Second)
	{
		return false;
	}

	FVector Point = PointOverride;
	FVector Normal = FVector::UpVector;
	if (Point.IsNearlyZero())
	{
		FVector FirstBase, FirstTip, SecondBase, SecondTip;
		First->GetCombatBladeSpanWorld(FirstBase, FirstTip);
		Second->GetCombatBladeSpanWorld(SecondBase, SecondTip);
		SegmentsClash(FirstBase, FirstTip, SecondBase, SecondTip, 200.0f, Point, Normal);
	}

	ResolveClash(First, Second, Point, Normal);
	return true;
}

void USaoParrySubsystem::Prune(double Now)
{
	Weapons.RemoveAll([](const TWeakObjectPtr<ASaoWeaponActor>& Entry) { return !Entry.IsValid(); });
	Immunities.RemoveAll([Now](const FSaoParryImmunity& Entry)
	{
		return !Entry.First.IsValid() || !Entry.Second.IsValid() || Entry.ExpirySeconds <= Now;
	});
	Cooldowns.RemoveAll([Now](const FSaoClashCooldown& Entry)
	{
		return !Entry.FirstWeapon.IsValid() || !Entry.SecondWeapon.IsValid() || Entry.NextAllowedTime <= Now - 5.0;
	});
}

void USaoParrySubsystem::ResetStats()
{
	ParryCount = 0;
	LastParryTime = -1.0;
	LastParryPoint = FVector::ZeroVector;
	Immunities.Reset();
	Cooldowns.Reset();
}

TStatId USaoParrySubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USaoParrySubsystem, STATGROUP_Tickables);
}
