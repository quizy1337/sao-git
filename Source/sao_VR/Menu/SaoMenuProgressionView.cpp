// Copyright Epic Games, Inc. All Rights Reserved.

#include "Menu/SaoMenuProgressionView.h"

#include "Engine/Texture2D.h"
#include "Layout/Geometry.h"
#include "Progression/SaoProgressionSubsystem.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace
{
	FLinearColor SrgbToWidgetTint(float R, float G, float B, float A = 1.0f)
	{
		auto Solve = [](float C)
		{
			const float Clamped = FMath::Clamp(C, 0.0f, 1.0f);
			const float Lin = Clamped <= 0.04045f
				? Clamped / 12.92f
				: FMath::Pow((Clamped + 0.055f) / 1.055f, 2.4f);
			return Lin <= 0.0f ? 0.0f : FMath::Pow(Lin / 1.687f, 1.0f / 0.787f);
		};
		return FLinearColor(Solve(R), Solve(G), Solve(B), FMath::Clamp(A, 0.0f, 1.0f));
	}

	/** Мягкая маска прямоугольника. */
	float BoxMask(float X, float Y, float MinX, float MinY, float MaxX, float MaxY, float Feather)
	{
		const float Dx = FMath::Min(X - MinX, MaxX - X);
		const float Dy = FMath::Min(Y - MinY, MaxY - Y);
		const float D = FMath::Min(Dx, Dy);
		return FMath::Clamp(D / FMath::Max(Feather, 0.001f), 0.0f, 1.0f);
	}

	/** Маска отрезка (капсулы) с радиусом. */
	float SegmentMask(float X, float Y, float Ax, float Ay, float Bx, float By, float Radius, float Feather)
	{
		const float Px = X - Ax;
		const float Py = Y - Ay;
		const float Vx = Bx - Ax;
		const float Vy = By - Ay;
		const float LenSq = FMath::Max(Vx * Vx + Vy * Vy, 0.0001f);
		const float T = FMath::Clamp((Px * Vx + Py * Vy) / LenSq, 0.0f, 1.0f);
		const float Dx = Px - Vx * T;
		const float Dy = Py - Vy * T;
		const float Dist = FMath::Sqrt(Dx * Dx + Dy * Dy);
		return FMath::Clamp((Radius - Dist) / FMath::Max(Feather, 0.001f), 0.0f, 1.0f);
	}

	float CircleMask(float X, float Y, float Cx, float Cy, float Radius, float Feather)
	{
		const float Dx = X - Cx;
		const float Dy = Y - Cy;
		const float Dist = FMath::Sqrt(Dx * Dx + Dy * Dy);
		return FMath::Clamp((Radius - Dist) / FMath::Max(Feather, 0.001f), 0.0f, 1.0f);
	}

	FLinearColor MixColor(const FLinearColor& Base, const FLinearColor& Ink, float Coverage)
	{
		const float C = FMath::Clamp(Coverage, 0.0f, 1.0f);
		FLinearColor Out;
		Out.R = FMath::Lerp(Base.R, Ink.R, C);
		Out.G = FMath::Lerp(Base.G, Ink.G, C);
		Out.B = FMath::Lerp(Base.B, Ink.B, C);
		Out.A = FMath::Lerp(Base.A, Ink.A, C);
		return Out;
	}

	void WritePixel(uint8* Data, int32 Index, const FLinearColor& Color)
	{
		Data[Index + 0] = static_cast<uint8>(FMath::Clamp(Color.B, 0.0f, 1.0f) * 255.0f + 0.5f);
		Data[Index + 1] = static_cast<uint8>(FMath::Clamp(Color.G, 0.0f, 1.0f) * 255.0f + 0.5f);
		Data[Index + 2] = static_cast<uint8>(FMath::Clamp(Color.R, 0.0f, 1.0f) * 255.0f + 0.5f);
		Data[Index + 3] = static_cast<uint8>(FMath::Clamp(Color.A, 0.0f, 1.0f) * 255.0f + 0.5f);
	}

	UTexture2D* CreateTexture(UObject* Outer, int32 Width, int32 Height, const TCHAR* DebugName)
	{
		UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8,
			MakeUniqueObjectName(Outer ? Outer : GetTransientPackage(), UTexture2D::StaticClass(), DebugName));
		if (!Texture || !Texture->GetPlatformData() || Texture->GetPlatformData()->Mips.Num() == 0)
		{
			return nullptr;
		}
		Texture->SRGB = true;
		Texture->Filter = TF_Bilinear;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->NeverStream = true;
		Texture->LODGroup = TEXTUREGROUP_UI;
		return Texture;
	}
}

