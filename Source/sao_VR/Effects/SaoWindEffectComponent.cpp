// Copyright Epic Games, Inc. All Rights Reserved.

#include "Effects/SaoWindEffectComponent.h"

#include "Audio/SaoAudioSubsystem.h"
#include "Components/AudioComponent.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "VRPlayerPawn.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoEffects, Log, All);

namespace
{
	/** Тот же unlit-материал, что у шлейфа клинка и осколков смерти. */
	const TCHAR* const GWindTrailMaterialPath = TEXT("/Game/Skills/Materials/M_SaoTrail.M_SaoTrail");

	constexpr int32 VertsPerStreak = 6;		// 2 станции (хвост/голова) x 3 колонки (край/центр/край)
	constexpr int32 TrisPerStreak = 8;		// 2 квада, каждая грань продублирована намоткой

	/** Хвост/голова: колонки слева-центр-справа. */
	constexpr int32 TailLeft = 0;
	constexpr int32 TailCenter = 1;
	constexpr int32 TailRight = 2;
	constexpr int32 HeadLeft = 3;
	constexpr int32 HeadCenter = 4;
	constexpr int32 HeadRight = 5;
}

USaoWindEffectComponent::USaoWindEffectComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	// Как шлейф клинка: считаем в конце кадра, когда поза шлема уже применена.
	PrimaryComponentTick.TickGroup = TG_PostPhysics;

	// Ветер — только картинка: ни коллизий, ни теней, ни навигации, ни оверлапов.
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCastShadow(false);
	SetCanEverAffectNavigation(false);
	bUseAsyncCooking = false;

	// Прозрачная геометрия поверх остальных полупрозрачных эффектов (шлейф = 10).
	SetTranslucentSortPriority(30);

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MaterialFinder(GWindTrailMaterialPath);
	if (MaterialFinder.Succeeded())
	{
		TrailMaterial = MaterialFinder.Object;
	}
}

void USaoWindEffectComponent::BeginPlay()
{
	Super::BeginPlay();

	// Ветер — картинка в глазах локального игрока. У реплицированной копии чужой
	// пешки полосы строить незачем, поэтому тик выключаем целиком; геометрию,
	// видимость и материал не трогаем. Standalone не трогаем вовсе: зритель один.
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Standalone)
	{
		return;
	}

	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (!OwnerPawn)
	{
		// Не пешка (ручной спавн в тестовой карте) — сети нет, тик оставляем.
		return;
	}

	// Тот же предикат, что у пешки: не дублируем логику, а спрашиваем её.
	bool bLocalViewer = false;
	if (const AVRPlayerPawn* VRPawn = Cast<AVRPlayerPawn>(OwnerPawn))
	{
		bLocalViewer = VRPawn->IsLocalViewerPawn();
	}
	else
	{
		bLocalViewer = OwnerPawn->IsLocallyControlled();
	}

	// На клиенте BeginPlay успевает раньше AcknowledgePossession: контроллера
	// ещё нет, IsLocallyControlled() = false, но пешка уже наша (AutonomousProxy).
	// Без этой поправки локальный игрок терял бы ветер навсегда.
	if (!bLocalViewer && OwnerPawn->GetLocalRole() == ROLE_AutonomousProxy)
	{
		bLocalViewer = true;
	}

	// Слушающий сервер: у пешки хоста в BeginPlay контроллера ещё нет, а роль —
	// Authority, ровно как у копий удалённых игроков. Различить их здесь нечем,
	// поэтому оставляем тик: выключить ветер хосту хуже, чем сэкономить на сервере.
	if (!bLocalViewer && World->GetNetMode() == NM_ListenServer
		&& OwnerPawn->GetLocalRole() == ROLE_Authority)
	{
		bLocalViewer = true;
	}

	if (!bLocalViewer)
	{
		SetComponentTickEnabled(false);
	}
}

