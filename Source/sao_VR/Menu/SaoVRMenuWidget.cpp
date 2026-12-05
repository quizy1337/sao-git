// Copyright Epic Games, Inc. All Rights Reserved.

#include "SaoVRMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Curves/CurveFloat.h"
#include "Engine/Texture2D.h"
#include "Layout/Geometry.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/DrawElements.h"

#define LOCTEXT_NAMESPACE "SaoVRMenu"

namespace
{
	/** Draws one textured quad, positioning it by its top-left corner in local px. */
	void DrawQuad(FSlateWindowElementList& ElementList, int32 Layer, const FGeometry& Geometry,
		const FVector2f& TopLeft, const FVector2f& Size, const FSlateBrush* Brush, const FLinearColor& Tint)
	{
		const FPaintGeometry PaintGeometry = Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(1.0f, TopLeft));
		FSlateDrawElement::MakeBox(ElementList, static_cast<uint32>(Layer), PaintGeometry, Brush,
			ESlateDrawEffect::None, Tint);
	}

	float EaseOutBack(float T)
	{
		constexpr float C1 = 1.70158f;
		constexpr float C3 = C1 + 1.0f;
		const float P = T - 1.0f;
		return 1.0f + C3 * P * P * P + C1 * P * P;
	}

	float SmoothStep01(float T)
	{
		const float C = FMath::Clamp(T, 0.0f, 1.0f);
		return C * C * (3.0f - 2.0f * C);
	}
}

void USaoVRMenuWidget::InitBrush(FSlateBrush& Brush, UTexture2D* Texture)
{
	Brush = FSlateBrush();
	Brush.DrawAs = ESlateBrushDrawType::Image;
	Brush.TintColor = FSlateColor(FLinearColor::White);
	if (Texture)
	{
		Brush.SetResourceObject(Texture);
		Brush.ImageSize = FVector2f(Texture->GetSizeX(), Texture->GetSizeY());
	}
}

void USaoVRMenuWidget::SetArt(const TArray<UTexture2D*>& InGlyphs, UTexture2D* InDisc, UTexture2D* InGlow, UTexture2D* InLabel)
{
	Glyphs.Reset();

	for (int32 Index = 0; Index < FSaoMenuLayout::ButtonCount; ++Index)
	{
		UTexture2D* GlyphTex = InGlyphs.IsValidIndex(Index) ? InGlyphs[Index] : nullptr;
		Glyphs.Add(GlyphTex);
		InitBrush(GlyphBrushes[Index], GlyphTex);
	}

	DiscTexture = InDisc;
	GlowTexture = InGlow;
	LabelTexture = InLabel;
	InitBrush(DiscBrush, InDisc);
	InitBrush(GlowBrush, InGlow);
	InitBrush(LabelBrush, InLabel);
}

void USaoVRMenuWidget::BeginCascadeOpen()
{
	State = ESaoMenuState::Opening;
	AnimTime = 0.0f;
	PressTargetMask = 0;
	for (float& Blend : PressBlend)
	{
		Blend = 0.0f;
	}
}

void USaoVRMenuWidget::BeginCascadeClose()
{
	if (State == ESaoMenuState::Closed || State == ESaoMenuState::Closing)
	{
		return;
	}
	State = ESaoMenuState::Closing;
	AnimTime = 0.0f;
	PressTargetMask = 0;
}

void USaoVRMenuWidget::Advance(float DeltaSeconds)
{
	const float Dt = FMath::Max(DeltaSeconds, 0.0f);

	switch (State)
	{
	case ESaoMenuState::Opening:
	{
		AnimTime += Dt;
		if (AnimTime >= GetOpenCascadeDuration())
		{
			AnimTime = GetOpenCascadeDuration();
			State = ESaoMenuState::Open;
		}
		break;
	}
	case ESaoMenuState::Open:
	{
		AnimTime += Dt;
		break;
	}
	case ESaoMenuState::Closing:
	{
		AnimTime += Dt;
		break;
	}
	case ESaoMenuState::Closed:
	default:
		break;
	}

	// press / release blending (amber trail fades out, it never cuts)
	for (int32 Index = 0; Index < FSaoMenuLayout::ButtonCount; ++Index)
	{
		const bool bPressed = (PressTargetMask & (1 << Index)) != 0;
		const float Rate = bPressed ? Anim.PressInSeconds : Anim.PressOutSeconds;
		const float Step = (Rate > KINDA_SMALL_NUMBER) ? Dt / Rate : 1.0f;
		const float Target = bPressed ? 1.0f : 0.0f;
		PressBlend[Index] = FMath::Clamp(
			PressBlend[Index] + FMath::Sign(Target - PressBlend[Index]) * FMath::Min(Step, FMath::Abs(Target - PressBlend[Index])),
			0.0f, 1.0f);
	}

	LabelAnimTime = AnimTime;
}

float USaoVRMenuWidget::GetOpenCascadeDuration() const
{
	return (FSaoMenuLayout::ButtonCount - 1) * Anim.StaggerSeconds + Anim.PopDurationSeconds;
}

