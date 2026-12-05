// Copyright Epic Games, Inc. All Rights Reserved.

#include "Menu/SaoMenuPanelsView.h"

#include "Engine/Texture2D.h"

namespace
{
	UTexture2D* CreateTransientRGBA(UObject* Outer, int32 Width, int32 Height, uint8*& OutData, FTexture2DMipMap*& OutMip)
	{
		UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
		if (!Texture || !Texture->GetPlatformData() || Texture->GetPlatformData()->Mips.Num() == 0)
		{
			return nullptr;
		}
		Texture->SRGB = true;
		Texture->Filter = TF_Bilinear;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;

		OutMip = &Texture->GetPlatformData()->Mips[0];
		OutData = static_cast<uint8*>(OutMip->BulkData.Lock(LOCK_READ_WRITE));
		if (!OutData)
		{
			OutMip->BulkData.Unlock();
			return nullptr;
		}
		return Texture;
	}

	uint8 LinearToSrgbByte(float LinearVal)
	{
		const float L = FMath::Clamp(LinearVal, 0.0f, 1.0f);
		const float Srgb = (L <= 0.0031308f) ? (L * 12.92f) : (1.055f * FMath::Pow(L, 1.0f / 2.4f) - 0.055f);
		return static_cast<uint8>(FMath::Clamp(Srgb * 255.0f + 0.5f, 0.0f, 255.0f));
	}

	float SrgbToLinearComp(float Srgb)
	{
		const float C = FMath::Clamp(Srgb, 0.0f, 1.0f);
		return (C <= 0.04045f) ? (C / 12.92f) : FMath::Pow((C + 0.055f) / 1.055f, 2.4f);
	}

	float SrgbCompForDisplayTint(float DisplaySrgb)
	{
		const float Lin = SrgbToLinearComp(DisplaySrgb);
		const float Tint = (Lin <= 0.0f) ? 0.0f : FMath::Pow(Lin / 1.687f, 1.0f / 0.787f);
		return FMath::Clamp(Tint, 0.0f, 1.0f);
	}

	float DistPointToSegment(const FVector2f& P, const FVector2f& A, const FVector2f& B)
	{
		const FVector2f AB = B - A;
		const float LenSq = FVector2f::DotProduct(AB, AB);
		if (LenSq <= 1e-6f)
		{
			return (P - A).Size();
		}
		const float T = FMath::Clamp(FVector2f::DotProduct(P - A, AB) / LenSq, 0.0f, 1.0f);
		return (P - (A + AB * T)).Size();
	}
}

FLinearColor SaoMenuPanelsArt::SrgbToTint(float R, float G, float B)
{
	return FLinearColor(
		SrgbCompForDisplayTint(R),
		SrgbCompForDisplayTint(G),
		SrgbCompForDisplayTint(B),
		1.0f);
}

