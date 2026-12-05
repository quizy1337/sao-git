// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoBladeTrailComponent.h"

#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoTrail, Log, All);

USaoBladeTrailComponent::USaoBladeTrailComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;

	// Шлейф — только картинка: ни коллизий, ни теней, ни оверлапов.
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCastShadow(false);
	SetCanEverAffectNavigation(false);
	bUseAsyncCooking = false;

	// Прозрачная геометрия должна рисоваться после обычной — иначе лента «проваливается».
	SetTranslucentSortPriority(10);
}

void USaoBladeTrailComponent::OnRegister()
{
	Super::OnRegister();

	if (GetMaterial(0))
	{
		SetTrailMaterial(GetMaterial(0));
	}
}

void USaoBladeTrailComponent::SetTrailMaterial(UMaterialInterface* InMaterial)
{
	if (!InMaterial)
	{
		return;
	}

	// Параметры (TrailColor/TrailIntensity) живут на MID, чтобы менять цвет без пересборки меша.
	TrailMaterialDynamic = UMaterialInstanceDynamic::Create(InMaterial, this);
	SetMaterial(0, TrailMaterialDynamic);
	TrailMaterialDynamic->SetVectorParameterValue(TEXT("TrailColor"), TrailColor);
	// Материал по умолчанию рассчитан на аддитивную яркость и в упор выжигает кадр
	// в белую заливку; множитель выносим в настройку.
	TrailMaterialDynamic->SetScalarParameterValue(TEXT("TrailIntensity"), MaterialIntensity);
}

void USaoBladeTrailComponent::SetTrailColor(const FLinearColor& InColor)
{
	TrailColor = InColor;
	if (TrailMaterialDynamic)
	{
		TrailMaterialDynamic->SetVectorParameterValue(TEXT("TrailColor"), TrailColor);
	}
}

void USaoBladeTrailComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	UWorld* World = GetWorld();
	if (!World || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	FVector TipPos = FVector::ZeroVector;
	FVector BasePos = FVector::ZeroVector;
	if (!OnGetBladeSpan.IsBound() || !OnGetBladeSpan.Execute(TipPos, BasePos))
	{
		return;
	}

	// Скорость кончика считаем по смещению за кадр — так же, как её чувствует игрок.
	LastTipSpeed = 0.0f;
	if (bHasPrevTip)
	{
		LastTipSpeed = static_cast<float>(FVector::Dist(TipPos, PrevTip) / DeltaTime);
	}
	PrevTip = TipPos;
	bHasPrevTip = true;

	const double Now = World->GetTimeSeconds();

	// Пишем сэмпл только при настоящем взмахе — иначе шлейф висел бы постоянно.
	bEmitting = LastTipSpeed >= MinTipSpeed;
	if (bEmitting)
	{
		FSample& Sample = Samples.AddDefaulted_GetRef();
		Sample.Base = BasePos;
		Sample.Tip = TipPos;
		Sample.Time = Now;

		// Лента не должна разрастаться: держим не больше MaxSamples.
		if (Samples.Num() > FMath::Max(MaxSamples, 2))
		{
			Samples.RemoveAt(0, Samples.Num() - FMath::Max(MaxSamples, 2), EAllowShrinking::No);
		}
	}

	// Старые сэмплы умирают по времени жизни.
	while (Samples.Num() > 0 && (Now - Samples[0].Time) > SampleLifeTime)
	{
		Samples.RemoveAt(0, 1, EAllowShrinking::No);
	}

	if (Samples.Num() >= 2)
	{
		RebuildMeshSection();
		LastBuildTime = Now;
	}
	else if (LastBuildTime > 0.0)
	{
		ClearTrail();
	}
}

