// Copyright Epic Games, Inc. All Rights Reserved.

#include "HUD/SaoHudArt.h"

#include "Engine/Texture2D.h"
#include "Math/UnrealMathUtility.h"

namespace
{
	template <typename FnType>
	UTexture2D* BuildTexture(UObject* Outer, const TCHAR* DebugName, int32 Width, int32 Height, FnType PixelFn)
	{
		UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8,
			MakeUniqueObjectName(Outer ? Outer : GetTransientPackage(), UTexture2D::StaticClass(), FName(DebugName)));
		if (!Texture || !Texture->GetPlatformData() || Texture->GetPlatformData()->Mips.Num() == 0)
		{
			return nullptr;
		}

		Texture->SRGB = true;
		Texture->Filter = TextureFilter::TF_Bilinear;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->NeverStream = true;
		Texture->LODGroup = TEXTUREGROUP_UI;

		FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
		uint8* Dest = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		if (!Dest)
		{
			Mip.BulkData.Unlock();
			return nullptr;
		}

		for (int32 Y = 0; Y < Height; ++Y)
		{
			uint8* Row = Dest + Y * Width * 4;
			for (int32 X = 0; X < Width; ++X)
			{
				const FLinearColor Color = PixelFn(X + 0.5f, Y + 0.5f);
				Row[X * 4 + 0] = static_cast<uint8>(FMath::Clamp(Color.B, 0.0f, 1.0f) * 255.0f + 0.5f);
				Row[X * 4 + 1] = static_cast<uint8>(FMath::Clamp(Color.G, 0.0f, 1.0f) * 255.0f + 0.5f);
				Row[X * 4 + 2] = static_cast<uint8>(FMath::Clamp(Color.R, 0.0f, 1.0f) * 255.0f + 0.5f);
				Row[X * 4 + 3] = static_cast<uint8>(FMath::Clamp(Color.A, 0.0f, 1.0f) * 255.0f + 0.5f);
			}
		}

