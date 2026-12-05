// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Logging/LogMacros.h"

/**
 * Общие категории логов проекта SAO VR.
 *
 * Главная категория LogSaoVR объявлена в SaoVRLog.h и определена в sao_VR.cpp.
 * Локальные категории подсистем (LogSaoBoar, LogSaoBladeHit, LogSaoMotionSlot,
 * LogSaoTarget, LogSaoHealthBelt, LogSaoMenu, LogSaoHostility, LogSaoHealth и др.)
 * сохранены в своих модулях, чтобы не ломать существующие фильтры и playtest-сценарии.
 *
 * Здесь объявлены общие категории для подсистем, которые раньше писали в LogSaoVR
 * или не имели собственной категории.
 */

DECLARE_LOG_CATEGORY_EXTERN(LogSaoLog, Log, All);         // сама система логирования (ротация, троттлинг, самотест)
DECLARE_LOG_CATEGORY_EXTERN(LogSaoGameMode, Log, All);    // жизненный цикл GameMode, спавн игрока, старт уровня
DECLARE_LOG_CATEGORY_EXTERN(LogSaoHUD, Log, All);         // world-space HUD, плавание, смена цвета HP
DECLARE_LOG_CATEGORY_EXTERN(LogSaoInput, Log, All);       // EnhancedInput, стики, грип/триггер, кнопки
DECLARE_LOG_CATEGORY_EXTERN(LogSaoHands, Log, All);       // кисти шаблона, поза AnimBP, процедурный грип, упор в меню
DECLARE_LOG_CATEGORY_EXTERN(LogSaoLocomotion, Log, All);  // ходьба, поворот, прыжок, телеметрия движения
DECLARE_LOG_CATEGORY_EXTERN(LogSaoDeath, Log, All);       // смерть игрока, осколки, возрождение
DECLARE_LOG_CATEGORY_EXTERN(LogSaoSkyDome, Log, All);     // купол неба
DECLARE_LOG_CATEGORY_EXTERN(LogSaoNetwork, Log, All);     // сетевой слой (заготовка)
