// Copyright Epic Games, Inc. All Rights Reserved.
//
// Общие типы кабана SAO (Frenzy Boar).
//
// Почему отдельный заголовок, а не «всё в персонаже»: состояния FSM нужны сразу
// трём местам — персонажу (поза замаха), контроллеру-мозгу (переходы) и будущим
// отладочным командам. Держать их в .h персонажа значило бы тянуть тяжёлый
// GameFramework заголовок в контроллер, которому нужен только enum.

#pragma once

#include "CoreMinimal.h"

#include "SaoBoarTypes.generated.h"

/** Состояние FSM кабана. BehaviorTree нет намеренно: логика на 6 состояний. */
UENUM(BlueprintType)
enum class ESaoBoarState : uint8
{
	/** Стоит, вертит головой. Самая дешёвая ветка. */
	Idle		UMETA(DisplayName = "Стоит"),
	/** Идёт по точкам вокруг точки спавна. */
	Patrol		UMETA(DisplayName = "Патруль"),
	/** Бежит к игроку. */
	Chase		UMETA(DisplayName = "Погоня"),
	/** Замах -> удар -> кулдаун. Движения в этом состоянии нет. */
	Attack		UMETA(DisplayName = "Атака"),
	/** Возврат к точке спавна после потери цели. */
	Return		UMETA(DisplayName = "Возврат"),
	/** Мёртв: до респавна не тикает и не кусается. */
	Dead		UMETA(DisplayName = "Мёртв")
};

/** Категория лога кабана: единая на все файлы Boar/. */
SAO_VR_API DECLARE_LOG_CATEGORY_EXTERN(LogSaoBoar, Log, All);