float USaoVRMenuWidget::GetCloseCascadeDuration() const
{
	return (FSaoMenuLayout::ButtonCount - 1) * Anim.CloseStaggerSeconds + Anim.CloseDurationSeconds;
}

bool USaoVRMenuWidget::IsCloseCascadeFinished() const
{
	return State == ESaoMenuState::Closing && AnimTime >= GetCloseCascadeDuration();
}

void USaoVRMenuWidget::ForceClosed()
{
	State = ESaoMenuState::Closed;
	AnimTime = 0.0f;
	PressTargetMask = 0;
	for (float& Blend : PressBlend)
	{
		Blend = 0.0f;
	}
}

USaoVRMenuWidget::FButtonPose USaoVRMenuWidget::EvaluateButton(int32 Index) const
{
	FButtonPose Pose;

	const float PopDuration = FMath::Max(Anim.PopDurationSeconds, KINDA_SMALL_NUMBER);
	const float CloseDuration = FMath::Max(Anim.CloseDurationSeconds, KINDA_SMALL_NUMBER);

	switch (State)
	{
	case ESaoMenuState::Opening:
	case ESaoMenuState::Open:
	{
		const float LocalT = FMath::Clamp((AnimTime - Index * Anim.StaggerSeconds) / PopDuration, 0.0f, 1.0f);
		Pose.Alpha = Anim.PopAlphaCurve
			? FMath::Clamp(Anim.PopAlphaCurve->GetFloatValue(LocalT), 0.0f, 1.0f)
			: SmoothStep01(LocalT / 0.38f);

		const float Scale01 = Anim.PopScaleCurve
			? Anim.PopScaleCurve->GetFloatValue(LocalT)
			: (Anim.PopStartScale + (1.0f - Anim.PopStartScale) * EaseOutBack(LocalT));
		Pose.Scale = FMath::Clamp(Scale01, 0.05f, 1.35f);

		// glow flash travels with the pop, then settles into the steady halo
		float Flash = 0.0f;
		if (LocalT < 1.0f)
		{
			const float FlashT = FMath::Clamp((AnimTime - Index * Anim.StaggerSeconds) / FMath::Max(Anim.GlowFlashSeconds, KINDA_SMALL_NUMBER), 0.0f, 1.0f);
			Flash = Anim.GlowFlashCurve
				? FMath::Clamp(Anim.GlowFlashCurve->GetFloatValue(FlashT), 0.0f, 1.0f)
				: (1.0f - FlashT) * (1.0f - FlashT);
		}

		const float IdleT = AnimTime * Anim.IdleFrequencyHz * 2.0f * PI + Index * 0.7f;
		const float Pulse = 1.0f + Anim.IdleGlowPulse * FMath::Sin(IdleT);
		Pose.Glow = FMath::Clamp((Anim.SteadyGlowAlpha * Pulse + Flash * 0.8f), 0.0f, 1.0f);
		break;
	}
	case ESaoMenuState::Closing:
	{
		const int32 ReverseOrder = (FSaoMenuLayout::ButtonCount - 1) - Index;
		const float LocalT = FMath::Clamp((AnimTime - ReverseOrder * Anim.CloseStaggerSeconds) / CloseDuration, 0.0f, 1.0f);
		Pose.Alpha = 1.0f - SmoothStep01(LocalT);
		Pose.Scale = FMath::Lerp(1.0f, 0.72f, LocalT * LocalT);
		Pose.Glow = Anim.SteadyGlowAlpha * Pose.Alpha;
		break;
	}
	case ESaoMenuState::Closed:
	default:
		break;
	}

	Pose.Press = PressBlend[Index];
	Pose.Scale *= FMath::Lerp(1.0f, Anim.PressScale, Pose.Press);
	Pose.Glow = FMath::Clamp(Pose.Glow + Anim.PressGlowBoost * Pose.Press, 0.0f, 1.6f);

	return Pose;
}

float USaoVRMenuWidget::EvaluateLabelAlpha() const
{
	switch (State)
	{
	case ESaoMenuState::Opening:
		return SmoothStep01(LabelAnimTime / 0.35f);
	case ESaoMenuState::Open:
		return 1.0f;
	case ESaoMenuState::Closing:
	{
		const float Hold = (FSaoMenuLayout::ButtonCount - 1) * Anim.CloseStaggerSeconds;
		return 1.0f - FMath::Clamp((AnimTime - Hold * 0.5f) / FMath::Max(Anim.CloseDurationSeconds, KINDA_SMALL_NUMBER), 0.0f, 1.0f);
	}
	case ESaoMenuState::Closed:
	default:
		return 0.0f;
	}
}

const TCHAR* USaoVRMenuWidget::GetItemName(int32 Index)
{
	switch (Index)
	{
	case 0: return TEXT("avatar");
	case 1: return TEXT("friends");
	case 2: return TEXT("chat");
	case 3: return TEXT("profile");
	case 4: return TEXT("settings");
	default: return TEXT("?");
	}
}

