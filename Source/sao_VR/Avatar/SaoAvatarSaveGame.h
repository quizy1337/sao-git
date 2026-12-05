// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Avatar/SaoAvatarTypes.h"
#include "SaoAvatarSaveGame.generated.h"

/**
 * Локальный профиль внешности игрока.
 *
 * Почему SaveGame, а не ini: внешность меняется в игре (зеркало), а ini в
 * упакованной сборке читается из-под игры и не предназначен для записи.
 * Слот один: профиля персонажей пока нет, как и выбора игрока.
 */
UCLASS()
class SAO_VR_API USaoAvatarSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FSaoAvatarAppearance Appearance;

	/** Имя слота (одно на игрока). */
	static const TCHAR* SlotName() { return TEXT("SaoAvatarProfile"); }

	/** Индекс пользователя: 0 — единственный локальный игрок. */
	static int32 UserIndex() { return 0; }
};