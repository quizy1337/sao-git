// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoAbilityTask_RootMotionDash.h"

#include "Abilities/GameplayAbility.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoDashTask, Log, All);

USaoAbilityTask_RootMotionDash::USaoAbilityTask_RootMotionDash(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bTickingTask = true;
}

USaoAbilityTask_RootMotionDash* USaoAbilityTask_RootMotionDash::DashTo(UGameplayAbility* OwningAbility, const FVector& InTargetLocation, float InDuration)
{
	USaoAbilityTask_RootMotionDash* Task = NewAbilityTask<USaoAbilityTask_RootMotionDash>(OwningAbility);
	Task->TargetLocation = InTargetLocation;
	Task->Duration = FMath::Max(InDuration, 0.001f);
	return Task;
}

void USaoAbilityTask_RootMotionDash::Activate()
{
	Super::Activate();

	Character = Cast<ACharacter>(GetAvatarActor());
	if (!Character.IsValid())
	{
		UE_LOG(LogSaoDashTask, Warning, TEXT("Рывок: аватар не ACharacter"));
		FinishDash(false);
		return;
	}

	UCharacterMovementComponent* Move = Character->GetCharacterMovement();
	if (!Move)
	{
		FinishDash(false);
		return;
	}

	StartLocation = Character->GetActorLocation();

	TSharedPtr<FRootMotionSource_MoveToForce> Source = MakeShared<FRootMotionSource_MoveToForce>();
	Source->InstanceName = FName(TEXT("SaoLunge"));
	Source->Duration = Duration;
	Source->StartLocation = StartLocation;
	Source->TargetLocation = TargetLocation;
	// Скорость не ограничиваем: 5 м за 0.083 с — это и есть 60 м/с.
	Source->bRestrictSpeedToExpected = false;

	// Главное требование: остановиться точно в точке, без «проезда по инерции».
	Source->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
	Source->FinishVelocityParams.SetVelocity = FVector::ZeroVector;
	Source->FinishVelocityParams.ClampVelocity = 0.0f;

	RootMotionSourceID = Move->ApplyRootMotionSource(Source);
	bApplied = RootMotionSourceID != 0;

	UE_LOG(LogSaoDashTask, Log, TEXT("Рывок: %.0f см за %.3f с (старт %s -> цель %s), source id %u"),
		FVector::Dist2D(StartLocation, TargetLocation), Duration, *StartLocation.ToCompactString(),
		*TargetLocation.ToCompactString(), RootMotionSourceID);
}

void USaoAbilityTask_RootMotionDash::TickTask(float DeltaTime)
{
	Super::TickTask(DeltaTime);

	if (IsFinished() || bFinished)
	{
		return;
	}

	Elapsed += DeltaTime;
	if (Elapsed < Duration)
	{
		return;
	}

	UCharacterMovementComponent* Move = Character.IsValid() ? Character->GetCharacterMovement() : nullptr;
	const bool bSourceActive = Move && Move->GetRootMotionSourceByID(RootMotionSourceID).IsValid();

	// Ждём, пока источник отработает сам (дадим кадр-другой), но не бесконечно.
	if (!bSourceActive || Elapsed >= Duration + 0.2f)
	{
		FinishDash(false);
	}
}

void USaoAbilityTask_RootMotionDash::FinishDash(bool bRemoveSource)
{
	if (bFinished)
	{
		return;
	}
	bFinished = true;

	if (Character.IsValid())
	{
		if (UCharacterMovementComponent* Move = Character->GetCharacterMovement())
		{
			if (bRemoveSource && bApplied)
			{
				Move->RemoveRootMotionSourceByID(RootMotionSourceID);
			}

			// Жёсткая остановка: никакой инерции после рывка.
			Move->StopMovementImmediately();
		}
	}

	OnDashFinished.ExecuteIfBound();
	EndTask();
}

void USaoAbilityTask_RootMotionDash::OnDestroy(bool bAbilityIsEnding)
{
	// Отмену (способность прервали) тоже нужно убрать за собой, иначе источник
	// root motion продолжит тащить персонажа уже без скилла.
	if (!bFinished)
	{
		bFinished = true;
		if (Character.IsValid())
		{
			if (UCharacterMovementComponent* Move = Character->GetCharacterMovement())
			{
				if (bApplied)
				{
					Move->RemoveRootMotionSourceByID(RootMotionSourceID);
				}
				Move->StopMovementImmediately();
			}
		}
	}

	Super::OnDestroy(bAbilityIsEnding);
}

float USaoAbilityTask_RootMotionDash::GetTravelledDistance() const
{
	if (!Character.IsValid())
	{
		return 0.0f;
	}

	return static_cast<float>(FVector::Dist2D(Character->GetActorLocation(), StartLocation));
}