int32 USaoVRMenuWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 MaxLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId,
		InWidgetStyle, bParentEnabled);

	if (State == ESaoMenuState::Closed)
	{
		return MaxLayer;
	}

	// menu px -> local px (normally 1:1, but stay correct if DrawSize changes)
	const FVector2f LocalSize = AllottedGeometry.GetLocalSize();
	const FVector2f Scale = FVector2f(LocalSize.X / FSaoMenuLayout::CanvasW, LocalSize.Y / FSaoMenuLayout::CanvasH);

	const int32 DiscLayer = MaxLayer + 1;
	const int32 GlowLayer = MaxLayer + 1;
	const int32 LabelLayer = MaxLayer + 2;

	const FLinearColor WarmGlow(1.0f, 0.74f, 0.42f, 1.0f);
	const FLinearColor CoolGlow(1.0f, 1.0f, 1.0f, 1.0f);

	// idle: light disc + grey glyph. touch: amber disc + white glyph. Both are a
	// smooth tint cross-fade of the very same procedural disc and glyph bitmaps.
	const FLinearColor DiscIdleColor = FLinearColor::FromSRGBColor(FColor(0xF2, 0xF3, 0xF4));
	const FLinearColor DiscPressedColor = FLinearColor::FromSRGBColor(FColor(0xEB, 0xA6, 0x01));
	const FLinearColor GlyphIdleColor = FLinearColor::FromSRGBColor(FColor(0x9A, 0xA0, 0xA6));
	const FLinearColor GlyphPressedColor = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);

	// --- label -------------------------------------------------------------
	const float LabelAlpha = EvaluateLabelAlpha();
	if (LabelTexture && LabelAlpha > 0.002f)
	{
		const FVector2f LabelSize = FVector2f(FSaoMenuLayout::LabelW, FSaoMenuLayout::LabelH) * Scale;
		const FVector2f LabelCenter = FVector2f(FSaoMenuLayout::LabelCX, FSaoMenuLayout::LabelCY) * Scale;
		DrawQuad(OutDrawElements, LabelLayer, AllottedGeometry, LabelCenter - LabelSize * 0.5f, LabelSize,
			&LabelBrush, FLinearColor(1.0f, 1.0f, 1.0f, LabelAlpha * 0.92f));
	}

	// --- buttons -----------------------------------------------------------
	for (int32 Index = 0; Index < FSaoMenuLayout::ButtonCount; ++Index)
	{
		const FButtonPose Pose = EvaluateButton(Index);
		if (Pose.Alpha <= 0.002f)
		{
			continue;
		}

		FVector2f Center = FSaoMenuLayout::ButtonCenter(Index) * Scale;

		// gentle idle float, per-button phase so the column breathes
		const float IdleT = AnimTime * Anim.IdleFrequencyHz * 2.0f * PI + Index * 0.7f;
		Center.Y += FMath::Sin(IdleT) * Anim.IdleFloatMm * Scale.Y;

		const FVector2f DiscSize = FVector2f(FSaoMenuLayout::DiscPx * Pose.Scale * Scale.X,
			FSaoMenuLayout::DiscPx * Pose.Scale * Scale.Y);
		const FVector2f DiscTopLeft = Center - DiscSize * 0.5f;

		if (GlowTexture && Pose.Glow > 0.002f)
		{
			const FVector2f GlowSize = DiscSize * Anim.GlowScale;
			const FLinearColor GlowTint = FMath::Lerp(CoolGlow, WarmGlow, Pose.Press);
			DrawQuad(OutDrawElements, GlowLayer, AllottedGeometry, Center - GlowSize * 0.5f, GlowSize,
				&GlowBrush, FLinearColor(GlowTint.R, GlowTint.G, GlowTint.B, FMath::Min(Pose.Glow, 1.0f) * Pose.Alpha));
		}

		if (DiscTexture)
		{
			const FLinearColor DiscTint = FMath::Lerp(DiscIdleColor, DiscPressedColor, Pose.Press);
			DrawQuad(OutDrawElements, DiscLayer, AllottedGeometry, DiscTopLeft, DiscSize, &DiscBrush,
				FLinearColor(DiscTint.R, DiscTint.G, DiscTint.B, Pose.Alpha * 0.96f));
		}

		if (Glyphs.IsValidIndex(Index) && Glyphs[Index])
		{
			// glyph art is a 512 square with ~84 % ink; 0.60 of the disc keeps the
			// silhouette at ~half the disc diameter, like the reference
			const FVector2f GlyphSize = DiscSize * FSaoMenuLayout::GlyphQuadRatio;
			const FLinearColor GlyphTint = FMath::Lerp(GlyphIdleColor, GlyphPressedColor, Pose.Press);
			DrawQuad(OutDrawElements, DiscLayer + 1, AllottedGeometry, Center - GlyphSize * 0.5f, GlyphSize,
				&GlyphBrushes[Index], FLinearColor(GlyphTint.R, GlyphTint.G, GlyphTint.B, Pose.Alpha));
		}
	}

	return LabelLayer;
}

#undef LOCTEXT_NAMESPACE