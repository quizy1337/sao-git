// Copyright Epic Games, Inc. All Rights Reserved.

#include "SaoMenuArt.h"

#include "Engine/Texture2D.h"
#include "Math/UnrealMathUtility.h"

namespace
{
	/** Fills a BGRA8 texture with the result of PixelFn(x, y, r) where r is 0..1. */
	template <typename FnType>
	UTexture2D* BuildTexture(UObject* Outer, const TCHAR* DebugName, int32 Size, FnType PixelFn)
	{
		UTexture2D* Texture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8,
			MakeUniqueObjectName(Outer ? Outer : GetTransientPackage(), UTexture2D::StaticClass(),
				FName(DebugName)));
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

		const float Center = (Size - 1) * 0.5f;
		const float InvRadius = 1.0f / Center;
		for (int32 Y = 0; Y < Size; ++Y)
		{
			uint8* Row = Dest + Y * Size * 4;
			for (int32 X = 0; X < Size; ++X)
			{
				const float Dx = (X - Center) * InvRadius;
				const float Dy = (Y - Center) * InvRadius;
				const float Radius = FMath::Sqrt(Dx * Dx + Dy * Dy);

				float Brightness = 1.0f;
				float Alpha = 0.0f;
				PixelFn(Radius, Brightness, Alpha);

				const uint8 Value = static_cast<uint8>(FMath::Clamp(Brightness, 0.0f, 1.0f) * 255.0f + 0.5f);
				const uint8 A = static_cast<uint8>(FMath::Clamp(Alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
				Row[X * 4 + 0] = Value; // B
				Row[X * 4 + 1] = Value; // G
				Row[X * 4 + 2] = Value; // R
				Row[X * 4 + 3] = A;
			}
		}

		Mip.BulkData.Unlock();
		Texture->UpdateResource();
		return Texture;
	}

	float SmoothStep(float Edge0, float Edge1, float X)
	{
		const float T = FMath::Clamp((X - Edge0) / FMath::Max(Edge1 - Edge0, KINDA_SMALL_NUMBER), 0.0f, 1.0f);
		return T * T * (3.0f - 2.0f * T);
	}
}

UTexture2D* SaoMenuArt::MakeDiscTexture(UObject* Outer, int32 Size)
{
	constexpr float EdgeR = 0.985f;   // outer edge of the filled circle
	constexpr float RimR0 = 0.845f;   // start of the brighter inner rim
	constexpr float RimR1 = 0.945f;   // end of the rim

	return BuildTexture(Outer, TEXT("SaoMenuDiscTexture"), Size,
		[EdgeR, RimR0, RimR1](float Radius, float& OutBrightness, float& OutAlpha)
		{
			// subtle radial gradient: slightly brighter at the centre
			float Brightness = 0.945f + 0.025f * (1.0f - FMath::Min(Radius / EdgeR, 1.0f));
			// brighter inner rim, like the reference discs
			const float Rim = SmoothStep(RimR0, RimR0 + 0.035f, Radius) * (1.0f - SmoothStep(RimR1 - 0.02f, RimR1, Radius));
			Brightness = FMath::Lerp(Brightness, 1.0f, Rim);
			// anti-aliased edge over ~1.5 px at 512
			OutBrightness = Brightness;
			OutAlpha = 1.0f - SmoothStep(EdgeR - 0.004f, EdgeR, Radius);
		});
}

UTexture2D* SaoMenuArt::MakeGlowTexture(UObject* Outer, int32 Size, float DiscEdgeRatio)
{
	const float Edge = FMath::Clamp(DiscEdgeRatio, 0.2f, 0.95f);

	return BuildTexture(Outer, TEXT("SaoMenuGlowTexture"), Size,
		[Edge](float Radius, float& OutBrightness, float& OutAlpha)
		{
			OutBrightness = 1.0f;
			if (Radius <= Edge)
			{
				OutAlpha = 0.0f;
				return;
			}
			// falloff from the disc edge outwards
			const float T = (Radius - Edge) / FMath::Max(1.0f - Edge, KINDA_SMALL_NUMBER);
			const float Halo = FMath::Pow(1.0f - FMath::Clamp(T, 0.0f, 1.0f), 2.1f) * 0.9f;
			// a soft bright ring hugging the disc
			const float Ring = FMath::Exp(-FMath::Square((Radius - Edge - 0.015f) / 0.016f)) * 0.45f;
			// fade the first couple of pixels so the disc edge never shows a seam
			const float SeamFree = SmoothStep(Edge, Edge + 0.012f, Radius);
			OutAlpha = FMath::Clamp((Halo + Ring) * SeamFree, 0.0f, 1.0f);
		});
}