UTexture2D* SaoMenuPanelsArt::MakeLeftPanelTexture(UObject* Outer, int32 Width, int32 Height, float HeaderY, float FooterY)
{
	uint8* Data = nullptr;
	FTexture2DMipMap* Mip = nullptr;
	UTexture2D* Texture = CreateTransientRGBA(Outer, Width, Height, Data, Mip);
	if (!Texture)
	{
		return nullptr;
	}

	constexpr float BorderPx = 2.0f;
	for (int32 Y = 0; Y < Height; ++Y)
	{
		const float Py = Y + 0.5f;
		const bool bBorderY = (Py <= BorderPx) || (Py >= Height - BorderPx);
		const bool bHeader = (HeaderY > 0.0f) && FMath::Abs(Py - HeaderY) <= 1.1f;
		const bool bFooter = (FooterY > 0.0f) && FMath::Abs(Py - FooterY) <= 1.1f;

		for (int32 X = 0; X < Width; ++X)
		{
			const float Px = X + 0.5f;
			const bool bBorderX = (Px <= BorderPx) || (Px >= Width - BorderPx);
			const bool bInnerHeader = bHeader && Px >= 16.0f && Px <= Width - 16.0f;
			const bool bInnerFooter = bFooter && Px >= 16.0f && Px <= Width - 16.0f;

			uint8 R = 244;
			uint8 G = 245;
			uint8 B = 247;
			uint8 A = 246;
			if (bBorderX || bBorderY || bInnerHeader || bInnerFooter)
			{
				R = 162;
				G = 165;
				B = 170;
				A = 235;
			}

			const int32 Index = (Y * Width + X) * 4;
			Data[Index + 0] = B;
			Data[Index + 1] = G;
			Data[Index + 2] = R;
			Data[Index + 3] = A;
		}
	}

	Mip->BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* SaoMenuPanelsArt::MakeAincradMapTexture(UObject* Outer, int32 Size)
{
	uint8* Data = nullptr;
	FTexture2DMipMap* Mip = nullptr;
	UTexture2D* Texture = CreateTransientRGBA(Outer, Size, Size, Data, Mip);
	if (!Texture)
	{
		return nullptr;
	}

	const float Center = (Size - 1) * 0.5f;
	const float MaxR = Center - 4.0f;

	// Центр Town of Beginnings слегка смещён (референс p_89.jpg: жёлтая площадь с кольцами слева-вверху,
	// красная зона/подземная арена внизу-справа, зелёные парки и изогнутые улицы).
	const FVector2f PlazaCenter(Center - MaxR * 0.36f, Center - MaxR * 0.24f);
	const FVector2f RedDistrict(Center + MaxR * 0.08f, Center + MaxR * 0.56f);
	const FVector2f LakeCenter(Center + MaxR * 0.52f, Center - MaxR * 0.12f);

	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const FVector2f P(X + 0.5f, Y + 0.5f);
			const float DistFromCenter = (P - FVector2f(Center, Center)).Size();
			const float NormR = DistFromCenter / FMath::Max(MaxR, 1.0f);

			const float CircleAlpha = FMath::Clamp((MaxR - DistFromCenter) / 2.0f, 0.0f, 1.0f);
			if (CircleAlpha <= 0.0f)
			{
				const int32 Index = (Y * Size + X) * 4;
				Data[Index + 0] = 0;
				Data[Index + 1] = 0;
				Data[Index + 2] = 0;
				Data[Index + 3] = 0;
				continue;
			}

			// Базовый ландшафт: оливково-зелёный город/парк.
			const float Wave = FMath::Sin(X * 0.045f + Y * 0.03f) * FMath::Cos(Y * 0.052f - X * 0.025f);
			float R = 0.27f + 0.07f * Wave;
			float G = 0.44f + 0.09f * Wave;
			float B = 0.17f + 0.04f * Wave;

			// Северо-восточная серо-горная/каменная дуга и дороги.
			if (X > Center + MaxR * 0.04f && Y < Center + MaxR * 0.35f)
			{
				const float StoneMix = FMath::Clamp((P.X - Center) / (MaxR * 0.7f), 0.0f, 0.72f);
				R = FMath::Lerp(R, 0.28f, StoneMix);
				G = FMath::Lerp(G, 0.29f, StoneMix);
				B = FMath::Lerp(B, 0.30f, StoneMix);
			}

			// Озеро / водоём.
			const float LakeD = (P - LakeCenter).Size() / MaxR;
			if (LakeD < 0.20f)
			{
				const float W = FMath::Clamp((0.20f - LakeD) / 0.04f, 0.0f, 1.0f);
				R = FMath::Lerp(R, 0.18f, W);
				G = FMath::Lerp(G, 0.50f, W);
				B = FMath::Lerp(B, 0.58f, W);
			}

			// Красный квартал / рынок на юге.
			const float RedD = (P - RedDistrict).Size() / MaxR;
			if (RedD < 0.20f)
			{
				const float W = FMath::Clamp((0.20f - RedD) / 0.03f, 0.0f, 1.0f);
				R = FMath::Lerp(R, 0.56f, W);
				G = FMath::Lerp(G, 0.20f, W);
				B = FMath::Lerp(B, 0.18f, W);
			}

			// Белые светлые озера-площади.
			const float WhitePlazaD = (P - FVector2f(Center - MaxR * 0.06f, Center + MaxR * 0.22f)).Size() / MaxR;
			if (WhitePlazaD < 0.12f)
			{
				const float W = FMath::Clamp((0.12f - WhitePlazaD) / 0.03f, 0.0f, 1.0f);
				R = FMath::Lerp(R, 0.74f, W);
				G = FMath::Lerp(G, 0.75f, W);
				B = FMath::Lerp(B, 0.72f, W);
			}

			// Главная площадь (железный дворец с концентрическими кольцами + жёлтый центр).
			const float PlazaD = (P - PlazaCenter).Size() / MaxR;
			if (PlazaD < 0.28f)
			{
				R = 0.50f;
				G = 0.49f;
				B = 0.46f;
				const bool bRing = FMath::Abs(PlazaD - 0.17f) < 0.015f || FMath::Abs(PlazaD - 0.26f) < 0.018f;
				if (bRing)
				{
					R = 0.25f;
					G = 0.25f;
					B = 0.26f;
				}
				if (PlazaD < 0.085f)
				{
					R = 0.86f;
					G = 0.76f;
					B = 0.12f;
				}
			}

			// Тёплые каменные дороги от площади и петли кварталов.
			const float RoadA = DistPointToSegment(P, PlazaCenter, RedDistrict);
			const float RoadB = DistPointToSegment(P, PlazaCenter, FVector2f(Center + MaxR * 0.7f, Center - MaxR * 0.5f));
			const float RoadC = DistPointToSegment(P, FVector2f(Center - MaxR * 0.8f, Center + MaxR * 0.25f), LakeCenter);
			const float RingRoad = FMath::Abs(DistFromCenter - MaxR * 0.46f - FMath::Sin((P.X - Center) * 0.02f) * 16.0f);
			const float RoadDist = FMath::Min(FMath::Min(RoadA, RoadB), FMath::Min(RoadC, RingRoad));
			if (RoadDist < 6.5f)
			{
				const float RW = FMath::Clamp((6.5f - RoadDist) / 2.2f, 0.0f, 1.0f);
				R = FMath::Lerp(R, 0.74f, RW);
				G = FMath::Lerp(G, 0.66f, RW);
				B = FMath::Lerp(B, 0.46f, RW);
			}

			// Тёмный каменный обод по краю круглого города + мягкая виньетка (как в 4548.mp4).
			const float RimFade = FMath::Clamp((NormR - 0.78f) / 0.22f, 0.0f, 1.0f);
			const float DarkVignette = 1.0f - RimFade * 0.78f;
			R *= DarkVignette;
			G *= DarkVignette;
			B *= DarkVignette;

			const int32 Index = (Y * Size + X) * 4;
			Data[Index + 0] = LinearToSrgbByte(SrgbCompForDisplayTint(B));
			Data[Index + 1] = LinearToSrgbByte(SrgbCompForDisplayTint(G));
			Data[Index + 2] = LinearToSrgbByte(SrgbCompForDisplayTint(R));
			Data[Index + 3] = static_cast<uint8>(CircleAlpha * 255.0f + 0.5f);
		}
	}

	Mip->BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* SaoMenuPanelsArt::MakePlayerMarkerTexture(UObject* Outer, int32 Size)
{
	uint8* Data = nullptr;
	FTexture2DMipMap* Mip = nullptr;
	UTexture2D* Texture = CreateTransientRGBA(Outer, Size, Size, Data, Mip);
	if (!Texture)
	{
		return nullptr;
	}

	const float Center = (Size - 1) * 0.5f;
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const float Dx = X - Center;
			const float Dy = Y - Center;
			const float Dist = FMath::Sqrt(Dx * Dx + Dy * Dy);
			const float Ring = FMath::Clamp((Size * 0.42f - Dist) / 1.5f, 0.0f, 1.0f) *
				FMath::Clamp((Dist - Size * 0.28f) / 1.5f, 0.0f, 1.0f);

			// Белый треугольник остриём вверх (направление игрока).
			const float V = (Y + 0.5f) / Size; // 0..1 сверху вниз
			const float HalfTriW = (V - 0.16f) * 0.55f * Size;
			const bool bInTri = V >= 0.16f && V <= 0.76f && FMath::Abs(Dx) <= HalfTriW;
			const float TriAlpha = bInTri ? 1.0f : 0.0f;

			const float Alpha = FMath::Max(Ring, TriAlpha);
			const int32 Index = (Y * Size + X) * 4;
			Data[Index + 0] = 250;
			Data[Index + 1] = 250;
			Data[Index + 2] = 250;
			Data[Index + 3] = static_cast<uint8>(Alpha * 255.0f + 0.5f);
		}
	}

	Mip->BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* SaoMenuPanelsArt::MakeAlertHexBannerTexture(UObject* Outer, int32 Width, int32 Height)
{
	uint8* Data = nullptr;
	FTexture2DMipMap* Mip = nullptr;
	UTexture2D* Texture = CreateTransientRGBA(Outer, Width, Height, Data, Mip);
	if (!Texture)
	{
		return nullptr;
	}

	const float HalfW = Width * 0.5f;
	const float HalfH = Height * 0.5f;
	const float Chamfer = HalfH * 0.92f; // угол 45° слева и справа, как вытянутый гексагон на 4548.mp4

	// Параметры гексагональной сетки (соты по краям крыльев).
	const float HexR = 46.0f;
	const float HexW = HexR * 1.5f;
	const float HexH = HexR * 1.7320508f;

	for (int32 Y = 0; Y < Height; ++Y)
	{
		const float Dy = FMath::Abs((Y + 0.5f) - HalfH);
		// Для гексагона: допустимый |Dx| уменьшается по мере удаления от средней оси (|Dy|).
		const float AllowedHalfW = HalfW - 4.0f - (Dy / FMath::Max(HalfH, 1.0f)) * Chamfer;

		for (int32 X = 0; X < Width; ++X)
		{
			const float Dx = FMath::Abs((X + 0.5f) - HalfW);
			const float EdgeDistX = AllowedHalfW - Dx;
			const float EdgeDistY = (HalfH - 4.0f) - Dy;
			const float EdgeDist = FMath::Min(EdgeDistX * 0.707f, EdgeDistY);

			const float ShapeAlpha = FMath::Clamp(EdgeDist / 1.8f, 0.0f, 1.0f);
			if (ShapeAlpha <= 0.0f)
			{
				const int32 Index = (Y * Width + X) * 4;
				Data[Index + 0] = 0;
				Data[Index + 1] = 0;
				Data[Index + 2] = 0;
				Data[Index + 3] = 0;
				continue;
			}

			// Лёгкие гексагональные соты ближе к левому и правому краям.
			float HexLineAlpha = 0.0f;
			const float WingMask = FMath::Clamp((Dx - HalfW * 0.36f) / (HalfW * 0.34f), 0.0f, 1.0f);
			if (WingMask > 0.01f)
			{
				const float Gx = (X + 0.5f) / HexW;
				const int32 Col = FMath::FloorToInt(Gx);
				const float Gy = ((Y + 0.5f) - ((Col & 1) ? (HexH * 0.5f) : 0.0f)) / HexH;
				const int32 Row = FMath::FloorToInt(Gy);

				float MinHexEdge = 100.0f;
				for (int32 dc = -1; dc <= 1; ++dc)
				{
					const int32 C = Col + dc;
					const float Cx = (C + 0.5f) * HexW;
					const float OffsetY = (C & 1) ? (HexH * 0.5f) : 0.0f;
					for (int32 dr = -1; dr <= 1; ++dr)
					{
						const int32 Rr = Row + dr;
						const float Cy = (Rr + 0.5f) * HexH + OffsetY;
						const float Lx = FMath::Abs((X + 0.5f) - Cx);
						const float Ly = FMath::Abs((Y + 0.5f) - Cy);
						// Дистанция до границы правильного 6-угольника (pointy top / flat top).
						const float HDist = FMath::Max(Ly, Lx * 0.5f + Ly * 0.8660254f * 0.0f);
						const float FlatDist = FMath::Max(Ly * 1.1547f, Lx * 0.8660254f + Ly * 0.57735f);
						const float Boundary = FMath::Abs(FlatDist - HexR * 0.8660254f);
						MinHexEdge = FMath::Min(MinHexEdge, Boundary);
						(void)HDist;
					}
				}
				HexLineAlpha = FMath::Clamp((2.0f - MinHexEdge) / 1.4f, 0.0f, 1.0f) * WingMask;
			}

			const float BorderAlpha = FMath::Clamp((3.2f - EdgeDist) / 1.5f, 0.0f, 1.0f);
			const float BrightLine = FMath::Max(BorderAlpha, HexLineAlpha * 0.65f);

			// Богатый полупрозрачный crimson с учётом тонмаппинга UE.
			const float CR = FMath::Lerp(0.58f, 0.92f, BrightLine);
			const float CG = FMath::Lerp(0.05f, 0.22f, BrightLine);
			const float CB = FMath::Lerp(0.14f, 0.34f, BrightLine);
			const float FinalAlpha = ShapeAlpha * FMath::Clamp(0.78f + BrightLine * 0.18f, 0.0f, 0.96f);

			const int32 Index = (Y * Width + X) * 4;
			Data[Index + 0] = LinearToSrgbByte(SrgbCompForDisplayTint(CB));
			Data[Index + 1] = LinearToSrgbByte(SrgbCompForDisplayTint(CG));
			Data[Index + 2] = LinearToSrgbByte(SrgbCompForDisplayTint(CR));
			Data[Index + 3] = static_cast<uint8>(FinalAlpha * 255.0f + 0.5f);
		}
	}

	Mip->BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* SaoMenuPanelsArt::MakeSubCardFrameRowsTexture(UObject* Outer, int32 Width, int32 RowHeight, int32 RowCount)
{
	const int32 SafeRows = FMath::Max(RowCount, 1);
	const int32 Height = SafeRows * RowHeight;
	uint8* Data = nullptr;
	FTexture2DMipMap* Mip = nullptr;
	UTexture2D* Texture = CreateTransientRGBA(Outer, Width, Height, Data, Mip);
	if (!Texture)
	{
		return nullptr;
	}

	constexpr float BorderPx = 2.0f;
	constexpr float DividerHalfPx = 1.0f;

	for (int32 Y = 0; Y < Height; ++Y)
	{
		const float Py = Y + 0.5f;
		const bool bBorderY = (Py <= BorderPx) || (Py >= Height - BorderPx);
		bool bDivider = false;
		for (int32 r = 1; r < SafeRows; ++r)
		{
			if (FMath::Abs(Py - r * RowHeight) <= DividerHalfPx)
			{
				bDivider = true;
				break;
			}
		}
		for (int32 X = 0; X < Width; ++X)
		{
			const float Px = X + 0.5f;
			const bool bBorderX = (Px <= BorderPx) || (Px >= Width - BorderPx);
			const float Alpha = (bBorderX || bBorderY || bDivider) ? 0.85f : 0.0f;

			const int32 Index = (Y * Width + X) * 4;
			Data[Index + 0] = 155;
			Data[Index + 1] = 150;
			Data[Index + 2] = 145;
			Data[Index + 3] = static_cast<uint8>(Alpha * 255.0f);
		}
	}

	Mip->BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* SaoMenuPanelsArt::MakeCursorArrowTexture(UObject* Outer, int32 Width, int32 Height)
{
	uint8* Data = nullptr;
	FTexture2DMipMap* Mip = nullptr;
	UTexture2D* Texture = CreateTransientRGBA(Outer, Width, Height, Data, Mip);
	if (!Texture)
	{
		return nullptr;
	}

	// Белый треугольник остриём ВЛЕВО с тонкой тёмной обводкой и тёмной точкой внутри (реф Image 0 / 1).
	const float HalfH = Height * 0.5f;
	const float DotX = Width * 0.62f;
	const float DotY = HalfH;
	const float DotR = Width * 0.095f;

	for (int32 Y = 0; Y < Height; ++Y)
	{
		const float Dy = FMath::Abs((Y + 0.5f) - HalfH);
		for (int32 X = 0; X < Width; ++X)
		{
			const float Px = X + 0.5f;
			const float RightEdge = Width - 3.0f;
			const float TriSlope = (Px - 3.0f) / FMath::Max(RightEdge - 3.0f, 1.0f);
			const float MaxDy = TriSlope * (HalfH - 3.0f);

			const float DistRight = RightEdge - Px;
			const float DistSlope = (MaxDy - Dy) * 0.82f;
			const float SignedIn = FMath::Min(DistRight, DistSlope);

			const float ShapeAlpha = FMath::Clamp((SignedIn + 2.0f) / 1.5f, 0.0f, 1.0f);
			const float DotDist = FMath::Sqrt(FMath::Square(Px - DotX) + FMath::Square((Y + 0.5f) - DotY));
			const float DotMask = FMath::Clamp((DotR - DotDist) / 1.2f, 0.0f, 1.0f);
			const float OutlineMask = FMath::Clamp((1.8f - FMath::Abs(SignedIn)) / 1.0f, 0.0f, 1.0f);
			const float DarkMix = FMath::Max(DotMask, OutlineMask);

			const uint8 C = static_cast<uint8>(FMath::Lerp(248.0f, 48.0f, DarkMix));
			const int32 Index = (Y * Width + X) * 4;
			Data[Index + 0] = C;
			Data[Index + 1] = C;
			Data[Index + 2] = C;
			Data[Index + 3] = static_cast<uint8>(ShapeAlpha * 255.0f + 0.5f);
		}
	}

	Mip->BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* SaoMenuPanelsArt::MakeInputBoxTexture(UObject* Outer, int32 Width, int32 Height)
{
	uint8* Data = nullptr;
	FTexture2DMipMap* Mip = nullptr;
	UTexture2D* Texture = CreateTransientRGBA(Outer, Width, Height, Data, Mip);
	if (!Texture)
	{
		return nullptr;
	}

	for (int32 Y = 0; Y < Height; ++Y)
	{
		const bool bBorderY = (Y <= 1) || (Y >= Height - 2);
		for (int32 X = 0; X < Width; ++X)
		{
			const bool bBorderX = (X <= 1) || (X >= Width - 2);
			const uint8 C = (bBorderX || bBorderY) ? 185 : 252;
			const int32 Index = (Y * Width + X) * 4;
			Data[Index + 0] = C;
			Data[Index + 1] = C;
			Data[Index + 2] = C;
			Data[Index + 3] = 248;
		}
	}

	Mip->BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* SaoMenuPanelsArt::MakeMapBtnGlyphTexture(UObject* Outer, int32 Size, int32 Mode)
{
	uint8* Data = nullptr;
	FTexture2DMipMap* Mip = nullptr;
	UTexture2D* Texture = CreateTransientRGBA(Outer, Size, Size, Data, Mip);
	if (!Texture)
	{
		return nullptr;
	}

	const float C = (Size - 1) * 0.5f;
	const float OuterR = C - 2.0f;
	const float Arm = OuterR * 0.50f;
	const float Stroke = FMath::Max(OuterR * 0.14f, 1.5f);

	for (int32 Y = 0; Y < Size; ++Y)
	{
		const float Dy = Y - C;
		for (int32 X = 0; X < Size; ++X)
		{
			const float Dx = X - C;
			const float Dist = FMath::Sqrt(Dx * Dx + Dy * Dy);
			const float Circle = FMath::Clamp((OuterR - Dist) / 1.4f, 0.0f, 1.0f);

			float Cut = 0.0f;
			if (Mode == 0)
			{
				const float HBar = FMath::Max(FMath::Abs(Dx) - Arm, FMath::Abs(Dy) - Stroke);
				const float VBar = FMath::Max(FMath::Abs(Dy) - Arm, FMath::Abs(Dx) - Stroke);
				Cut = FMath::Clamp((-FMath::Min(HBar, VBar)) / 1.2f, 0.0f, 1.0f);
			}
			else if (Mode == 2)
			{
				const float HBar = FMath::Max(FMath::Abs(Dx) - Arm, FMath::Abs(Dy) - Stroke);
				Cut = FMath::Clamp((-HBar) / 1.2f, 0.0f, 1.0f);
			}
			else
			{
				// Значок лупы / сброса: кольцо по центру + ножка.
				const float LoopD = FMath::Abs(Dist - OuterR * 0.36f) - Stroke * 0.85f;
				const float Stem = DistPointToSegment(FVector2f(Dx, Dy), FVector2f(OuterR * 0.25f, OuterR * 0.25f), FVector2f(OuterR * 0.56f, OuterR * 0.56f)) - Stroke * 0.85f;
				Cut = FMath::Clamp((-FMath::Min(LoopD, Stem)) / 1.2f, 0.0f, 1.0f);
			}

			const float Alpha = Circle * (1.0f - Cut * 0.92f);
			const int32 Index = (Y * Size + X) * 4;
			Data[Index + 0] = 255;
			Data[Index + 1] = 255;
			Data[Index + 2] = 255;
			Data[Index + 3] = static_cast<uint8>(Alpha * 255.0f + 0.5f);
		}
	}

	Mip->BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* SaoMenuPanelsArt::MakeActionGlyphTexture(UObject* Outer, int32 Size, int32 Mode)
{
	uint8* Data = nullptr;
	FTexture2DMipMap* Mip = nullptr;
	UTexture2D* Texture = CreateTransientRGBA(Outer, Size, Size, Data, Mip);
	if (!Texture)
	{
		return nullptr;
	}

	const float C = (Size - 1) * 0.5f;
	const float R = C * 0.62f;

	for (int32 Y = 0; Y < Size; ++Y)
	{
		const float Dy = Y - C;
		for (int32 X = 0; X < Size; ++X)
		{
			const float Dx = X - C;
			float Alpha = 0.0f;

			if (Mode == 0)
			{
				// Равносторонний треугольник ▶, слегка сдвинут вправо для оптического центра.
				const float LeftX = -R * 0.52f;
				const float RightX = R * 0.88f;
				if (Dx >= LeftX - 1.5f && Dx <= RightX + 1.5f)
				{
					const float T = FMath::Clamp((Dx - LeftX) / FMath::Max(RightX - LeftX, 1.0f), 0.0f, 1.0f);
					const float HalfH = (1.0f - T) * R * 0.86f;
					const float EdgeX = FMath::Min(Dx - LeftX, RightX - Dx);
					const float EdgeY = HalfH - FMath::Abs(Dy);
					const float Sdf = FMath::Min(EdgeX, EdgeY);
					Alpha = FMath::Clamp((Sdf + 1.0f) / 1.5f, 0.0f, 1.0f);
				}
			}
			else if (Mode == 1)
			{
				// Предпросмотр (лупа/кольцо как на референсе): чёткое белое кольцо + ножка лупы.
				const float RingR = R * 0.66f;
				const float Stroke = FMath::Max(R * 0.14f, 1.8f);
				const float CenterShift = -R * 0.10f;
				const float RingD = FMath::Abs(FMath::Sqrt(FMath::Square(Dx - CenterShift) + FMath::Square(Dy - CenterShift)) - RingR) - Stroke;
				const float StemD = DistPointToSegment(FVector2f(Dx, Dy),
					FVector2f(CenterShift + RingR * 0.72f, CenterShift + RingR * 0.72f),
					FVector2f(R * 0.92f, R * 0.92f)) - Stroke;
				Alpha = FMath::Clamp((-FMath::Min(RingD, StemD) + 0.8f) / 1.5f, 0.0f, 1.0f);
			}
			else
			{
				// Чёткий крестик ✖ под 45°.
				const float Arm = R * 0.72f;
				const float Stroke = FMath::Max(R * 0.19f, 2.0f);
				const float D1 = DistPointToSegment(FVector2f(Dx, Dy), FVector2f(-Arm, -Arm), FVector2f(Arm, Arm)) - Stroke;
				const float D2 = DistPointToSegment(FVector2f(Dx, Dy), FVector2f(-Arm, Arm), FVector2f(Arm, -Arm)) - Stroke;
				Alpha = FMath::Clamp((-FMath::Min(D1, D2) + 0.8f) / 1.5f, 0.0f, 1.0f);
			}

			const int32 Index = (Y * Size + X) * 4;
			Data[Index + 0] = 255;
			Data[Index + 1] = 255;
			Data[Index + 2] = 255;
			Data[Index + 3] = static_cast<uint8>(Alpha * 255.0f + 0.5f);
		}
	}

	Mip->BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}
