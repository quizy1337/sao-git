// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UTexture2D;

/**
 * Procedurally generated menu art.
 *
 * The disc and its halo are painted in code (no imported bitmap, no engine
 * primitive): a soft-edged circle with a subtle radial gradient and a brighter
 * inner rim. Both are pure white so the widget can tint them - white in the
 * idle state, amber while a fingertip presses the disc.
 */
namespace SaoMenuArt
{
	/** Soft-edged disc with a light inner rim. White, so it can be tinted. */
	SAO_VR_API UTexture2D* MakeDiscTexture(UObject* Outer, int32 Size = 512);

	/**
	 * Halo that sits behind the disc. DiscEdgeRatio is where the disc's edge
	 * falls inside this texture (radius in 0..1 of the half size).
	 */
	SAO_VR_API UTexture2D* MakeGlowTexture(UObject* Outer, int32 Size = 512, float DiscEdgeRatio = 0.645f);
}