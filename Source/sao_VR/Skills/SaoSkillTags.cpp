// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoSkillTags.h"

namespace SaoSkillTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_SlotEntered, "Sao.Skill.Slot.Entered", "Оружие вошло в motion-слот с зажатым курком: начинается заряд скилла.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_SlotExited, "Sao.Skill.Slot.Exited", "Оружие вышло из слота; EventMagnitude — скорость выхода в см/с.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Swing, "Sao.Skill.Swing", "Быстрый взмах заряженным оружием — триггер выпада.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Charged, "Sao.Skill.Charged", "Заряд скилла в слоте завершён.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_CrossStrikeArmed, "Sao.Skill.CrossStrikeArmed", "Заряд в слоте 2-го скилла завершён — ожидание двух диагональных взмахов.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Charging, "Sao.Skill.State.Charging", "Скилл заряжается в слоте.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Armed, "Sao.Skill.State.Armed", "Скилл заряжен и ждёт жеста активации.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Skill_Lunge, "Sao.Skill.State.Skill.Lunge", "Активен или заряжен Скилл 1 (Выпад).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Skill_CrossStrike, "Sao.Skill.State.Skill.CrossStrike", "Активен или заряжен Скилл 2 (Двойной удар).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_CrossArmed, "Sao.Skill.State.CrossArmed", "Двойной удар взведён и ждёт двух отзеркаленных диагональных взмахов.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Charge, "Sao.Ability.Charge", "Способность заряда скилла в motion-слоте.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Lunge, "Sao.Ability.Lunge", "Способность выпада с мечом.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_CrossStrike, "Sao.Ability.CrossStrike", "Способность двойного диагонального удара с серповидными волнами.");
}