void USaoWindEffectComponent::OnRegister()
{
	Super::OnRegister();

	// Параметры полос и сетка индексов зависят от MaxStreaks, а он мог быть
	// изменён в дефолтах класса уже после конструктора CDO.
	RebuildStreakParams();

	UMaterialInterface* BaseMaterial = TrailMaterial ? TrailMaterial.Get() : GetMaterial(0);
	if (!BaseMaterial)
	{
		UE_LOG(LogSaoEffects, Warning,
			TEXT("ветер: материал %s не найден — полосы будут невидимы"), GWindTrailMaterialPath);
		return;
	}

	// Параметры (TrailColor/TrailIntensity) живут на MID, чтобы тон и яркость
	// менялись без пересборки меша — как у шлейфа клинка.
	TrailMaterialDynamic = UMaterialInstanceDynamic::Create(BaseMaterial, this);
	if (TrailMaterialDynamic)
	{
		SetMaterial(0, TrailMaterialDynamic);
		TrailMaterialDynamic->SetVectorParameterValue(TEXT("TrailColor"), TrailColor);
		TrailMaterialDynamic->SetScalarParameterValue(TEXT("TrailIntensity"), TrailIntensity);
	}
}

void USaoWindEffectComponent::UpdateWindFromSpeed(float SpeedCmPerSecond)
{
	// Сглаживание делает TickComponent: пешка и компонент тикают в разных
	// tick-группах, и складывать dt дважды нельзя.
	TargetIntensity = ComputeIntensityForSpeed(SpeedCmPerSecond);
}

void USaoWindEffectComponent::SetWindIntensity(float InIntensity)
{
	TargetIntensity = FMath::Clamp(InIntensity, 0.0f, 1.0f);
}

float USaoWindEffectComponent::ComputeIntensityForSpeed(float SpeedCmPerSecond) const
{
	if (SpeedCmPerSecond <= WalkSpeedThresholdCmPerSecond)
	{
		// Стоим или топчемся на месте: в покое ветра нет совсем.
		return 0.0f;
	}

	if (SpeedCmPerSecond >= DashSpeedCmPerSecond)
	{
		return FMath::Clamp(DashIntensity, 0.0f, 1.0f);
	}

	const float WalkMin = FMath::Max(0.0f, FMath::Min(WalkIntensityMin, WalkIntensityMax));
	const float WalkMax = FMath::Clamp(WalkIntensityMax, 0.0f, 1.0f);

	if (SpeedCmPerSecond <= WalkSpeedFullCmPerSecond)
	{
		// Спокойная ходьба: 0.35..0.6 — требование quizy.
		const float Alpha = (SpeedCmPerSecond - WalkSpeedThresholdCmPerSecond) /
			FMath::Max(1.0f, WalkSpeedFullCmPerSecond - WalkSpeedThresholdCmPerSecond);
		return FMath::Lerp(WalkMin, WalkMax, FMath::Clamp(Alpha, 0.0f, 1.0f));
	}

	// Между полной ходьбой и выпадом — подводка к 1.0 (рывок, падение).
	const float Alpha = (SpeedCmPerSecond - WalkSpeedFullCmPerSecond) /
		FMath::Max(1.0f, DashSpeedCmPerSecond - WalkSpeedFullCmPerSecond);
	return FMath::Lerp(WalkMax, FMath::Clamp(DashIntensity, 0.0f, 1.0f), FMath::Clamp(Alpha, 0.0f, 1.0f));
}

