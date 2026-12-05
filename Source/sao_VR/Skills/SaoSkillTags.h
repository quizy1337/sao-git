// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "NativeGameplayTags.h"

/**
 * Нативные GameplayTag'и системы скиллов.
 *
 * Разделение по смыслу:
 *   Event_*   — FGameplayEventData (мост «сенсор / заряд» → GAS: HandleGameplayEvent);
 *   State_*   — «вольные» теги на ASC (AddLooseGameplayTag): текущее состояние скилла;
 *   Ability_* — ставится в SetAssetTags способности (блокировки/отмены).
 */
namespace SaoSkillTags
{
	/** Оружие вошло в активный motion-слот (с учётом зажатого курка). Триггер способности заряда. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_SlotEntered);

	/** Оружие вышло из слота. EventMagnitude = скорость оружия в момент выхода, см/с. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_SlotExited);

	/** Быстрый взмах заряженным оружием (Скилл 1 — Выпад). */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Swing);

	/** Заряд в слоте завершён. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Charged);

	/** Заряд в слоте 2-го скилла завершён: запуск отслеживания 2 диагональных взмахов. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_CrossStrikeArmed);

	/** Идёт заряд в слоте. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Charging);

	/** Скилл заряжен и ждёт выполнения жеста (с удержанным курком). */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Armed);

	/** Заряжен именно Скилл 1 (Выпад). */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Skill_Lunge);

	/** Заряжен именно Скилл 2 (Двойной удар). */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Skill_CrossStrike);

	/** Двойной удар взведён и ждёт двух диагональных взмахов. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_CrossArmed);

	/** Тег способности заряда. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Charge);

	/** Тег способности выпада. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Lunge);

	/** Тег способности двойного удара. */
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_CrossStrike);
}