		Mip.BulkData.Unlock();
		Texture->UpdateResource();
		return Texture;
	}

	/**
	 * Силуэт полосы в координатах текстуры (1024x96). Повторяет референс:
	 * сверху общая кромка, слева толстая часть, справа тонкий хвост со скосом.
	 */
	struct FBarShape
	{
		float W = 1024.0f;
		float H = 96.0f;
		float ThinH = 61.0f;
		float StepX = 482.0f;
		float StepRun = 39.5f;
		float Tip = 39.5f;
		float Border = 10.0f;
	};

	float SegmentDistance(float Px, float Py, float Ax, float Ay, float Bx, float By)
	{
		const float Vx = Bx - Ax;
		const float Vy = By - Ay;
		const float Wx = Px - Ax;
		const float Wy = Py - Ay;
		const float LengthSquared = Vx * Vx + Vy * Vy;
		const float T = LengthSquared > KINDA_SMALL_NUMBER
			? FMath::Clamp((Wx * Vx + Wy * Vy) / LengthSquared, 0.0f, 1.0f)
			: 0.0f;
		const float Dx = Px - (Ax + Vx * T);
		const float Dy = Py - (Ay + Vy * T);
		return FMath::Sqrt(Dx * Dx + Dy * Dy);
	}

	bool IsInsideBar(float X, float Y, const FBarShape& S)
	{
		if (X < 0.0f || X > S.W || Y < 0.0f || Y > S.H)
		{
			return false;
		}

		if (Y <= S.ThinH)
		{
			const float MaxX = S.W - S.Tip * (Y / S.ThinH);
			return X <= MaxX;
		}

		if (X <= S.StepX)
		{
			return true;
		}

		const float T = (Y - S.ThinH) / FMath::Max(1.0f, S.H - S.ThinH);
		return X <= S.StepX + S.StepRun * (1.0f - T);
	}

	/** Ближайшее расстояние до внешнего периметра (без внутренней ступеньки). */
	float OuterEdgeDistance(float X, float Y, const FBarShape& S)
	{
		float Best = SegmentDistance(X, Y, 0.0f, 0.0f, S.W, 0.0f);
		Best = FMath::Min(Best, SegmentDistance(X, Y, S.W, 0.0f, S.W - S.Tip, S.ThinH));
		Best = FMath::Min(Best, SegmentDistance(X, Y, S.W - S.Tip, S.ThinH, S.StepX + S.StepRun, S.ThinH));
		Best = FMath::Min(Best, SegmentDistance(X, Y, S.StepX + S.StepRun, S.ThinH, S.StepX, S.H));
		Best = FMath::Min(Best, SegmentDistance(X, Y, S.StepX, S.H, 0.0f, S.H));
		Best = FMath::Min(Best, SegmentDistance(X, Y, 0.0f, S.H, 0.0f, 0.0f));
		return Best;
	}

	float BarCoverage(float X, float Y, const FBarShape& S)
	{
		const float Distance = OuterEdgeDistance(X, Y, S);
		// Сдвигаем границу заливки внутрь на 3.5 px (под светлую внешнюю кромку),
		// чтобы зелёный цвет не просвечивал по краю рамки при билинейной фильтрации.
		const float Signed = (IsInsideBar(X, Y, S) ? -Distance : Distance) + 3.5f;
		return FMath::Clamp(0.5f - Signed, 0.0f, 1.0f);
	}

	/** Signed distance до скруглённого прямоугольника с произвольным положением. */
	float RoundedBoxSdf(float X, float Y, float Left, float Top, float Width, float Height, float Radius)
	{
		const float Cx = Left + Width * 0.5f;
		const float Cy = Top + Height * 0.5f;
		const float HalfW = Width * 0.5f;
		const float HalfH = Height * 0.5f;
		const float Dx = FMath::Abs(X - Cx) - (HalfW - Radius);
		const float Dy = FMath::Abs(Y - Cy) - (HalfH - Radius);
		const float Ax = FMath::Max(Dx, 0.0f);
		const float Ay = FMath::Max(Dy, 0.0f);
		return FMath::Sqrt(Ax * Ax + Ay * Ay) + FMath::Min(FMath::Max(Dx, Dy), 0.0f) - Radius;
	}

	/** Signed distance до скруглённого прямоугольника (отрицательная — внутри). */
	float RoundedRectSdf(float X, float Y, float Width, float Height, float Radius)
	{
		return RoundedBoxSdf(X, Y, 0.0f, 0.0f, Width, Height, Radius);
	}

	/** Единая кривая горизонтального затухания панели и ячеек (1.0 слева -> 0.0 справа). */
	float PanelHorizontalFade(float T)
	{
		const float Clamped = FMath::Clamp(T, 0.0f, 1.0f);
		return FMath::Pow(1.0f - Clamped, 0.90f);
	}

	float SdfCoverage(float Sdf)
	{
		return FMath::Clamp(0.5f - Sdf, 0.0f, 1.0f);
	}

	/** SDF объединения двух скруглённых прямоугольников — плюс. */
	float PlusSdf(float X, float Y, float Size)
	{
		const float Cx = Size * 0.5f;
		const float Cy = Size * 0.5f;
		const float HalfThickness = Size * 0.115f;
		const float HalfLength = Size * 0.31f;
		const float Rounding = Size * 0.045f;

		auto Box = [](float Px, float Py, float Bx, float By, float R)
		{
			const float Qx = FMath::Abs(Px) - Bx + R;
			const float Qy = FMath::Abs(Py) - By + R;
			const float Ax = FMath::Max(Qx, 0.0f);
			const float Ay = FMath::Max(Qy, 0.0f);
			return FMath::Min(FMath::Max(Qx, Qy), 0.0f) + FMath::Sqrt(Ax * Ax + Ay * Ay) - R;
		};

		const float Vertical = Box(X - Cx, Y - Cy, HalfThickness, HalfLength, Rounding);
		const float Horizontal = Box(X - Cx, Y - Cy, HalfLength, HalfThickness, Rounding);
		return FMath::Min(Vertical, Horizontal);
	}

	FLinearColor White(float Alpha)
	{
		return FLinearColor(1.0f, 1.0f, 1.0f, Alpha);
	}

	FLinearColor Black(float Alpha)
	{
		return FLinearColor(0.0f, 0.0f, 0.0f, Alpha);
	}
}

namespace SaoHudArt
{
	UTexture2D* MakeBarShapeTexture(UObject* Outer)
	{
		const FBarShape Shape;
		return BuildTexture(Outer, TEXT("SaoHud_BarShape"), BarTextureWidth, BarTextureHeight,
			[Shape](float X, float Y) -> FLinearColor
			{
				return White(BarCoverage(X, Y, Shape));
			});
	}

