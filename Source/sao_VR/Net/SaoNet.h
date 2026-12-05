// Copyright Epic Games, Inc. All Rights Reserved.
//
// Сетевые точки входа модуля: чей это актор и авторитетен ли мир.
// Единая замена «первому PC в мире» по коду проекта: «первый контроллер мира»
// и «контроллер, которому принадлежит актор» — разные вопросы.

#pragma once

#include "CoreMinimal.h"

class AActor;
class APlayerController;

namespace SaoNet
{
	/** PC, владеющий этим актором (пешка -> контроллер). nullptr, если контроллера нет. */
	SAO_VR_API APlayerController* GetOwningPlayerController(const AActor* Actor);

	/** Локальный PC в мире (игрок 0). Никогда не nullptr в игре, nullptr вне мира. */
	SAO_VR_API APlayerController* GetLocalPlayerController(const UObject* WorldContext);

	/** true, если этот мир авторитетен (standalone/listen server). */
	SAO_VR_API bool IsAuthority(const UObject* WorldContext);
}