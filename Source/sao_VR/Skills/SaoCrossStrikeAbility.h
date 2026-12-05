// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Skills/SaoSkillAbilityBase.h"

#include "SaoCrossStrikeAbility.generated.h"

class USaoAbilityTask_WatchSwingGesture;

/**
 * Второй скилл: Двойной удар (два отзеркаленных диагональных взмаха >= 0.7 м с зажатым курком).
 *
 * Логика:
 *   1. Взводится событием Sao.Skill.CrossStrikeArmed после заряда в левом motion-слоте.
 *   2. Красит лезвие в синий (CrossGlowColor) и запускает USaoAbilityTask_WatchSwingGesture.
 *   3. Если выполнены два зеркальных диагональных взмаха сверху вниз (каждый >= 70 см по кончику меча)
 *      при удержанном курке — запускает пару закруглённых Niagara-полосок через
 *      USaoSkillComponent::LaunchCrossStrikeWaves (полоска 1 сразу, полоска 2 через 300 мс),
 *      каждая наносит 150% урона основного меча пролетающим целям.
 *   4. При отпускании курка или истечении окна — тихий сброс без волн и урона.
 */
UCLASS()
class SAO_VR_API USaoCrossStrikeAbility : public USaoSkillAbilityBase
{
	GENERATED_BODY()

public:
	USaoCrossStrikeAbility();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

private:
	void HandleSwingsCompleted(const FVector2D& Swing1DirYZ, const FVector2D& Swing2DirYZ,
		float Swing1PathCm, float Swing2PathCm);
	void HandleSwingsFailed(const FString& Reason);
	void QuietReset(const FString& Reason);

	UPROPERTY(Transient)
	TObjectPtr<USaoAbilityTask_WatchSwingGesture> GestureTask;

	bool bCompletedSwings = false;
};