// ===========================================================================
//  Окно аватара (как на референсе Silica)
// ===========================================================================

UTexture2D* SaoMenuAvatarArt::MakeAvatarCardTexture(UObject* Outer, int32 Width, int32 Height)
{
	UTexture2D* Texture = CreateTexture(Outer, Width, Height, TEXT("SaoAvatarCard"));
	if (!Texture)
	{
		return nullptr;
	}

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	if (!Data)
	{
		Mip.BulkData.Unlock();
		return nullptr;
	}

	const float W = static_cast<float>(Width);
	const float H = static_cast<float>(Height);
	const float Cx = W * 0.5f;
	const float Cy = H * 0.50f;

	const float HeaderY = 80.0f;
	const float FooterY = H - 96.0f;
	constexpr float BorderPx = 2.0f;

	const FLinearColor CardBase(0.953f, 0.957f, 0.965f, 0.985f);
	const FLinearColor CardBorder(0.635f, 0.647f, 0.667f, 0.95f);
	const FLinearColor Ink(0.208f, 0.216f, 0.239f, 0.96f);
	const FLinearColor InkSoft(0.208f, 0.216f, 0.239f, 0.60f);

	// Силуэт: голова + торс + руки + ноги (маски считаются в пикселях).
	auto BodyCoverage = [Cx, Cy, W](float X, float Y) -> float
	{
		const float HeadR = W * 0.039f;
		const float HeadY = Cy - 104.0f;
		const float NeckY = HeadY + HeadR + 4.0f;
		const float ShoulderY = Cy - 70.0f;
		const float HipY = Cy + 48.0f;
		const float FeetY = Cy + 132.0f;

		float Coverage = CircleMask(X, Y, Cx, HeadY, HeadR, 1.2f);
		Coverage = FMath::Max(Coverage, SegmentMask(X, Y, Cx, NeckY, Cx, ShoulderY, 9.0f, 1.2f));

		// Торс: трапеция через две наклонные кромки.
		if (Y >= ShoulderY && Y <= HipY)
		{
			const float T = (Y - ShoulderY) / FMath::Max(HipY - ShoulderY, 1.0f);
			const float HalfW = FMath::Lerp(47.0f, 33.0f, T);
			Coverage = FMath::Max(Coverage, FMath::Clamp((HalfW - FMath::Abs(X - Cx)) / 1.4f, 0.0f, 1.0f));
		}

		// Плечи-скругления.
		Coverage = FMath::Max(Coverage, CircleMask(X, Y, Cx - 42.0f, ShoulderY + 6.0f, 14.0f, 1.2f));
		Coverage = FMath::Max(Coverage, CircleMask(X, Y, Cx + 42.0f, ShoulderY + 6.0f, 14.0f, 1.2f));

		// Руки вниз-в стороны и ноги.
		Coverage = FMath::Max(Coverage, SegmentMask(X, Y, Cx - 48.0f, ShoulderY + 8.0f, Cx - 74.0f, HipY - 6.0f, 11.0f, 1.2f));
		Coverage = FMath::Max(Coverage, SegmentMask(X, Y, Cx + 48.0f, ShoulderY + 8.0f, Cx + 74.0f, HipY - 6.0f, 11.0f, 1.2f));
		Coverage = FMath::Max(Coverage, SegmentMask(X, Y, Cx - 17.0f, HipY - 2.0f, Cx - 21.0f, FeetY, 12.0f, 1.2f));
		Coverage = FMath::Max(Coverage, SegmentMask(X, Y, Cx + 17.0f, HipY - 2.0f, Cx + 21.0f, FeetY, 12.0f, 1.2f));
		Coverage = FMath::Max(Coverage, SegmentMask(X, Y, Cx - 21.0f, FeetY - 2.0f, Cx - 29.0f, FeetY + 2.0f, 8.0f, 1.2f));
		Coverage = FMath::Max(Coverage, SegmentMask(X, Y, Cx + 21.0f, FeetY - 2.0f, Cx + 29.0f, FeetY - 2.0f, 8.0f, 1.2f));
		return Coverage;
	};

	// 12 узлов «снаряжения» вокруг силуэта: по 4 на сторону + 2 сверху + 2 снизу.
	FVector2f Nodes[12];
	{
		int32 NodeIdx = 0;
		const float SideOffsets[4][2] = {
			{ -110.0f, 150.0f }, { -35.0f, 172.0f }, { 40.0f, 172.0f }, { 110.0f, 148.0f }
		};
		for (int32 i = 0; i < 4; ++i)
		{
			Nodes[NodeIdx++] = FVector2f(Cx - SideOffsets[i][1], Cy + SideOffsets[i][0]);
		}
		for (int32 i = 0; i < 4; ++i)
		{
			Nodes[NodeIdx++] = FVector2f(Cx + SideOffsets[i][1], Cy + SideOffsets[i][0]);
		}
		Nodes[NodeIdx++] = FVector2f(Cx - 58.0f, Cy - 182.0f);
		Nodes[NodeIdx++] = FVector2f(Cx + 58.0f, Cy - 182.0f);
		Nodes[NodeIdx++] = FVector2f(Cx - 58.0f, Cy + 150.0f);
		Nodes[NodeIdx++] = FVector2f(Cx + 58.0f, Cy + 150.0f);
	}

	for (int32 Y = 0; Y < Height; ++Y)
	{
		const float Py = Y + 0.5f;
		for (int32 X = 0; X < Width; ++X)
		{
			const float Px = X + 0.5f;

			// Базовая карточка и внешняя рамка.
			FLinearColor Color = CardBase;
			const float BorderMask = 1.0f - BoxMask(Px, Py, BorderPx, BorderPx, W - BorderPx, H - BorderPx, 1.0f);
			Color = MixColor(Color, CardBorder, BorderMask);

			// Разделитель шапки и нижней зоны под кнопку подтверждения.
			const float HeaderLine = 1.0f - FMath::Clamp(FMath::Abs(Py - HeaderY) - 0.5f, 0.0f, 1.0f);
			const float FooterLine = 1.0f - FMath::Clamp(FMath::Abs(Py - FooterY) - 0.5f, 0.0f, 1.0f);
			Color = MixColor(Color, CardBorder, HeaderLine * 0.9f);
			Color = MixColor(Color, CardBorder, FooterLine * 0.9f);

			// Отражение под ногами (очень тихое, как на референсе).
			const float FeetY = Cy + 132.0f;
			if (Py > FeetY + 2.0f && Py < FeetY + 52.0f)
			{
				const float MirrorY = 2.0f * FeetY - Py;
				const float ReflectCoverage = BodyCoverage(Px, MirrorY) * 0.12f *
					FMath::Clamp(1.0f - (Py - FeetY) / 52.0f, 0.0f, 1.0f);
				Color = MixColor(Color, InkSoft, ReflectCoverage);
			}

			// Сам силуэт.
			const float Body = BodyCoverage(Px, Py);
			Color = MixColor(Color, Ink, Body);

			// Выносы к узлам (тонкие серые линии).
			float Spoke = 0.0f;
			for (const FVector2f& Node : Nodes)
			{
				const float AnchorX = Cx + (Node.X > Cx ? 40.0f : -40.0f);
				const float AnchorY = FMath::Clamp(Node.Y, Cy - 55.0f, Cy + 55.0f);
				const float DirX = Node.X - AnchorX;
				const float DirY = Node.Y - AnchorY;
				const float Len = FMath::Sqrt(DirX * DirX + DirY * DirY);
				const float Ux = Len > 0.001f ? DirX / Len : 0.0f;
				const float Uy = Len > 0.001f ? DirY / Len : 0.0f;
				Spoke = FMath::Max(Spoke, SegmentMask(Px, Py,
					AnchorX + Ux * 6.0f, AnchorY + Uy * 6.0f,
					Node.X - Ux * 16.0f, Node.Y - Uy * 16.0f, 1.15f, 1.0f));
			}
			Color = MixColor(Color, CardBorder, Spoke * 0.75f);

			// Узлы: серое кольцо и белый центр.
			for (const FVector2f& Node : Nodes)
			{
				const float RingOuter = CircleMask(Px, Py, Node.X, Node.Y, 16.0f, 1.2f);
				const float RingInner = CircleMask(Px, Py, Node.X, Node.Y, 11.5f, 1.2f);
				const float Ring = FMath::Clamp(RingOuter - RingInner, 0.0f, 1.0f);
				Color = MixColor(Color, CardBorder, Ring);
				const float Dot = CircleMask(Px, Py, Node.X, Node.Y, 9.0f, 1.2f);
				Color = MixColor(Color, FLinearColor(0.99f, 0.99f, 1.0f, 1.0f), Dot);
			}

			WritePixel(Data, (Y * Width + X) * 4, Color);
		}
	}

	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* SaoMenuAvatarArt::MakePointerTriangleTexture(UObject* Outer, int32 Width, int32 Height, bool bPointRight)
{
	UTexture2D* Texture = CreateTexture(Outer, Width, Height, TEXT("SaoMenuPointer"));
	if (!Texture)
	{
		return nullptr;
	}

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	if (!Data)
	{
		Mip.BulkData.Unlock();
		return nullptr;
	}

	const float HalfH = Height * 0.5f;
	for (int32 Y = 0; Y < Height; ++Y)
	{
		const float Py = FMath::Abs((Y + 0.5f) - HalfH) / FMath::Max(HalfH - 1.0f, 1.0f);
		for (int32 X = 0; X < Width; ++X)
		{
			const float U = (X + 0.5f) / static_cast<float>(Width);
			const float Shape = bPointRight ? (1.0f - U - Py) : (U - Py);
			const float Alpha = FMath::Clamp(Shape * Width / 1.5f, 0.0f, 1.0f);
			WritePixel(Data, (Y * Width + X) * 4, FLinearColor(0.973f, 0.976f, 0.984f, Alpha));
		}
	}

	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

// ===========================================================================
//  Тёмная панель и кнопка меню прокачки
// ===========================================================================

UTexture2D* SaoMenuProgArt::MakePanelTexture(UObject* Outer, int32 Width, int32 Height)
{
	UTexture2D* Texture = CreateTexture(Outer, Width, Height, TEXT("SaoProgPanel"));
	if (!Texture)
	{
		return nullptr;
	}

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	if (!Data)
	{
		Mip.BulkData.Unlock();
		return nullptr;
	}

	const float W = static_cast<float>(Width);
	const float H = static_cast<float>(Height);
	constexpr float BorderPx = 1.5f;

	for (int32 Y = 0; Y < Height; ++Y)
	{
		const float Py = Y + 0.5f;
		for (int32 X = 0; X < Width; ++X)
		{
			const float Px = X + 0.5f;

			const float TopGlow = FMath::Clamp(1.0f - Py / (H * 0.55f), 0.0f, 1.0f);
			FLinearColor Color(
				0.020f + 0.014f * TopGlow,
				0.030f + 0.018f * TopGlow,
				0.050f + 0.026f * TopGlow,
				0.90f);

			// Тонкая сетка голограммы.
			const float GridX = FMath::Clamp((FMath::Fmod(Px, 56.0f) - 27.5f) / 1.2f, 0.0f, 1.0f);
			const float GridY = FMath::Clamp((FMath::Fmod(Py, 56.0f) - 27.5f) / 1.2f, 0.0f, 1.0f);
			const float Grid = FMath::Max(GridX, GridY) * 0.028f;
			Color.R += Grid;
			Color.G += Grid * 1.15f;
			Color.B += Grid * 1.35f;

			// Рамка и внутренняя светлая кромка.
			const float BorderMask = 1.0f - BoxMask(Px, Py, BorderPx, BorderPx, W - BorderPx, H - BorderPx, 1.0f);
			Color.R = FMath::Lerp(Color.R, 0.46f, BorderMask * 0.55f);
			Color.G = FMath::Lerp(Color.G, 0.53f, BorderMask * 0.55f);
			Color.B = FMath::Lerp(Color.B, 0.62f, BorderMask * 0.55f);
			Color.A = FMath::Lerp(Color.A, 0.95f, BorderMask);

			WritePixel(Data, (Y * Width + X) * 4, Color);
		}
	}

	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

UTexture2D* SaoMenuProgArt::MakeRoundedRectTexture(UObject* Outer, int32 Width, int32 Height, float CornerPx)
{
	UTexture2D* Texture = CreateTexture(Outer, Width, Height, TEXT("SaoProgButton"));
	if (!Texture)
	{
		return nullptr;
	}

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	if (!Data)
	{
		Mip.BulkData.Unlock();
		return nullptr;
	}

	const float HalfW = Width * 0.5f;
	const float HalfH = Height * 0.5f;
	const float InnerW = FMath::Max(HalfW - CornerPx, 0.0f);
	const float InnerH = FMath::Max(HalfH - CornerPx, 0.0f);

	for (int32 Y = 0; Y < Height; ++Y)
	{
		for (int32 X = 0; X < Width; ++X)
		{
			const float Dx = FMath::Max(FMath::Abs(X + 0.5f - HalfW) - InnerW, 0.0f);
			const float Dy = FMath::Max(FMath::Abs(Y + 0.5f - HalfH) - InnerH, 0.0f);
			const float Dist = FMath::Sqrt(Dx * Dx + Dy * Dy);
			const float Alpha = FMath::Clamp((CornerPx - Dist) / 1.4f, 0.0f, 1.0f);
			WritePixel(Data, (Y * Width + X) * 4, FLinearColor(1.0f, 1.0f, 1.0f, Alpha));
		}
	}

	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

// ===========================================================================
//  USaoProgGraphLayerWidget
// ===========================================================================

void USaoProgGraphLayerWidget::EnsureBrushes()
{
	if (bBrushesReady)
	{
		return;
	}

	WhiteTexture = CreateTexture(this, 4, 4, TEXT("SaoProgWhite"));
	if (WhiteTexture)
	{
		FTexture2DMipMap& Mip = WhiteTexture->GetPlatformData()->Mips[0];
		uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		if (Data)
		{
			FMemory::Memset(Data, 255, 4 * 4 * 4);
		}
		Mip.BulkData.Unlock();
		WhiteTexture->UpdateResource();
	}

	CircleTexture = CreateTexture(this, 128, 128, TEXT("SaoProgCircle"));
	if (CircleTexture)
	{
		FTexture2DMipMap& Mip = CircleTexture->GetPlatformData()->Mips[0];
		uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		if (Data)
		{
			const float Center = 63.5f;
			const float Radius = 62.0f;
			for (int32 Y = 0; Y < 128; ++Y)
			{
				for (int32 X = 0; X < 128; ++X)
				{
					const float Dx = X - Center;
					const float Dy = Y - Center;
					const float Dist = FMath::Sqrt(Dx * Dx + Dy * Dy);
					const float Alpha = FMath::Clamp((Radius - Dist) / 1.5f, 0.0f, 1.0f);
					WritePixel(Data, (Y * 128 + X) * 4, FLinearColor(1.0f, 1.0f, 1.0f, Alpha));
				}
			}
		}
		Mip.BulkData.Unlock();
		CircleTexture->UpdateResource();
	}

	PanelTexture = SaoMenuProgArt::MakePanelTexture(this, 780, 400);

	auto InitBrush = [](FSlateBrush& Brush, UTexture2D* Texture)
	{
		Brush = FSlateBrush();
		Brush.DrawAs = ESlateBrushDrawType::Image;
		Brush.TintColor = FSlateColor(FLinearColor::White);
		if (Texture)
		{
			Brush.SetResourceObject(Texture);
			Brush.ImageSize = FVector2f(Texture->GetSizeX(), Texture->GetSizeY());
		}
	};

	InitBrush(WhiteBrush, WhiteTexture);
	InitBrush(CircleBrush, CircleTexture);
	InitBrush(PanelBrush, PanelTexture);
	bBrushesReady = true;
}

FLinearColor USaoProgGraphLayerWidget::BranchColor(ESaoProgressionBranch Branch)
{
	switch (Branch)
	{
	case ESaoProgressionBranch::Vitality:
		return SrgbToWidgetTint(0.86f, 0.22f, 0.34f);
	case ESaoProgressionBranch::Blade:
		return SrgbToWidgetTint(0.94f, 0.52f, 0.06f);
	case ESaoProgressionBranch::Skill:
		return SrgbToWidgetTint(0.26f, 0.56f, 0.96f);
	case ESaoProgressionBranch::Agility:
		return SrgbToWidgetTint(0.16f, 0.74f, 0.66f);
	default:
		return SrgbToWidgetTint(0.90f, 0.92f, 0.96f);
	}
}

void USaoProgGraphLayerWidget::SetViewState(
	const FSaoProgressionViewModel& InModel,
	int32 InSelectedNode,
	int32 InPressedNode,
	float InAlpha,
	float InAnimTime,
	float InUpgradeFlash,
	bool bInCanUpgradeSelected)
{
	ViewModel = InModel;
	SelectedNode = InSelectedNode;
	PressedNode = InPressedNode;
	PanelAlpha = FMath::Clamp(InAlpha, 0.0f, 1.0f);
	AnimTime = InAnimTime;
	UpgradeFlash = FMath::Clamp(InUpgradeFlash, 0.0f, 1.0f);
	bCanUpgradeSelected = bInCanUpgradeSelected;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void USaoProgGraphLayerWidget::DrawBox(FSlateWindowElementList& Out, uint32 Layer, const FGeometry& Geometry,
	const FVector2f& TopLeft, const FVector2f& Size, const FLinearColor& Color) const
{
	if (Size.X <= 0.0f || Size.Y <= 0.0f || Color.A <= 0.001f)
	{
		return;
	}
	const FPaintGeometry PaintGeometry = Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(1.0f, TopLeft));
	FSlateDrawElement::MakeBox(Out, Layer, PaintGeometry, &WhiteBrush, ESlateDrawEffect::None, Color);
}

void USaoProgGraphLayerWidget::DrawCircle(FSlateWindowElementList& Out, uint32 Layer, const FGeometry& Geometry,
	const FVector2f& Center, float RadiusPx, const FLinearColor& Color) const
{
	const FVector2f Size(RadiusPx * 2.0f, RadiusPx * 2.0f);
	const FPaintGeometry PaintGeometry = Geometry.ToPaintGeometry(Size,
		FSlateLayoutTransform(1.0f, Center - Size * 0.5f));
	FSlateDrawElement::MakeBox(Out, Layer, PaintGeometry, &CircleBrush, ESlateDrawEffect::None, Color);
}

void USaoProgGraphLayerWidget::DrawPolyline(FSlateWindowElementList& Out, uint32 Layer, const FGeometry& Geometry,
	const TArray<FVector2f>& Points, const FLinearColor& Color, float Thickness) const
{
	if (Points.Num() < 2 || Color.A <= 0.001f)
	{
		return;
	}
	FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), TArray<FVector2f>(Points),
		ESlateDrawEffect::None, Color, true, Thickness);
}

void USaoProgGraphLayerWidget::DrawCircleOutline(FSlateWindowElementList& Out, uint32 Layer, const FGeometry& Geometry,
	const FVector2f& Center, float RadiusPx, const FLinearColor& Color, float Thickness) const
{
	constexpr int32 Steps = 72;
	TArray<FVector2f> Points;
	Points.Reserve(Steps + 1);
	for (int32 i = 0; i <= Steps; ++i)
	{
		const float Angle = 2.0f * UE_PI * static_cast<float>(i) / static_cast<float>(Steps);
		Points.Add(Center + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * RadiusPx);
	}
	DrawPolyline(Out, Layer, Geometry, Points, Color, Thickness);
}

void USaoProgGraphLayerWidget::DrawArc(FSlateWindowElementList& Out, uint32 Layer, const FGeometry& Geometry,
	const FVector2f& Center, float RadiusPx, float StartDeg, float EndDeg,
	const FLinearColor& Color, float Thickness) const
{
	const int32 Steps = FMath::Max(3, FMath::RoundToInt(FMath::Abs(EndDeg - StartDeg) / 4.0f));
	TArray<FVector2f> Points;
	Points.Reserve(Steps + 1);
	for (int32 i = 0; i <= Steps; ++i)
	{
		const float Deg = FMath::Lerp(StartDeg, EndDeg, static_cast<float>(i) / static_cast<float>(Steps));
		const float Rad = FMath::DegreesToRadians(Deg);
		Points.Add(Center + FVector2f(FMath::Cos(Rad), FMath::Sin(Rad)) * RadiusPx);
	}
	DrawPolyline(Out, Layer, Geometry, Points, Color, Thickness);
}

int32 USaoProgGraphLayerWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 SuperLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements,
		LayerId, InWidgetStyle, bParentEnabled);

	if (PanelAlpha <= 0.001f)
	{
		return SuperLayer;
	}

	const_cast<USaoProgGraphLayerWidget*>(this)->EnsureBrushes();

	const float A = PanelAlpha;
	int32 Layer = SuperLayer + 1;

	const FVector2f GraphCenter(PanelW * 0.5f, PanelH * 0.5f + 10.0f);

	// --- связи (тонкие тёмные линии, как на референсе Player Growth) ---
	const TArray<FSaoProgressionNodeDef>& Defs = USaoProgressionSubsystem::GetNodeDefs();
	const TArray<FSaoProgressionEdgeDef>& Edges = USaoProgressionSubsystem::GetEdgeDefs();

	auto NodeLocalCenter = [&GraphCenter, &Defs](int32 Id) -> FVector2f
	{
		if (!Defs.IsValidIndex(Id))
		{
			return GraphCenter;
		}
		return GraphCenter + FVector2f(Defs[Id].GraphOffset.X * 1.85f, Defs[Id].GraphOffset.Y * 1.0f);
	};

	for (const FSaoProgressionEdgeDef& Edge : Edges)
	{
		if (!Defs.IsValidIndex(Edge.FromId) || !Defs.IsValidIndex(Edge.ToId))
		{
			continue;
		}
		const FVector2f From = NodeLocalCenter(Edge.FromId);
		const FVector2f To = NodeLocalCenter(Edge.ToId);
		const FVector2f Dir = (To - From).GetSafeNormal();
		const FVector2f Start = From + Dir * (Defs[Edge.FromId].RadiusPx + 3.0f);
		const FVector2f End = To - Dir * (Defs[Edge.ToId].RadiusPx + 3.0f);
		const bool bTouchesSelected = (Edge.FromId == SelectedNode || Edge.ToId == SelectedNode);
		const FLinearColor LinkColor = bTouchesSelected
			? SrgbToWidgetTint(0.93f, 0.55f, 0.05f, 0.95f * A)
			: SrgbToWidgetTint(0.12f, 0.13f, 0.15f, 0.90f * A);
		TArray<FVector2f> Points;
		Points.Add(Start);
		Points.Add(End);
		DrawPolyline(OutDrawElements, Layer + 3, AllottedGeometry, Points, LinkColor, bTouchesSelected ? 2.8f : 2.0f);
	}

	// --- узлы ---
	for (int32 Id = 0; Id < Defs.Num(); ++Id)
	{
		const FSaoProgressionNodeDef& Def = Defs[Id];
		const FVector2f Center = NodeLocalCenter(Id);
		const bool bSelected = (Id == SelectedNode);
		const bool bPressed = (Id == PressedNode);
		const bool bRoot = (Id == 0);

		if (bSelected)
		{
			const float Pulse = 0.55f + 0.45f * FMath::Sin(AnimTime * 3.4f);
			DrawCircle(OutDrawElements, Layer + 3, AllottedGeometry, Center,
				Def.RadiusPx * 1.55f, SrgbToWidgetTint(0.95f, 0.66f, 0.10f, 0.18f * Pulse * A));
		}

		const FLinearColor Disc = (bRoot || bSelected)
			? SrgbToWidgetTint(0.95f, 0.63f, 0.08f, 0.99f * A)
			: SrgbToWidgetTint(0.16f, 0.17f, 0.19f, 0.97f * A);
		DrawCircle(OutDrawElements, Layer + 4, AllottedGeometry, Center, Def.RadiusPx + 1.5f,
			SrgbToWidgetTint(0.08f, 0.09f, 0.10f, 0.55f * A));
		DrawCircle(OutDrawElements, Layer + 5, AllottedGeometry, Center, Def.RadiusPx, Disc);

		if (bPressed)
		{
			DrawCircle(OutDrawElements, Layer + 6, AllottedGeometry, Center, Def.RadiusPx * 0.94f,
				FLinearColor(1.0f, 1.0f, 1.0f, 0.26f * A));
		}

		if (UpgradeFlash > 0.0f && bSelected)
		{
			const float Radius = Def.RadiusPx + 10.0f + (1.0f - UpgradeFlash) * 54.0f;
			DrawCircleOutline(OutDrawElements, Layer + 7, AllottedGeometry, Center, Radius,
				FLinearColor(1.0f, 0.82f, 0.40f, UpgradeFlash * 0.75f * A), 3.0f);
		}
	}

	return Layer + 8;
}