	UTexture2D* MakeBarShadeTexture(UObject* Outer)
	{
		const FBarShape Shape;
		return BuildTexture(Outer, TEXT("SaoHud_BarShade"), BarTextureWidth, BarTextureHeight,
			[Shape](float X, float Y) -> FLinearColor
			{
				const float Coverage = BarCoverage(X, Y, Shape);
				const float Vertical = 1.0f - FMath::Clamp(Y / Shape.H, 0.0f, 1.0f);
				return White(Coverage * 0.35f * Vertical);
			});
	}

	UTexture2D* MakeBarFrameTexture(UObject* Outer)
	{
		const FBarShape Shape;
		return BuildTexture(Outer, TEXT("SaoHud_BarFrame"), BarTextureWidth, BarTextureHeight,
			[Shape](float X, float Y) -> FLinearColor
			{
				const bool bInside = IsInsideBar(X, Y, Shape);
				if (!bInside)
				{
					return White(0.0f);
				}

				const float Distance = OuterEdgeDistance(X, Y, Shape);
				// Тёмная внутренняя канавка между светлой внешней кромкой (0..4.5) и заливкой (>10).
				const float InnerStart = FMath::SmoothStep(3.0f, 4.2f, Distance);
				const float InnerEnd = 1.0f - FMath::SmoothStep(Shape.Border - 0.75f, Shape.Border + 0.75f, Distance);
				return White(InnerStart * InnerEnd);
			});
	}

	UTexture2D* MakeBarRimTexture(UObject* Outer)
	{
		const FBarShape Shape;
		return BuildTexture(Outer, TEXT("SaoHud_BarRim"), BarTextureWidth, BarTextureHeight,
			[Shape](float X, float Y) -> FLinearColor
			{
				const bool bInside = IsInsideBar(X, Y, Shape);
				const float Distance = OuterEdgeDistance(X, Y, Shape);

				float Alpha = 0.0f;
				if (bInside)
				{
					Alpha = 1.0f - FMath::SmoothStep(3.5f, 4.8f, Distance);
				}
				else
				{
					Alpha = FMath::Clamp(1.0f - Distance, 0.0f, 1.0f);
				}

				return White(Alpha);
			});
	}

	UTexture2D* MakePanelTexture(UObject* Outer)
	{
		constexpr int32 Width = 1024;
		constexpr int32 Height = 224;

		return BuildTexture(Outer, TEXT("SaoHud_Panel"), Width, Height,
			[](float X, float Y) -> FLinearColor
			{
				return White(1.0f);
			});
	}

	UTexture2D* MakeLeftCapTexture(UObject* Outer, int32 Width, int32 Height)
	{
		const float W = static_cast<float>(Width);
		const float H = static_cast<float>(Height);
		const float OuterRadius = W * (3.0f / 46.0f);
		const float NotchDepth = W * (25.0f / 46.0f);
		const float NotchHalfH = H * (25.0f / 98.0f);
		const float NotchRadius = W * (6.0f / 46.0f);

		return BuildTexture(Outer, TEXT("SaoHud_LeftCap"), Width, Height,
			[W, H, OuterRadius, NotchDepth, NotchHalfH, NotchRadius](float X, float Y) -> FLinearColor
			{
				const float CapSdf = RoundedRectSdf(X, Y, W, H, OuterRadius);
				// Выемка открыта влево (от -W до NotchDepth) и скруглена по внутренним углам.
				const float NotchSdf = RoundedBoxSdf(
					X, Y, -W, H * 0.5f - NotchHalfH, W + NotchDepth, NotchHalfH * 2.0f, NotchRadius);
				return White(SdfCoverage(FMath::Max(CapSdf, -NotchSdf)));
			});
	}

	UTexture2D* MakeMainPanelTexture(UObject* Outer, int32 Width, int32 Height)
	{
		const float W = static_cast<float>(Width);
		const float H = static_cast<float>(Height);
		const float StepCutX = W * (434.0f / 750.0f);
		const float CutTopY = H * (69.0f / 98.0f);
		const float Radius = H * (3.0f / 98.0f);

		return BuildTexture(Outer, TEXT("SaoHud_MainPanel"), Width, Height,
			[W, H, StepCutX, CutTopY, Radius](float X, float Y) -> FLinearColor
			{
				const float UpperSdf = RoundedBoxSdf(X, Y, 0.0f, 0.0f, W, CutTopY, Radius);
				const float LeftSdf = RoundedBoxSdf(X, Y, 0.0f, 0.0f, StepCutX, H, Radius);
				const float ShapeAlpha = SdfCoverage(FMath::Min(UpperSdf, LeftSdf));
				const float Fade = PanelHorizontalFade(X / W);
				return White(ShapeAlpha * Fade);
			});
	}

