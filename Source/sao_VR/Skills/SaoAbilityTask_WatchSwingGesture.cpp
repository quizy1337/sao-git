// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoAbilityTask_WatchSwingGesture.h"

#include "Audio/SaoAudioSubsystem.h"

#include "Abilities/GameplayAbility.h"
#include "GameFramework/Actor.h"
#include "Skills/SaoMotionSlotComponent.h"
#include "Skills/SaoWeaponActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoSwingGesture, Log, All);

USaoAbilityTask_WatchSwingGesture::USaoAbilityTask_WatchSwingGesture(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bTickingTask = true;
}

USaoAbilityTask_WatchSwingGesture* USaoAbilityTask_WatchSwingGesture::WatchSwingGesture(
	UGameplayAbility* OwningAbility, const FSaoSkillSettings& InSettings)
{
	USaoAbilityTask_WatchSwingGesture* Task = NewAbilityTask<USaoAbilityTask_WatchSwingGesture>(OwningAbility);
	Task->Settings = InSettings;
	return Task;
}

void USaoAbilityTask_WatchSwingGesture::Activate()
{
	Super::Activate();

	const AActor* Avatar = Ability ? Ability->GetAvatarActorFromActorInfo() : nullptr;
	AActor* AvatarMutable = const_cast<AActor*>(Avatar);
	if (!AvatarMutable)
	{
		Fail(TEXT("у способности нет аватара"));
		return;
	}

	SlotComponent = AvatarMutable->FindComponentByClass<USaoMotionSlotComponent>();
	USaoMotionSlotComponent* Slots = SlotComponent.Get();
	if (!Slots || !Slots->GetWeapon())
	{
		Fail(TEXT("нет сенсора слотов или оружия"));
		return;
	}

	PrevTipPF = Slots->GetWeaponBladeTipInPlayerFrame();
	bHasPrevTip = true;
	Phase = EPhase::WaitSwing1;
	Stroke.Reset();
	FirstWindowElapsed = 0.0f;
	SecondGapElapsed = 0.0f;
}

bool USaoAbilityTask_WatchSwingGesture::AdvanceStroke(const FVector& StrokePrevTip, const FVector& TipPF, float DeltaTime,
	float TipSpeedCmS, const FVector& StepDelta, float StepDist, FVector& OutNetDelta, float& OutPathCm)
{
	const float MinSpeedCmS = FMath::Max(Settings.CrossSwingMinSpeedMps, 0.1f) * 100.0f;
	const float RechamberSpeedCmS = FMath::Max(Settings.CrossSwingRechamberSpeedMps, 0.05f) * 100.0f;

	if (!Stroke.bActive)
	{
		// Взмах начинается, когда кончик меча идёт сверху вниз достаточно быстро.
		if (TipSpeedCmS < MinSpeedCmS || StepDelta.Z >= -0.5)
		{
			return false;
		}

		Stroke.bActive = true;
		Stroke.StartPF = StrokePrevTip;
		Stroke.PathLengthCm = 0.0f;
		Stroke.MinZ = StrokePrevTip.Z;
		Stroke.LowSpeedSec = 0.0f;
	}

	// Заметный подъём вверх (взвод) прерывает незаконченный нисходящий замах.
	if (StepDelta.Z > 4.0 || (TipPF.Z - Stroke.MinZ) > 12.0)
	{
		Stroke.Reset();
		return false;
	}

	Stroke.PathLengthCm += StepDist;
	Stroke.MinZ = FMath::Min(Stroke.MinZ, TipPF.Z);
	Stroke.LowSpeedSec = (TipSpeedCmS < RechamberSpeedCmS) ? (Stroke.LowSpeedSec + DeltaTime) : 0.0f;

	if (Stroke.LowSpeedSec > 0.14f)
	{
		Stroke.Reset();
		return false;
	}

	OutNetDelta = TipPF - Stroke.StartPF;
	OutPathCm = Stroke.PathLengthCm;
	return true;
}

