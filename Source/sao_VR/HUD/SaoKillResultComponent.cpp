// Copyright Epic Games, Inc. All Rights Reserved.

#include "HUD/SaoKillResultComponent.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HUD/SaoKillResultActor.h"
#include "Misc/ConfigCacheIni.h"
#include "Net/SaoNet.h"
#include "Progression/SaoProgressionSubsystem.h"
#include "SaoVRLog.h"
#include "VRPlayerPawn.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoKillResult, Log, All);

namespace
{
	const TCHAR* const KillResultIniSection = TEXT("SaoVR.KillResult");
}

USaoKillResultComponent::USaoKillResultComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void USaoKillResultComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(ResultActor))
	{
		ResultActor->Destroy();
	}
	ResultActor = nullptr;
	Pawn = nullptr;

	Super::EndPlay(EndPlayReason);
}

void USaoKillResultComponent::Init(AVRPlayerPawn* InPawn)
{
	Pawn = InPawn;
	if (!bSettingsLoaded)
	{
		LoadSettings();
	}
}

void USaoKillResultComponent::LoadSettings()
{
	bSettingsLoaded = true;
	if (!GConfig)
	{
		return;
	}

	GConfig->GetFloat(KillResultIniSection, TEXT("DistanceCm"), Settings.DistanceCm, GGameIni);
	GConfig->GetFloat(KillResultIniSection, TEXT("MinDistanceCm"), Settings.MinDistanceCm, GGameIni);
	GConfig->GetFloat(KillResultIniSection, TEXT("VerticalOffsetCm"), Settings.VerticalOffsetCm, GGameIni);
	GConfig->GetFloat(KillResultIniSection, TEXT("LateralOffsetCm"), Settings.LateralOffsetCm, GGameIni);
	GConfig->GetFloat(KillResultIniSection, TEXT("YawTiltDeg"), Settings.YawTiltDeg, GGameIni);
	GConfig->GetFloat(KillResultIniSection, TEXT("WidgetScale"), Settings.WidgetScale, GGameIni);
	GConfig->GetFloat(KillResultIniSection, TEXT("PanelOpacity"), Settings.PanelOpacity, GGameIni);
	GConfig->GetFloat(KillResultIniSection, TEXT("FadeInSeconds"), Settings.FadeInSeconds, GGameIni);
	GConfig->GetFloat(KillResultIniSection, TEXT("DisplayDurationSeconds"), Settings.DisplayDurationSeconds, GGameIni);
	GConfig->GetFloat(KillResultIniSection, TEXT("FadeOutSeconds"), Settings.FadeOutSeconds, GGameIni);
	GConfig->GetFloat(KillResultIniSection, TEXT("IdleBobCm"), Settings.IdleBobCm, GGameIni);
	GConfig->GetFloat(KillResultIniSection, TEXT("IdleBobPeriodSec"), Settings.IdleBobPeriodSec, GGameIni);
	GConfig->GetFloat(KillResultIniSection, TEXT("SoundVolume"), Settings.SoundVolume, GGameIni);
	GConfig->GetString(KillResultIniSection, TEXT("SoundPath"), Settings.SoundPath, GGameIni);

	Settings.DistanceCm = FMath::Clamp(Settings.DistanceCm, 40.0f, 350.0f);
	Settings.MinDistanceCm = FMath::Clamp(Settings.MinDistanceCm, 30.0f, Settings.DistanceCm);
	Settings.WidgetScale = FMath::Clamp(Settings.WidgetScale, 0.02f, 0.5f);
	Settings.FadeInSeconds = FMath::Clamp(Settings.FadeInSeconds, 0.0f, 2.0f);
	Settings.DisplayDurationSeconds = FMath::Clamp(Settings.DisplayDurationSeconds, 0.2f, 30.0f);
	Settings.FadeOutSeconds = FMath::Clamp(Settings.FadeOutSeconds, 0.0f, 3.0f);
	Settings.SoundVolume = FMath::Clamp(Settings.SoundVolume, 0.0f, 2.0f);
}

void USaoKillResultComponent::ShowKillResult(const FSaoMobKillReward& Reward)
{
	if (!Pawn || !Pawn->IsLocalViewerPawn())
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (!bSettingsLoaded)
	{
		LoadSettings();
	}

	if (!IsValid(ResultActor))
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.Owner = Pawn;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ResultActor = World->SpawnActor<ASaoKillResultActor>(
			ASaoKillResultActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	}

	if (!IsValid(ResultActor))
	{
		UE_LOG(LogSaoKillResult, Warning, TEXT("[SaoKillResult] не удалось заспавнить ASaoKillResultActor"));
		return;
	}

	ResultActor->ShowResult(Pawn->GetVREyeTransform(), Reward, Settings, Pawn);

	if (UGameInstance* GI = World->GetGameInstance())
	{
		if (USaoProgressionSubsystem* Progression = GI->GetSubsystem<USaoProgressionSubsystem>())
		{
			Progression->GrantKillReward(Reward);
		}
	}

	UE_LOG(LogSaoKillResult, Log,
		TEXT("[SaoKillResult] shown mob=%s exp=%d col=%d items=%d dist=%.0fcm"),
		Reward.MobName.IsEmpty() ? TEXT("unknown") : *Reward.MobName,
		Reward.Exp, Reward.Col, Reward.Items,
		FVector::Dist(Pawn->GetVREyeTransform().GetLocation(), ResultActor->GetActorLocation()));
}

