// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "InputCoreTypes.h"

#include "SaoSkillTypes.h"
#include "SaoSkillAbilityBase.generated.h"

class ASaoWeaponActor;
class USaoSkillComponent;

/**
 * Общий предок abilities системы скиллов.
 *
 * Даёт доступ к USaoSkillComponent, активному оружию, проверке курка и вольным тегам
 * состояния на ASC (Armed, Skill_Lunge, Skill_CrossStrike).
 */
UCLASS(Abstract)
class SAO_VR_API USaoSkillAbilityBase : public UGameplayAbility
{
	GENERATED_BODY()

public:
	USaoSkillAbilityBase();

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Skill")
	EControllerHand HapticHand = EControllerHand::Right;

protected:
	USaoSkillComponent* GetSkillComponent() const;
	ASaoWeaponActor* GetWeapon() const;

	/** Настройки из [SaoVR.Skills]; если компонента нет — дефолты структуры. */
	const FSaoSkillSettings& GetSettings() const;

	/** Завершить способность (с флагом «отменена»). */
	void EndSkillAbility(bool bWasCancelled);

	/** Вольный тег «скилл заряжен» на ASC. */
	void SetArmedState(bool bArmed);
	bool IsArmed() const;

	/** Установить или снять теги конкретного заряженного/активного скилла на ASC. */
	void SetSkillIdentityTags(ESaoSlotSkill Skill, bool bActive);

	/** Проверить, зажат ли сейчас курок ведущей руки. */
	bool IsTriggerHeld() const;

	/** Определить руку с оружием (или резервную HapticHand). */
	EControllerHand ResolveHapticHand() const;

	/** Вибрация в руку с оружием. */
	void PlayHaptic(float Scale);

private:
	mutable TWeakObjectPtr<USaoSkillComponent> CachedSkillComponent;
};
