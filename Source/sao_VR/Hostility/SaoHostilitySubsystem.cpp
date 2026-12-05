// Copyright Epic Games, Inc. All Rights Reserved.

#include "Hostility/SaoHostilitySubsystem.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoHostility, Log, All);

USaoHostilitySubsystem* USaoHostilitySubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject)
	{
		return nullptr;
	}

	const UWorld* World = WorldContextObject->GetWorld();
	if (!World)
	{
		return nullptr;
	}

	UGameInstance* GameInstance = World->GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<USaoHostilitySubsystem>() : nullptr;
}

void USaoHostilitySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	UE_LOG(LogSaoHostility, Log,
		TEXT("Rules: red at %d person kills inside %.2f game days (%.1f s per day, window %.1f s)"),
		KillsForRed, YellowDurationDays, GameDayLengthSeconds, GetWindowSeconds());
}

void USaoHostilitySubsystem::Deinitialize()
{
	Records.Reset();
	Super::Deinitialize();
}

void USaoHostilitySubsystem::AdvanceGameTime(double DeltaSeconds)
{
	if (DeltaSeconds > 0.0 && DeltaSeconds < 5.0)
	{
		GameTimeSeconds += DeltaSeconds;
	}
}

void USaoHostilitySubsystem::DebugAdvanceGameTime(double Seconds)
{
	if (Seconds > 0.0)
	{
		GameTimeSeconds += Seconds;
		if (bLogColorChanges)
		{
			UE_LOG(LogSaoHostility, Log, TEXT("Debug clock: +%.1f s -> %.1f s (%.2f game days)"),
				Seconds, GameTimeSeconds, GameTimeSeconds / GetGameDayLengthSeconds());
		}
	}
}

ESaoHostilityColor USaoHostilitySubsystem::GetPersonColor(const FString& PersonId) const
{
	if (const FSaoPersonHostilityRecord* Record = Records.Find(PersonId))
	{
		return Record->GetColor(GameTimeSeconds, GetWindowSeconds(), KillsForRed);
	}
	return ESaoHostilityColor::Green;
}

int32 USaoHostilitySubsystem::GetPersonKillCount(const FString& PersonId) const
{
	if (const FSaoPersonHostilityRecord* Record = Records.Find(PersonId))
	{
		return Record->CountKillsInWindow(GameTimeSeconds, GetWindowSeconds());
	}
	return 0;
}

double USaoHostilitySubsystem::GetYellowSecondsLeft(const FString& PersonId) const
{
	if (const FSaoPersonHostilityRecord* Record = Records.Find(PersonId))
	{
		return Record->GetSecondsUntilYellowEnds(GameTimeSeconds, GetWindowSeconds());
	}
	return 0.0;
}

ESaoHostilityColor USaoHostilitySubsystem::ReportPersonKilled(const FString& KillerId, const FString& VictimId)
{
	if (KillerId.IsEmpty() || KillerId.Equals(VictimId, ESearchCase::CaseSensitive))
	{
		// Самоубийство и убийство без убийцы репутацию не портят.
		return ESaoHostilityColor::Green;
	}

	FSaoPersonHostilityRecord& Record = Records.FindOrAdd(KillerId);
	const ESaoHostilityColor OldColor = Record.GetColor(GameTimeSeconds, GetWindowSeconds(), KillsForRed);
	Record.AddKill(GameTimeSeconds, GetWindowSeconds(), KillsForRed);
	const ESaoHostilityColor NewColor = Record.GetColor(GameTimeSeconds, GetWindowSeconds(), KillsForRed);

	if (bLogColorChanges)
	{
		UE_LOG(LogSaoHostility, Log,
			TEXT("SAO_HOSTILITY kill: '%s' killed person '%s' -> %d kill(s) in window, colour %s -> %s%s"),
			*KillerId, *VictimId, Record.CountKillsInWindow(GameTimeSeconds, GetWindowSeconds()),
			SaoHostilityColorName(OldColor), SaoHostilityColorName(NewColor),
			Record.bPermanentRed ? TEXT(" (permanent red)") : TEXT(""));
	}

	return NewColor;
}

void USaoHostilitySubsystem::ResetPerson(const FString& PersonId)
{
	Records.Remove(PersonId);
}

void USaoHostilitySubsystem::ResetAll()
{
	Records.Reset();
	if (bLogColorChanges)
	{
		UE_LOG(LogSaoHostility, Log, TEXT("SAO_HOSTILITY reputation reset for all people"));
	}
}

const FSaoPersonHostilityRecord* USaoHostilitySubsystem::FindRecord(const FString& PersonId) const
{
	return Records.Find(PersonId);
}

void USaoHostilitySubsystem::GetKnownPeople(TArray<FString>& OutIds) const
{
	OutIds.Reset();
	Records.GetKeys(OutIds);
}