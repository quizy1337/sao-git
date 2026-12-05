// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Styling/SlateBrush.h"
#include "SaoMenuTypes.h"
#include "SaoVRMenuWidget.generated.h"

class UTexture2D;

/**
 * The VR menu, painted directly in Slate by NativePaint.
 *
 * Why no UMG tree: the cascade needs per-button sub-frame alpha *and* scale on
 * the same quad, plus a separate additive-looking glow pass. Drawing four boxes
 * per button from one paint call is both cheaper and more precise than nesting
 * UMG widgets, and it keeps the whole menu asset-free (textures only).
 *
 * Coordinate space: the widget is painted into a 2048x1024 "menu px" canvas
 * where 1 px == 1 mm on the plane, and the widget component is scaled so that
 * holds in world space. The actor uses the very same FSaoMenuLayout to hit-test
 * fingertips, so the touch area cannot drift from the drawn disc.
 */
UCLASS()
class SAO_VR_API USaoVRMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/**
	 * @param InGlyphs  five white-on-transparent glyphs (avatar, friends, chat, pin, gear)
	 * @param InDisc    procedural white disc, tinted white/amber by the widget
	 * @param InGlow    procedural white halo behind the disc
	 * @param InLabel   baked "SAO MENU // v1" label
	 */
	void SetArt(const TArray<UTexture2D*>& InGlyphs, UTexture2D* InDisc, UTexture2D* InGlow, UTexture2D* InLabel);

	void SetAnimParams(const FSaoMenuAnimParams& InParams) { Anim = InParams; }
	const FSaoMenuAnimParams& GetAnimParams() const { return Anim; }

	/** Starts the top-to-bottom cascade from a fully closed state. */
	void BeginCascadeOpen();
	/** Starts the reverse (bottom-to-top) cascade. */
	void BeginCascadeClose();
	/** Advances the cascade / idle / press blending. */
	void Advance(float DeltaSeconds);

	/** Bit N set == fingertip is physically on disc N this frame. */
	void SetPressedMask(int32 Mask) { PressTargetMask = Mask; }
	int32 GetPressedMask() const { return PressTargetMask; }

	bool IsOpening() const { return State == ESaoMenuState::Opening; }
	bool IsClosing() const { return State == ESaoMenuState::Closing; }
	bool IsOpen() const { return State == ESaoMenuState::Open; }
	bool IsClosed() const { return State == ESaoMenuState::Closed; }

	/** True once the reverse cascade has fully played out. */
	bool IsCloseCascadeFinished() const;
	/** Snaps to the closed state (used after the close cascade ends). */
	void ForceClosed();

	/** Total cascade-open length, seconds (used for logs/verification). */
	float GetOpenCascadeDuration() const;
	/** Total reverse-cascade length, seconds. */
	float GetCloseCascadeDuration() const;

	static const TCHAR* GetItemName(int32 Index);

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	enum class ESaoMenuState : uint8
	{
		Closed,
		Opening,
		Open,
		Closing
	};

	struct FButtonPose
	{
		float Alpha = 0.0f;
		float Scale = 1.0f;
		float Glow = 0.0f;
		float Press = 0.0f;
	};

	/** One button's pose at the current animation time. */
	FButtonPose EvaluateButton(int32 Index) const;
	float EvaluateLabelAlpha() const;

	UPROPERTY()
	TArray<TObjectPtr<UTexture2D>> Glyphs;

	UPROPERTY()
	TObjectPtr<UTexture2D> DiscTexture = nullptr;

	UPROPERTY()
	TObjectPtr<UTexture2D> GlowTexture = nullptr;

	UPROPERTY()
	TObjectPtr<UTexture2D> LabelTexture = nullptr;

	UPROPERTY()
	FSaoMenuAnimParams Anim;

	FSlateBrush GlyphBrushes[FSaoMenuLayout::ButtonCount];
	FSlateBrush DiscBrush;
	FSlateBrush GlowBrush;
	FSlateBrush LabelBrush;

	ESaoMenuState State = ESaoMenuState::Closed;
	float AnimTime = 0.0f;
	float LabelAnimTime = 0.0f;
	float PressBlend[FSaoMenuLayout::ButtonCount] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
	int32 PressTargetMask = 0;

	/** Builds one quad brush from a texture. */
	static void InitBrush(FSlateBrush& Brush, UTexture2D* Texture);
};