void USaoKillResultComponent::HideKillResult()
{
	if (IsValid(ResultActor))
	{
		ResultActor->HideResult();
	}
}

void USaoKillResultComponent::LogStatus() const
{
	const bool bVis = IsValid(ResultActor) && ResultActor->IsResultVisible();
	const FVector Loc = IsValid(ResultActor) ? ResultActor->GetActorLocation() : FVector::ZeroVector;
	const float Dist = (IsValid(ResultActor) && Pawn)
		? static_cast<float>(FVector::Dist(Pawn->GetVREyeTransform().GetLocation(), Loc))
		: 0.0f;
	const FSaoMobKillReward Reward = IsValid(ResultActor) ? ResultActor->GetLastReward() : FSaoMobKillReward{};

	UE_LOG(LogSaoKillResult, Log,
		TEXT("[SaoKillResult.Status] visible=%d dist=%.0fcm rem=%.2fs exp=%d col=%d items=%d loc=(%.0f %.0f %.0f)"),
		bVis ? 1 : 0, Dist,
		IsValid(ResultActor) ? ResultActor->GetRemainingSeconds() : 0.0f,
		Reward.Exp, Reward.Col, Reward.Items,
		Loc.X, Loc.Y, Loc.Z);
}

FSaoMobKillReward USaoKillResultComponent::ResolveRewardConfig(const TCHAR* Prefix, const FSaoMobKillReward& DefaultReward)
{
	FSaoMobKillReward Out = DefaultReward;
	if (!GConfig || !Prefix)
	{
		return Out;
	}

	GConfig->GetInt(KillResultIniSection, *FString::Printf(TEXT("%sExp"), Prefix), Out.Exp, GGameIni);
	GConfig->GetInt(KillResultIniSection, *FString::Printf(TEXT("%sCol"), Prefix), Out.Col, GGameIni);
	GConfig->GetInt(KillResultIniSection, *FString::Printf(TEXT("%sItems"), Prefix), Out.Items, GGameIni);
	Out.Exp = FMath::Max(0, Out.Exp);
	Out.Col = FMath::Max(0, Out.Col);
	Out.Items = FMath::Max(0, Out.Items);
	return Out;
}

AVRPlayerPawn* USaoKillResultComponent::ResolveKillerPawn(UObject* WorldContext, AActor* Killer, AController* KillerController)
{
	if (KillerController)
	{
		if (AVRPlayerPawn* PawnFromCtrl = Cast<AVRPlayerPawn>(KillerController->GetPawn()))
		{
			return PawnFromCtrl;
		}
	}

	if (Killer)
	{
		if (AVRPlayerPawn* DirectPawn = Cast<AVRPlayerPawn>(Killer))
		{
			return DirectPawn;
		}
		if (AVRPlayerPawn* InstigatorPawn = Cast<AVRPlayerPawn>(Killer->GetInstigator()))
		{
			return InstigatorPawn;
		}
		if (AVRPlayerPawn* AttachPawn = Cast<AVRPlayerPawn>(Killer->GetAttachParentActor()))
		{
			return AttachPawn;
		}
		if (AVRPlayerPawn* OwnerPawn = Cast<AVRPlayerPawn>(Killer->GetOwner()))
		{
			return OwnerPawn;
		}
	}

	// В одиночном режиме смерть моба без Killer/KillerController (например, отладка SaoBoar.Dead)
	// всё равно относится к локальному игроку.
	if (!Killer && !KillerController && WorldContext)
	{
		if (UWorld* World = WorldContext->GetWorld())
		{
			if (World->GetNetMode() == NM_Standalone)
			{
				if (APlayerController* LocalPC = SaoNet::GetLocalPlayerController(World))
				{
					return Cast<AVRPlayerPawn>(LocalPC->GetPawn());
				}
			}
		}
	}

	return nullptr;
}

bool USaoKillResultComponent::NotifyMobKilled(UObject* WorldContext, AActor* Killer, AController* KillerController,
	const FSaoMobKillReward& Reward)
{
	AVRPlayerPawn* PlayerPawn = ResolveKillerPawn(WorldContext, Killer, KillerController);
	if (!PlayerPawn)
	{
		return false;
	}

	USaoKillResultComponent* Comp = PlayerPawn->GetKillResult();
	if (!Comp)
	{
		return false;
	}

	Comp->ShowKillResult(Reward);
	return true;
}