void USaoWindEffectComponent::RebuildStreakParams()
{
	// Смена MaxStreaks меняет число вершин секции — старую геометрию надо снести.
	ClearWindGeometry();

	Streaks.Reset(FMath::Max(1, MaxStreaks));

	// Фиксированный seed: рисунок ветра одинаков между запусками и кадрами,
	// полосы не «пересобираются» случайно.
	FRandomStream Stream(0x5A0EFFEC);
	constexpr float GoldenAngleRad = 2.39996323f;

	for (int32 Index = 0; Index < MaxStreaks; ++Index)
	{
		FSaoWindStreak Streak;

		// Золотое сечение по кругу: даже первые 6 полос из 18 распределены
		// равномерно вокруг взгляда, без «кучи» в одну сторону.
		const float AngleRad = Index * GoldenAngleRad + Stream.FRandRange(-0.22f, 0.22f);
		Streak.LateralDir = FVector2D(FMath::Cos(AngleRad), FMath::Sin(AngleRad));

		Streak.PhaseOffset = FMath::Frac(Index * 0.6180339887f + Stream.FRandRange(0.0f, 0.08f));
		Streak.Phase = Streak.PhaseOffset;
		Streak.PeriodScale = Stream.FRandRange(0.85f, 1.25f);
		Streak.StartAngleRad = FMath::DegreesToRadians(
			Stream.FRandRange(FMath::Min(StartAngleMinDeg, StartAngleMaxDeg), FMath::Max(StartAngleMinDeg, StartAngleMaxDeg)));
		Streak.EndAngleRad = FMath::DegreesToRadians(
			Stream.FRandRange(FMath::Min(EndAngleMinDeg, EndAngleMaxDeg), FMath::Max(EndAngleMinDeg, EndAngleMaxDeg)));
		Streak.Brightness = Stream.FRandRange(0.65f, 1.0f);

		Streaks.Add(Streak);
	}

	// Сетка индексов постоянна: 6 вершин и 8 треугольников на полосу.
	TriangleBuffer.Reset(MaxStreaks * TrisPerStreak * 3);
	for (int32 Index = 0; Index < MaxStreaks; ++Index)
	{
		const int32 Base = Index * VertsPerStreak;

		// Квад «хвост -> голова», левая и правая половины полосы.
		const int32 Quads[2][4] =
		{
			{ Base + TailLeft,   Base + TailCenter, Base + HeadCenter, Base + HeadLeft  },
			{ Base + TailCenter, Base + TailRight,  Base + HeadRight,  Base + HeadCenter }
		};

		for (int32 Quad = 0; Quad < 2; ++Quad)
		{
			const int32 A = Quads[Quad][0];
			const int32 B = Quads[Quad][1];
			const int32 C = Quads[Quad][2];
			const int32 D = Quads[Quad][3];

			// Материал односторонний (как у осколков смерти), а полоса летит
			// под углом к камере — рисуем обе намотки, чтобы не пропадала.
			TriangleBuffer.Add(A); TriangleBuffer.Add(B); TriangleBuffer.Add(C);
			TriangleBuffer.Add(A); TriangleBuffer.Add(C); TriangleBuffer.Add(D);
			TriangleBuffer.Add(C); TriangleBuffer.Add(B); TriangleBuffer.Add(A);
			TriangleBuffer.Add(D); TriangleBuffer.Add(C); TriangleBuffer.Add(A);
		}
	}

	VertexBuffer.SetNumZeroed(MaxStreaks * VertsPerStreak);
	NormalBuffer.SetNumZeroed(MaxStreaks * VertsPerStreak);
	UVBuffer.SetNumZeroed(MaxStreaks * VertsPerStreak);
	ColorBuffer.SetNumZeroed(MaxStreaks * VertsPerStreak);
	TangentBuffer.SetNumZeroed(MaxStreaks * VertsPerStreak);
	ActiveStreakCount = 0;
}

FVector USaoWindEffectComponent::ComputeStreakPoint(const FSaoWindStreak& Streak, float Phase) const
{
	// Локальные оси камеры: X — вперёд по взгляду, Y — вправо, Z — вверх.
	// Глубина падает от FarDepthCm к NearDepthCm (ветер летит В ЛИЦО), а угол
	// от оси взгляда растёт — в кадре полоса бежит от центра к краю и уходит
	// за границу обзора. Именно поэтому центр кадра остаётся чистым: рождение
	// полосы — не ближе StartAngleMinDeg, а к центру её не пускает геометрия.
	const float Depth = FMath::Lerp(FarDepthCm, FMath::Max(NearDepthCm, 1.0f), FMath::Clamp(Phase, 0.0f, 1.0f));
	const float Angle = FMath::Lerp(Streak.StartAngleRad, Streak.EndAngleRad, FMath::Clamp(Phase, 0.0f, 1.0f));
	const float Radius = Depth * FMath::Tan(Angle);

	return FVector(Depth, Streak.LateralDir.X * Radius, Streak.LateralDir.Y * Radius);
}

void USaoWindEffectComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!IsVisible() || MaxStreaks <= 0 || Streaks.Num() != MaxStreaks)
	{
		return;
	}

	// Без материала ProceduralMesh рисует WorldGridMaterial — не строим секцию впустую.
	if (!TrailMaterialDynamic && !GetMaterial(0))
	{
		ClearWindGeometry();
		return;
	}

	// Плавное нарастание/затухание ровно за FadeSeconds (линейный, без «пружины»:
	// пружина на периферии читается как укачивание).
	CurrentIntensity = FMath::FInterpConstantTo(CurrentIntensity, TargetIntensity, DeltaTime,
		1.0f / FMath::Max(FadeSeconds, KINDA_SMALL_NUMBER));

	// В покое не рисуем ничего: секция снимается, тик остаётся копеечным.
	if (CurrentIntensity <= 0.001f)
	{
		ClearWindGeometry();
		UpdateWindAudio();
		return;
	}

	UpdateWindAudio();

	// Плотность и скорость зависят от интенсивности: на ходьбе 6-11 полос,
	// на выпаде все 18 и период короче (ветер злее).
	const int32 ActiveCount = FMath::Clamp(FMath::RoundToInt(MaxStreaks * CurrentIntensity), 1, MaxStreaks);
	const float SpeedFactor = 0.85f + 0.75f * CurrentIntensity;
	const float BasePeriod = FMath::Max(0.08f, BasePeriodSeconds / SpeedFactor);

	for (FSaoWindStreak& Streak : Streaks)
	{
		// Фаза интегрируется по dt, а не считается от абсолютного времени:
		// при смене интенсивности период меняется, и полоса не телепортируется.
		Streak.Phase = FMath::Frac(Streak.Phase + DeltaTime / FMath::Max(0.02f, BasePeriod * Streak.PeriodScale));
	}

	const float AlphaScale = MaxAlpha * (0.45f + 0.55f * CurrentIntensity);
	const float WidthRad = FMath::DegreesToRadians(FMath::Max(StreakWidthDeg, 0.01f));

	ActiveStreakCount = 0;

	for (int32 Index = 0; Index < MaxStreaks; ++Index)
	{
		const int32 Base = Index * VertsPerStreak;

		if (Index >= ActiveCount)
		{
			// Неактивные полосы остаются в секции невидимыми (нулевая площадь).
			for (int32 Vert = 0; Vert < VertsPerStreak; ++Vert)
			{
				VertexBuffer[Base + Vert] = FVector::ZeroVector;
				ColorBuffer[Base + Vert] = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
			}
			continue;
		}

		FSaoWindStreak& Streak = Streaks[Index];

		const float Phase = Streak.Phase;
		const float TailPhase = FMath::Max(0.0f, Phase - TailFraction);

		const FVector Head = ComputeStreakPoint(Streak, Phase);
		const FVector Tail = ComputeStreakPoint(Streak, TailPhase);

		// Мягкие края по длине: голова яркая, хвост прозрачный (размытие движения).
		const float FadeIn = FMath::SmoothStep(0.0f, 0.16f, Phase);
		const float FadeOut = 1.0f - FMath::SmoothStep(0.70f, 1.0f, Phase);
		const float Alpha = AlphaScale * Streak.Brightness * FadeIn * FadeOut;

		if (Alpha <= 0.002f)
		{
			for (int32 Vert = 0; Vert < VertsPerStreak; ++Vert)
			{
				VertexBuffer[Base + Vert] = FVector::ZeroVector;
				ColorBuffer[Base + Vert] = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
			}
			continue;
		}

		// Ширина — угловая: на любой глубине полоса занимает одинаковую долю
		// кадра. Сторона билборда перпендикулярна и лучу взгляда, и движению,
		// поэтому полоса всегда повёрнута к глазу и не превращается в ребро.
		const FVector Motion = Head - Tail;
		FVector Side = FVector::CrossProduct(Motion, -Head).GetSafeNormal();
		if (Side.IsNearlyZero())
		{
			Side = FVector::UpVector;
		}

		const float HeadHalfWidth = FMath::Max(static_cast<float>(Head.X), 1.0f) * FMath::Tan(WidthRad);
		const float TailHalfWidth = FMath::Max(static_cast<float>(Tail.X), 1.0f) * FMath::Tan(WidthRad);

		VertexBuffer[Base + TailLeft] = Tail - Side * TailHalfWidth;
		VertexBuffer[Base + TailCenter] = Tail;
		VertexBuffer[Base + TailRight] = Tail + Side * TailHalfWidth;
		VertexBuffer[Base + HeadLeft] = Head - Side * HeadHalfWidth;
		VertexBuffer[Base + HeadCenter] = Head;
		VertexBuffer[Base + HeadRight] = Head + Side * HeadHalfWidth;

		// Альфа по краям: центр полосы светится, боковые кромки — в ноль.
		const FLinearColor HeadColor(Alpha, Alpha, Alpha, Alpha);
		const FLinearColor Clear(0.0f, 0.0f, 0.0f, 0.0f);
		ColorBuffer[Base + TailLeft] = Clear;
		ColorBuffer[Base + TailCenter] = Clear;
		ColorBuffer[Base + TailRight] = Clear;
		ColorBuffer[Base + HeadLeft] = Clear;
		ColorBuffer[Base + HeadCenter] = HeadColor;
		ColorBuffer[Base + HeadRight] = Clear;

		++ActiveStreakCount;
	}

	if (!bSectionBuilt)
	{
		// Секция создаётся ОДИН раз на фиксированное число вершин; bCreateCollision=false.
		CreateMeshSection_LinearColor(0, VertexBuffer, TriangleBuffer, NormalBuffer,
			UVBuffer, ColorBuffer, TangentBuffer, false, /*bSRGBConversion=*/false);
		bSectionBuilt = true;
	}
	else
	{
		UpdateMeshSection_LinearColor(0, VertexBuffer, NormalBuffer, UVBuffer,
			ColorBuffer, TangentBuffer, /*bSRGBConversion=*/false);
	}
}

