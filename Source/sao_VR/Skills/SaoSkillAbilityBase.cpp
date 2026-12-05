// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoSkillAbilityBase.h"

#include "AbilitySystemComponent.h"
#include "GameFramework/Actor.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoSkillTags.h"
#include "Skills/SaoWeaponActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoSkillAbility, Log, All);

USaoSkillAbilityBase::USaoSkillAbilityBase()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
	bServerRespectsRemoteAbilityCancellation = false;
}

USaoSkillComponent* USaoSkillAbilityBase::GetSkillComponent() const
{
	if (CachedSkillComponent.IsValid())
	{
		return CachedSkillComponent.Get();
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();
	USaoSkillComponent* Component = Avatar ? Avatar->FindComponentByClass<USaoSkillComponent>() : nullptr;
	CachedSkillComponent = Component;
	return Component;
}

ASaoWeaponActor* USaoSkillAbilityBase::GetWeapon() const
{
	const USaoSkillComponent* Skills = GetSkillComponent();
	return Skills ? Skills->GetWeapon() : nullptr;
}

const FSaoSkillSettings& USaoSkillAbilityBase::GetSettings() const
{
	static const FSaoSkillSettings Defaults;

	const USaoSkillComponent* Skills = GetSkillComponent();
	return Skills ? Skills->GetSettings() : Defaults;
}

void USaoSkillAbilityBase::EndSkillAbility(bool bWasCancelled)
{
	if (bIsAbilityEnding)
	{
		return;
	}

	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*bReplicateEndAbility=*/true, bWasCancelled);
}

void USaoSkillAbilityBase::SetArmedState(bool bArmed)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		return;
	}

	if (bArmed)
	{
		ASC->AddLooseGameplayTag(SaoSkillTags::State_Armed);
	}
	else
	{
		ASC->RemoveLooseGameplayTag(SaoSkillTags::State_Armed);
		ASC->RemoveLooseGameplayTag(SaoSkillTags::State_Skill_Lunge);
		ASC->RemoveLooseGameplayTag(SaoSkillTags::State_Skill_CrossStrike);
	}
}

bool USaoSkillAbilityBase::IsArmed() const
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	return ASC && ASC->HasMatchingGameplayTag(SaoSkillTags::State_Armed);
}

void USaoSkillAbilityBase::SetSkillIdentityTags(ESaoSlotSkill Skill, bool bActive)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		return;
	}

	ASC->RemoveLooseGameplayTag(SaoSkillTags::State_Skill_Lunge);
	ASC->RemoveLooseGameplayTag(SaoSkillTags::State_Skill_CrossStrike);

	if (!bActive)
	{
		return;
	}

	if (Skill == ESaoSlotSkill::Lunge)
	{
		ASC->AddLooseGameplayTag(SaoSkillTags::State_Skill_Lunge);
	}
	else if (Skill == ESaoSlotSkill::CrossStrike)
	{
		ASC->AddLooseGameplayTag(SaoSkillTags::State_Skill_CrossStrike);
	}
}

bool USaoSkillAbilityBase::IsTriggerHeld() const
{
	const USaoSkillComponent* Skills = GetSkillComponent();
	return Skills && Skills->IsWeaponTriggerHeld();
}

EControllerHand USaoSkillAbilityBase::ResolveHapticHand() const
{
	const ASaoWeaponActor* Weapon = GetWeapon();
	return (Weapon && Weapon->IsHeld()) ? Weapon->GetHeldHand() : HapticHand;
}

void USaoSkillAbilityBase::PlayHaptic(float Scale)
{
	USaoSkillComponent* Skills = GetSkillComponent();
	if (!Skills)
	{
		return;
	}

	Skills->PlayHaptic(ResolveHapticHand(), Scale);
}
