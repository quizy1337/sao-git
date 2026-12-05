// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoSwordLungeAbility.h"

#include "Abilities/GameplayAbilityTypes.h"
#include "AbilitySystemComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Skills/SaoAbilityTask_RootMotionDash.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoSkillTags.h"
#include "Skills/SaoSkillTypes.h"
#include "Skills/SaoWeaponActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoLunge, Log, All);

USaoSwordLungeAbility::USaoSwordLungeAbility()
{
	// Теги ассета задаём через SetAssetTags: публичное поле AbilityTags в 5.8 помечено deprecated.
	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(SaoSkillTags::Ability_Lunge);
	SetAssetTags(AssetTags);

	// Пока выпад активен, его тег висит на владельце — повторный запуск блокируется.
	ActivationOwnedTags.AddTag(SaoSkillTags::Ability_Lunge);
	ActivationBlockedTags.AddTag(SaoSkillTags::Ability_Lunge);

	// Выпад возможен только при заряженном именно 1-м скилле (Lunge).
	ActivationRequiredTags.AddTag(SaoSkillTags::State_Armed);
	ActivationRequiredTags.AddTag(SaoSkillTags::State_Skill_Lunge);

	FAbilityTriggerData Trigger;
	Trigger.TriggerTag = SaoSkillTags::Event_Swing;
	Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
	AbilityTriggers.Add(Trigger);
}

void USaoSwordLungeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndSkillAbility(/*bWasCancelled=*/true);
		return;
	}

	ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	ASaoWeaponActor* WeaponActor = GetWeapon();
	if (!Character || !WeaponActor)
	{
		UE_LOG(LogSaoLunge, Warning, TEXT("Выпад: нет персонажа (%s) или оружия (%s)"),
			Character ? TEXT("ok") : TEXT("null"), WeaponActor ? TEXT("ok") : TEXT("null"));
		SetArmedState(false);
		EndSkillAbility(true);
		return;
	}

	if (!IsTriggerHeld())
	{
		UE_LOG(LogSaoLunge, Log, TEXT("Выпад отменён: курок отпущен к моменту взмаха"));
		SetArmedState(false);
		WeaponActor->FadeIgnitionOut(GetSettings().IgnitionFadeOutTime);
		EndSkillAbility(true);
		return;
	}

	const FSaoSkillSettings& SkillSettings = GetSettings();

	// Заряд израсходован: второй раз без нового заряда в слоте не сработает.
	SetArmedState(false);

	USaoSkillComponent* Skills = GetSkillComponent();
	const FVector Forward = Skills ? Skills->GetPlayerForward() : Character->GetActorForwardVector();

	const FVector DashStart = Character->GetActorLocation();
	FVector DashTarget = DashStart + Forward * SkillSettings.LungeDistance;
	DashTarget.Z = DashStart.Z; // строго по горизонтали: не залезаем на ступеньки/вверх

	const float Speed = FMath::Max(SkillSettings.LungeSpeed, 1.0f);
	const float Duration = FMath::Max(SkillSettings.LungeDistance / Speed, 0.01f);

	UE_LOG(LogSaoLunge, Log, TEXT("ВЫПАД: %.0f см за %.3f с (%.0f см/с), хитбокс x%.2f"),
		SkillSettings.LungeDistance, Duration, Speed, SkillSettings.LungeHitboxWidthScale);

	// Хитбокс на выпаде шире — легче задеть противника на огромной скорости.
	// Первый скилл светится жёлтым: цвет ставим до SetIgnition, чтобы кадр старта
	// выпада не был белым (второй скилл — синий, см. USaoCrossStrikeAbility).
	WeaponActor->SetIgnitionColor(SkillSettings.LungeGlowColor);
	WeaponActor->SetIgnition(1.0f);
	WeaponActor->SetHitboxWidthScale(SkillSettings.LungeHitboxWidthScale);
	WeaponActor->ForceDamageEnabled(true);
	WeaponActor->SetDamageThresholds(SkillSettings.SwingTipSpeed);

	if (bDashPassesThroughPawns)
	{
		if (UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
		{
			SavedPawnResponse = Capsule->GetCollisionResponseToChannel(ECC_Pawn);
			Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
			bSavedPawnResponse = true;
		}
	}

	if (Skills)
	{
		Skills->PlaySound(Skills->GetDashSound(), 1.0f);
	}

	bDashActive = true;
	bRestored = false;

	DashTask = USaoAbilityTask_RootMotionDash::DashTo(this, DashTarget, Duration);
	DashTask->OnDashFinished.BindUObject(this, &USaoSwordLungeAbility::HandleDashFinished);
	DashTask->ReadyForActivation();
}

void USaoSwordLungeAbility::HandleDashFinished()
{
	if (DashTask)
	{
		LastDashDistance = DashTask->GetTravelledDistance();
	}

	UE_LOG(LogSaoLunge, Log, TEXT("Выпад завершён: пройдено %.1f см"), LastDashDistance);

	RestoreAfterDash();
	EndSkillAbility(/*bWasCancelled=*/false);
}

void USaoSwordLungeAbility::RestoreAfterDash()
{
	if (bRestored)
	{
		return;
	}
	bRestored = true;
	bDashActive = false;

	if (ASaoWeaponActor* WeaponActor = GetWeapon())
	{
		WeaponActor->ForceDamageEnabled(false);
		WeaponActor->SetHitboxWidthScale(1.0f);
		WeaponActor->FadeIgnitionOut(GetSettings().IgnitionFadeOutTime);
	}

	if (bSavedPawnResponse)
	{
		if (ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo()))
		{
			if (UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
			{
				Capsule->SetCollisionResponseToChannel(ECC_Pawn, SavedPawnResponse);
			}
		}
		bSavedPawnResponse = false;
	}
}

void USaoSwordLungeAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (DashTask)
	{
		DashTask->EndTask();
		DashTask = nullptr;
	}

	// Отмена (прервали способность) должна вернуть оружие и капсулу в обычное состояние.
	RestoreAfterDash();

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}