	UTexture2D* MakeFadedRoundedBoxTexture(UObject* Outer, int32 Width, int32 Height,
		float CornerRadiusPx, float FadeStartT, float FadeEndT)
	{
		const float W = static_cast<float>(Width);
		const float H = static_cast<float>(Height);
		const float Radius = FMath::Max(1.0f, CornerRadiusPx);

		return BuildTexture(Outer, TEXT("SaoHud_FadedCell"), Width, Height,
			[W, H, Radius, FadeStartT, FadeEndT](float X, float Y) -> FLinearColor
			{
				const float Sdf = RoundedRectSdf(X, Y, W, H, Radius);
				const float LocalT = FMath::Clamp(X / W, 0.0f, 1.0f);
				const float Fade = PanelHorizontalFade(FMath::Lerp(FadeStartT, FadeEndT, LocalT));
				return White(SdfCoverage(Sdf) * Fade);
			});
	}

	UTexture2D* MakeRoundedSquareTexture(UObject* Outer, int32 Size, float CornerRatio)
	{
		const float Radius = FMath::Max(1.0f, Size * CornerRatio);
		return BuildTexture(Outer, TEXT("SaoHud_Badge"), Size, Size,
			[Size, Radius](float X, float Y) -> FLinearColor
			{
				const float Sdf = RoundedRectSdf(X, Y, static_cast<float>(Size), static_cast<float>(Size), Radius);
				return White(SdfCoverage(Sdf));
			});
	}

	UTexture2D* MakeRoundedSquareOutlineTexture(UObject* Outer, int32 Size, float CornerRatio, float Thickness)
	{
		const float Radius = FMath::Max(1.0f, Size * CornerRatio);
		return BuildTexture(Outer, TEXT("SaoHud_BadgeOutline"), Size, Size,
			[Size, Radius, Thickness](float X, float Y) -> FLinearColor
			{
				const float Sdf = RoundedRectSdf(X, Y, static_cast<float>(Size), static_cast<float>(Size), Radius);
				const float Inset = -Sdf; // 0 на краю, растёт внутрь
				const float OuterFade = FMath::SmoothStep(0.0f, 0.8f, Inset);
				const float InnerFade = 1.0f - FMath::SmoothStep(Thickness - 0.8f, Thickness + 0.8f, Inset);
				return White(OuterFade * InnerFade);
			});
	}

	UTexture2D* MakePlusTexture(UObject* Outer, int32 Size)
	{
		return BuildTexture(Outer, TEXT("SaoHud_Plus"), Size, Size,
			[Size](float X, float Y) -> FLinearColor
			{
				return White(SdfCoverage(PlusSdf(X, Y, static_cast<float>(Size))));
			});
	}

	UTexture2D* MakeSoftShadowTexture(UObject* Outer, int32 Size, float CornerRatio)
	{
		const float Radius = FMath::Max(1.0f, Size * CornerRatio);
		const float Blur = Size * 0.12f;

		return BuildTexture(Outer, TEXT("SaoHud_Shadow"), Size, Size,
			[Size, Radius, Blur](float X, float Y) -> FLinearColor
			{
				const float Sdf = RoundedRectSdf(X, Y, static_cast<float>(Size), static_cast<float>(Size), Radius);
				const float Outside = FMath::Max(Sdf, 0.0f);
				const float Alpha = 1.0f - FMath::SmoothStep(0.0f, Blur, Outside);
				return Black(Alpha * 0.55f);
			});
	}

	FLinearColor WorldWidgetColor(const FLinearColor& SrgbColor)
	{
		auto Decode = [](float Channel)
		{
			const float C = FMath::Clamp(Channel, 0.0f, 1.0f);
			return C <= 0.04045f ? C / 12.92f : FMath::Pow((C + 0.055f) / 1.055f, 2.4f);
		};

		return FLinearColor(
			Decode(Decode(SrgbColor.R)),
			Decode(Decode(SrgbColor.G)),
			Decode(Decode(SrgbColor.B)),
			FMath::Clamp(SrgbColor.A, 0.0f, 1.0f));
	}
}