void USaoAbilityTask_WatchSwingGesture::TickTask(float DeltaTime)
{
	Super::TickTask(DeltaTime);

	if (IsFinished() || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	USaoMotionSlotComponent* Slots = SlotComponent.Get();
	const ASaoWeaponActor* WeaponActor = Slots ? Slots->GetWeapon() : nullptr;
	if (!Slots || !WeaponActor || !WeaponActor->IsHeld())
	{
		Fail(TEXT("меч выпущен из руки"));
		return;
	}

	if (!Slots->IsWeaponTriggerHeld())
	{
		Fail(TEXT("курок отпущен до завершения двух взмахов"));
		return;
	}

	const FVector TipPF = Slots->GetWeaponBladeTipInPlayerFrame();
	if (!bHasPrevTip)
	{
		PrevTipPF = TipPF;
		bHasPrevTip = true;
		return;
	}

	const FVector StepDelta = TipPF - PrevTipPF;
	const float StepDist = static_cast<float>(StepDelta.Size());
	const float TipSpeedCmS = StepDist / DeltaTime;
	const FVector PrevSnapshot = PrevTipPF;
	PrevTipPF = TipPF;

	const float MinPathCm = FMath::Max(Settings.CrossSwingMinPathCm, 10.0f);
	const float MinDropCm = FMath::Max(Settings.CrossSwingMinDropCm, 5.0f);
	const float MinHorizCm = FMath::Max(Settings.CrossSwingMinHorizCm, 5.0f);
	const float RechamberSpeedCmS = FMath::Max(Settings.CrossSwingRechamberSpeedMps, 0.05f) * 100.0f;

	if (Phase == EPhase::WaitSwing1)
	{
		FirstWindowElapsed += DeltaTime;
		if (FirstWindowElapsed > Settings.CrossStrikeWindowSeconds)
		{
			Fail(TEXT("истекло окно первого диагонального взмаха"));
			return;
		}

		FVector NetDelta = FVector::ZeroVector;
		float PathCm = 0.0f;
		if (AdvanceStroke(PrevSnapshot, TipPF, DeltaTime, TipSpeedCmS, StepDelta, StepDist, NetDelta, PathCm))
		{
			const bool bDownOk = NetDelta.Z <= -MinDropCm;
			const bool bHorizOk = FMath::Abs(NetDelta.Y) >= MinHorizCm;
			const bool bPathOk = PathCm >= MinPathCm;

			if (bDownOk && bHorizOk && bPathOk)
			{
				Swing1SignY = (NetDelta.Y >= 0.0) ? 1.0f : -1.0f;
				Swing1DirYZ = FVector2D(static_cast<float>(NetDelta.Y), static_cast<float>(NetDelta.Z)).GetSafeNormal();
				Swing1PathCm = PathCm;

				UE_LOG(LogSaoSwingGesture, Log,
					TEXT("Двойной удар взмах 1/2: путь=%.1f см (>=%.0f), dY=%.1f, dZ=%.1f"),
					Swing1PathCm, MinPathCm, NetDelta.Y, NetDelta.Z);

				if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
				{
					Audio->PlaySfx(ESaoSound::SkillReady, 0.7f, 0.03f);
				}

				Stroke.Reset();
				SecondGapElapsed = 0.0f;
				Phase = EPhase::Rechamber;
			}
		}
		return;
	}

	SecondGapElapsed += DeltaTime;
	if (SecondGapElapsed > Settings.CrossSwingMaxGapSec)
	{
		Fail(TEXT("истекло окно второго (отзеркаленного) взмаха"));
		return;
	}

	if (Phase == EPhase::Rechamber)
	{
		// Разделяем первый и второй взмах: кончик либо поднялся для замаха, либо притормозил, либо сменил сторону Y.
		const bool bLifted = StepDelta.Z > 0.5;
		const bool bSlowed = TipSpeedCmS < RechamberSpeedCmS;
		const bool bReversedHoriz = (StepDelta.Y * Swing1SignY) < -2.0;

		if (bLifted || bSlowed || bReversedHoriz)
		{
			Phase = EPhase::WaitSwing2;
			Stroke.Reset();
		}
		return;
	}

	// Phase == EPhase::WaitSwing2: второй взмах должен пройти >= 0.7 м сверху вниз и зеркально по Y.
	FVector NetDelta = FVector::ZeroVector;
	float PathCm = 0.0f;
	if (AdvanceStroke(PrevSnapshot, TipPF, DeltaTime, TipSpeedCmS, StepDelta, StepDist, NetDelta, PathCm))
	{
		const bool bDownOk = NetDelta.Z <= -MinDropCm;
		const bool bMirroredOk = (static_cast<float>(NetDelta.Y) * Swing1SignY) <= -MinHorizCm;
		const bool bPathOk = PathCm >= MinPathCm;

		if (bDownOk && bMirroredOk && bPathOk)
		{
			const FVector2D Swing2DirYZ = FVector2D(static_cast<float>(NetDelta.Y), static_cast<float>(NetDelta.Z)).GetSafeNormal();
			if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
			{
				Audio->PlaySfx(ESaoSound::SkillReady, 0.85f, 0.03f);
			}

			UE_LOG(LogSaoSwingGesture, Log,
				TEXT("Двойной удар взмах 2/2 (отзеркален): путь=%.1f см (>=%.0f), dY=%.1f, dZ=%.1f"),
				PathCm, MinPathCm, NetDelta.Y, NetDelta.Z);

			OnSwingsCompleted.ExecuteIfBound(Swing1DirYZ, Swing2DirYZ, Swing1PathCm, PathCm);
			EndTask();
		}
	}
}

void USaoAbilityTask_WatchSwingGesture::Fail(const FString& Reason)
{
	OnSwingsFailed.ExecuteIfBound(Reason);
	EndTask();
}
