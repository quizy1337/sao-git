// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoCrossStrikeAbility.h"

#include "Abilities/GameplayAbilityTypes.h"
#include "Skills/SaoAbilityTask_WatchSwingGesture.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoSkillTags.h"
#include "Skills/SaoSkillTypes.h"
#include "Skills/SaoWeaponActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoCrossStrike, Log, All);

USaoCrossStrikeAbility::USaoCrossStrikeAbility()
{
	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(SaoSkillTags::Ability_CrossStrike);
	SetAssetTags(AssetTags);

	ActivationOwnedTags.AddTag(SaoSkillTags::Ability_CrossStrike);
	ActivationOwnedTags.AddTag(SaoSkillTags::State_CrossArmed);
	ActivationBlockedTags.AddTag(SaoSkillTags::Ability_CrossStrike);
	ActivationBlockedTags.AddTag(SaoSkillTags::Ability_Lunge);

	ActivationRequiredTags.AddTag(SaoSkillTags::State_Armed);
	ActivationRequiredTags.AddTag(SaoSkillTags::State_Skill_CrossStrike);

	FAbilityTriggerData Trigger;
	Trigger.TriggerTag = SaoSkillTags::Event_CrossStrikeArmed;
	Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
	AbilityTriggers.Add(Trigger);
}

void USaoCrossStrikeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndSkillAbility(/*bWasCancelled=*/true);
		return;
	}

	USaoSkillComponent* Skills = GetSkillComponent();
	ASaoWeaponActor* WeaponActor = GetWeapon();
	if (!Skills || !WeaponActor || !WeaponActor->IsHeld())
	{
		UE_LOG(LogSaoCrossStrike, Warning, TEXT("Двойной удар: нет компонента скиллов или оружия"));
		SetArmedState(false);
		EndSkillAbility(/*bWasCancelled=*/true);
		return;
	}

	if (!IsTriggerHeld())
	{
		QuietReset(TEXT("курок отпущен при взводе"));
		return;
	}

	bCompletedSwings = false;
	const FSaoSkillSettings& SkillSettings = GetSettings();

	WeaponActor->SetIgnitionColor(SkillSettings.CrossGlowColor);
	WeaponActor->SetIgnition(1.0f);

	UE_LOG(LogSaoCrossStrike, Log,
		TEXT("Двойной удар взведён: ждём 2 зеркальных диагональных взмаха сверху вниз (ход кончика >= %.0f см, курок зажат)"),
		SkillSettings.CrossSwingMinPathCm);

	GestureTask = USaoAbilityTask_WatchSwingGesture::WatchSwingGesture(this, SkillSettings);
	GestureTask->OnSwingsCompleted.BindUObject(this, &USaoCrossStrikeAbility::HandleSwingsCompleted);
	GestureTask->OnSwingsFailed.BindUObject(this, &USaoCrossStrikeAbility::HandleSwingsFailed);
	GestureTask->ReadyForActivation();
}

void USaoCrossStrikeAbility::HandleSwingsCompleted(const FVector2D& Swing1DirYZ, const FVector2D& Swing2DirYZ,
	float Swing1PathCm, float Swing2PathCm)
{
	bCompletedSwings = true;

	USaoSkillComponent* Skills = GetSkillComponent();
	const FSaoSkillSettings& SkillSettings = GetSettings();

	if (Skills)
	{
		Skills->LaunchCrossStrikeWaves(Swing1DirYZ, Swing2DirYZ);
	}

	UE_LOG(LogSaoCrossStrike, Log,
		TEXT("ДВОЙНОЙ УДАР АКТИВИРОВАН: взмах1=%.1f см, взмах2=%.1f см — полоска 1 сейчас, полоска 2 через %.0f мс (урон %.0f%%/волна)"),
		Swing1PathCm, Swing2PathCm,
		SkillSettings.CrossWaveSecondDelaySec * 1000.0f,
		SkillSettings.CrossStrikeDamageMultiplier * 100.0f);

	if (ASaoWeaponActor* LitWeapon = GetWeapon())
	{
		LitWeapon->FadeIgnitionOutDelayed(
			SkillSettings.CrossWaveSecondDelaySec + SkillSettings.CrossWaveDurationSeconds,
			SkillSettings.IgnitionFadeOutTime);
	}

	SetArmedState(false);
	EndSkillAbility(/*bWasCancelled=*/false);
}

void USaoCrossStrikeAbility::HandleSwingsFailed(const FString& Reason)
{
	QuietReset(Reason.IsEmpty() ? TEXT("два диагональных взмаха не выполнены") : Reason);
}

void USaoCrossStrikeAbility::QuietReset(const FString& Reason)
{
	UE_LOG(LogSaoCrossStrike, Log, TEXT("Двойной удар отказ: %s — сброс без волн и урона"), *Reason);

	if (USaoSkillComponent* Skills = GetSkillComponent())
	{
		Skills->RecordCrossStrikeRefusal(Reason);
	}

	if (ASaoWeaponActor* WeaponActor = GetWeapon())
	{
		WeaponActor->FadeIgnitionOut(GetSettings().IgnitionFadeOutTime);
	}

	SetArmedState(false);
	EndSkillAbility(/*bWasCancelled=*/true);
}

void USaoCrossStrikeAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (GestureTask)
	{
		GestureTask->EndTask();
		GestureTask = nullptr;
	}

	if (!bCompletedSwings)
	{
		SetArmedState(false);
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