void USaoBladeTrailComponent::RebuildMeshSection()
{
	const int32 NumSamples = Samples.Num();
	const int32 FixedSamples = FMath::Max(MaxSamples, 2);
	const int32 NumVerts = FixedSamples * 2;

	// Секция создаётся ОДИН раз на фиксированное число вершин. UpdateMeshSection
	// требует того же количества вершин, зато не пересоздаёт RHI-буферы и не
	// аллоцирует три TArray на каждый кадр взмаха. Недостающие сэмплы хвоста
	// вырождаются в последнюю точку (нулевая площадь) с alpha=0.
	if (!bSectionCreated || BuiltMaxSamples != FixedSamples)
	{
		TrailVertices.SetNumUninitialized(NumVerts);
		TrailColors.SetNumUninitialized(NumVerts);
		// Первичное создание секции получает эти буферы до покадрового заполнения,
		// поэтому даём определённый ноль, а не uninitialized-мусор.
		for (int32 Index = 0; Index < NumVerts; ++Index)
		{
			TrailVertices[Index] = FVector::ZeroVector;
			TrailColors[Index] = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
		}

		TrailTriangles.Reset();
		TrailTriangles.Reserve((FixedSamples - 1) * 6);
		for (int32 Index = 0; Index < FixedSamples - 1; ++Index)
		{
			const int32 A = Index * 2;
			const int32 B = A + 1;
			const int32 C = A + 2;
			const int32 D = A + 3;

			TrailTriangles.Add(A);
			TrailTriangles.Add(C);
			TrailTriangles.Add(B);

			TrailTriangles.Add(B);
			TrailTriangles.Add(C);
			TrailTriangles.Add(D);
		}

		// bCreateCollision = false: шлейф не участвует в физике.
		CreateMeshSection_LinearColor(
			0,
			TrailVertices,
			TrailTriangles,
			TArray<FVector>(),
			TArray<FVector2D>(),
			TrailColors,
			TArray<FProcMeshTangent>(),
			false,
			/*bSRGBConversion=*/false);

		bSectionCreated = true;
		BuiltMaxSamples = FixedSamples;
	}

	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : Samples.Last().Time;

	// CreateMeshSection ждёт вершины В ЛОКАЛЬНОЙ системе компонента, а сэмплы сняты в мире.
	// Компонент висит на мече, поэтому без этого перевода ленту дополнительно поворачивало
	// трансформом оружия — и шлейф уезжал поперёк клинка («крест» из меча и шлейфа).
	const FTransform WorldToLocal = GetComponentTransform().Inverse();

	const FVector TailPoint = NumSamples > 0
		? WorldToLocal.TransformPosition(Samples.Last().Tip)
		: FVector::ZeroVector;

	for (int32 Index = 0; Index < FixedSamples; ++Index)
	{
		const int32 V0 = Index * 2;

		if (Index < NumSamples)
		{
			const FSample& Sample = Samples[Index];

			// Свежий сэмпл яркий, хвост гаснет: затухание считается по возрасту.
			const double Age = Now - Sample.Time;
			const double AgeAlpha = FMath::Clamp(1.0 - Age / FMath::Max(static_cast<double>(SampleLifeTime), 0.001), 0.0, 1.0);
			float Fade = static_cast<float>(FMath::Pow(AgeAlpha, FMath::Max(FadePower, 0.1f)));

			// Передний край (самый новый сэмпл) чуть прозрачнее: без резкой кромки.
			if (Index == NumSamples - 1 && NumSamples > 1)
			{
				Fade *= FMath::Clamp(FrontEdgeAlpha, 0.0f, 1.0f);
			}

			const float Rgb = Fade * Brightness;

			// Шлейф идёт только по внешней доле клинка: внутренняя точка — на 2/3
			// от пятки, то есть на границе внешней трети. Резкой кромки там нет:
			// альфа внутреннего края почти нулевая (InnerEdgeAlpha).
			const float SpanFraction = 1.0f - FMath::Clamp(LengthFraction, 0.05f, 1.0f);
			const FVector InnerWorld = FMath::Lerp(Sample.Base, Sample.Tip, SpanFraction);

			TrailVertices[V0] = WorldToLocal.TransformPosition(InnerWorld);
			TrailVertices[V0 + 1] = WorldToLocal.TransformPosition(Sample.Tip);

			const float InnerAlpha = Fade * FMath::Clamp(InnerEdgeAlpha, 0.0f, 1.0f);
			const float InnerRgb = Rgb * FMath::Clamp(InnerEdgeAlpha, 0.0f, 1.0f);
			TrailColors[V0] = FLinearColor(InnerRgb, InnerRgb, InnerRgb, InnerAlpha);
			TrailColors[V0 + 1] = FLinearColor(Rgb, Rgb, Rgb, Fade);
		}
		else
		{
			TrailVertices[V0] = TailPoint;
			TrailVertices[V0 + 1] = TailPoint;
			TrailColors[V0] = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
			TrailColors[V0 + 1] = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
		}
	}

	UpdateMeshSection_LinearColor(
		0,
		TrailVertices,
		TArray<FVector>(),
		TArray<FVector2D>(),
		TrailColors,
		TArray<FProcMeshTangent>(),
		/*bSRGBConversion=*/false);
}

void USaoBladeTrailComponent::ClearTrail()
{
	Samples.Reset();
	ClearAllMeshSections();
	bSectionCreated = false;
	BuiltMaxSamples = -1;
	LastBuildTime = 0.0;
	bEmitting = false;
}

int32 USaoBladeTrailComponent::GetTrailVertexCount()
{
	const FProcMeshSection* Section = GetProcMeshSection(0);
	return Section ? Section->ProcVertexBuffer.Num() : 0;
}

int32 USaoBladeTrailComponent::GetTrailTriangleCount()
{
	const FProcMeshSection* Section = GetProcMeshSection(0);
	return Section ? Section->ProcIndexBuffer.Num() / 3 : 0;
}

void USaoBladeTrailComponent::GetTrailVerticesWorld(TArray<FVector>& OutVertices)
{
	OutVertices.Reset();
	if (const FProcMeshSection* Section = GetProcMeshSection(0))
	{
		const FTransform& ToWorld = GetComponentTransform();
		OutVertices.Reserve(Section->ProcVertexBuffer.Num());
		for (const FProcMeshVertex& Vertex : Section->ProcVertexBuffer)
		{
			OutVertices.Add(ToWorld.TransformPosition(Vertex.Position));
		}
	}
}