void USaoWindEffectComponent::ClearWindGeometry()
{
	if (bSectionBuilt)
	{
		ClearMeshSection(0);
		bSectionBuilt = false;
	}
	ActiveStreakCount = 0;
}

void USaoWindEffectComponent::UpdateWindAudio()
{
	if (CurrentIntensity <= 0.02f)
	{
		if (WindAudio && WindAudio->IsPlaying())
		{
			WindAudio->FadeOut(0.25f, 0.0f);
		}
		return;
	}

	if (!WindAudio)
	{
		USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this);
		USoundBase* Loop = Audio ? Audio->GetSoundAsset(ESaoSound::WindLoop) : nullptr;
		if (!Loop)
		{
			return;
		}
		WindAudio = NewObject<UAudioComponent>(GetOwner(), TEXT("SaoWindAudio"));
		WindAudio->SetupAttachment(this);
		WindAudio->bAutoActivate = false;
		WindAudio->bAutoDestroy = false;
		WindAudio->bAllowSpatialization = false;
		WindAudio->SetSound(Loop);
		WindAudio->RegisterComponent();
	}

	if (!WindAudio->IsPlaying())
	{
		WindAudio->Play();
	}
	WindAudio->SetVolumeMultiplier(CurrentIntensity * 0.45f);
	WindAudio->SetPitchMultiplier(0.9f + 0.35f * CurrentIntensity);
}