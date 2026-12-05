// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Logging/LogMacros.h"

/**
 * Единая категория лога проекта (LogSaoVR).
 *
 * Раньше она определялась статически внутри VRPlayerPawn.cpp, но код пешки
 * разнесён по компонентам, и строки лога должны остаться в прежней категории:
 * по ним смотрят и люди, и playtest-сценарии.
 */
DECLARE_LOG_CATEGORY_EXTERN(LogSaoVR, Log, All);