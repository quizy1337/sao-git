// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Math/Vector2D.h"
#include "SaoMenuTypes.generated.h"

class UCurveFloat;

/** One menu entry, top to bottom (mirrors the video: avatar, friends, chat, profile, settings). */
UENUM(BlueprintType)
enum class ESaoMenuItem : uint8
{
	Avatar = 0,
	Friends = 1,
	Chat = 2,
	Profile = 3,
	Settings = 4
};

/**
 * Every timing/shape knob of the cascade, so the animation stays data-driven.
 *
 * Curves are optional: when a curve asset is assigned it *replaces* the analytic
 * fallback for that channel, otherwise the built-in defaults below are used.
 * The actor fills the three curves with sensible keys if nothing is assigned,
 * so the "data" still lives in a curve (UCurveFloat) and not in code paths.
 */
USTRUCT(BlueprintType)
struct FSaoMenuAnimParams
{
	GENERATED_BODY()

	/** Delay between two buttons of the cascade, seconds. Video: ~90 ms. */
	UPROPERTY(EditAnywhere, Category = "Cascade", meta = (ClampMin = "0.0", ClampMax = "0.3"))
	float StaggerSeconds = 0.09f;

	/** One button's pop-in length, seconds. */
	UPROPERTY(EditAnywhere, Category = "Cascade", meta = (ClampMin = "0.05"))
	float PopDurationSeconds = 0.50f;

	/** Glow flash decay after a pop, seconds. */
	UPROPERTY(EditAnywhere, Category = "Cascade", meta = (ClampMin = "0.05"))
	float GlowFlashSeconds = 0.30f;

	/** One button's pop-out length when closing, seconds. */
	UPROPERTY(EditAnywhere, Category = "Cascade", meta = (ClampMin = "0.02"))
	float CloseDurationSeconds = 0.24f;

	/** Stagger used by the reverse (closing) cascade, seconds. */
	UPROPERTY(EditAnywhere, Category = "Cascade", meta = (ClampMin = "0.0", ClampMax = "0.2"))
	float CloseStaggerSeconds = 0.05f;

	/** Scale the disc starts at when it pops in (0..1). */
	UPROPERTY(EditAnywhere, Category = "Cascade", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float PopStartScale = 0.55f;

	/** Hover/press colour blend-in time, seconds. */
	UPROPERTY(EditAnywhere, Category = "Touch", meta = (ClampMin = "0.0"))
	float PressInSeconds = 0.05f;

	/** Amber trail decay after the fingertip leaves the disc, seconds. */
	UPROPERTY(EditAnywhere, Category = "Touch", meta = (ClampMin = "0.0"))
	float PressOutSeconds = 0.20f;

	/** How far a pressed disc shrinks (1.0 = no shrink). */
	UPROPERTY(EditAnywhere, Category = "Touch", meta = (ClampMin = "0.7", ClampMax = "1.0"))
	float PressScale = 0.94f;

	/** Idle float amplitude in millimetres (menu plane px == mm). */
	UPROPERTY(EditAnywhere, Category = "Idle", meta = (ClampMin = "0.0", ClampMax = "10.0"))
	float IdleFloatMm = 1.6f;

	/** Idle float speed, Hz. */
	UPROPERTY(EditAnywhere, Category = "Idle", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float IdleFrequencyHz = 0.28f;

	/** Idle glow breathing, fraction of the steady glow. */
	UPROPERTY(EditAnywhere, Category = "Idle", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float IdleGlowPulse = 0.10f;

	/** Steady glow alpha once the cascade has settled. */
	UPROPERTY(EditAnywhere, Category = "Glow", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SteadyGlowAlpha = 0.34f;

	/** Extra glow while the fingertip presses the disc. */
	UPROPERTY(EditAnywhere, Category = "Glow", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PressGlowBoost = 0.30f;

	/** Scale of the glow quad relative to the disc quad. */
	UPROPERTY(EditAnywhere, Category = "Glow", meta = (ClampMin = "1.0", ClampMax = "3.0"))
	float GlowScale = 1.55f;

	/** Alpha ramp during a pop (x = normalised time). */
	UPROPERTY(EditAnywhere, Category = "Curves")
	TObjectPtr<UCurveFloat> PopAlphaCurve = nullptr;

	/** Scale ramp during a pop (x = normalised time, y = scale multiplier). */
	UPROPERTY(EditAnywhere, Category = "Curves")
	TObjectPtr<UCurveFloat> PopScaleCurve = nullptr;

	/** Extra glow during a pop (x = normalised time, y = 1..0 flash). */
	UPROPERTY(EditAnywhere, Category = "Curves")
	TObjectPtr<UCurveFloat> GlowFlashCurve = nullptr;
};

/**
 * Geometry of the menu plane in "menu px", where 1 px == 1 mm on the plane.
 * Shared by the widget (painting) and the actor (fingertip hit test), so the
 * touch area can never drift away from the drawn disc.
 */
struct FSaoMenuLayout
{
	static constexpr float CanvasW = 2048.0f;
	static constexpr float CanvasH = 1024.0f;

	/** Quad edge of one disc. The drawn disc fills ~84 % of it (art has margin). */
	static constexpr float DiscPx = 191.0f;

	/** Vertical distance between two disc centres (video: pitch/diameter ~ 1.12). */
	static constexpr float PitchPx = 202.0f;

	/** Radius of the visible disc, used for the fingertip hit test. */
	static constexpr float DiscRadiusPx = 80.0f;

	/** Glyph quad edge relative to the disc quad (glyph art has an 84 % ink box). */
	static constexpr float GlyphQuadRatio = 0.60f;

	static constexpr int32 ButtonCount = 5;

	static constexpr float LabelW = 190.0f;
	static constexpr float LabelH = 35.0f;
	static constexpr float LabelCX = 419.0f;
	static constexpr float LabelCY = 934.0f;

	/** Centre of button Index (0 = top) in menu px. */
	static FVector2f ButtonCenter(int32 Index)
	{
		return FVector2f(CanvasW * 0.5f, CanvasH * 0.5f + (Index - 2) * PitchPx);
	}
};