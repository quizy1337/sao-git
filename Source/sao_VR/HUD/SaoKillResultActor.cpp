// Copyright Epic Games, Inc. All Rights Reserved.

#include "HUD/SaoKillResultActor.h"

#include "CollisionQueryParams.h"
#include "Components/SceneComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/World.h"
#include "HUD/SaoKillResultWidget.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

ASaoKillResultActor::ASaoKillResultActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	WidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("ResultWidgetComponent"));
	WidgetComponent->SetupAttachment(SceneRoot);
	WidgetComponent->SetWidgetSpace(EWidgetSpace::World);
	WidgetComponent->SetDrawSize(FVector2D(USaoKillResultWidget::CanvasW, USaoKillResultWidget::CanvasH));
	WidgetComponent->SetPivot(FVector2D(0.5f, 0.5f));
	WidgetComponent->SetTwoSided(true);
	WidgetComponent->SetBlendMode(EWidgetBlendMode::Transparent);
	WidgetComponent->SetManuallyRedraw(false);
	WidgetComponent->TranslucencySortPriority = 90;
	WidgetComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WidgetComponent->SetGenerateOverlapEvents(false);
	WidgetComponent->SetDrawAtDesiredSize(false);
	WidgetComponent->SetVisibility(false);
}

void ASaoKillResultActor::BeginPlay()
{
	Super::BeginPlay();
	EnsureWidgetInitialized();
}

void ASaoKillResultActor::EnsureWidgetInitialized()
{
	if (!WidgetComponent)
	{
		return;
	}

	if (!ResultWidget)
	{
		if (!WidgetComponent->GetWidgetClass())
		{
			WidgetComponent->SetWidgetClass(USaoKillResultWidget::StaticClass());
		}
		WidgetComponent->InitWidget();
		ResultWidget = Cast<USaoKillResultWidget>(WidgetComponent->GetUserWidgetObject());
		if (ResultWidget)
		{
			ResultWidget->SetHostWidgetComponent(WidgetComponent);
		}
	}
}

void ASaoKillResultActor::ShowResult(const FTransform& EyeTransform, const FSaoMobKillReward& Reward,
	const FSaoKillResultSettings& InSettings, const AActor* IgnoreTraceActor)
{
	Settings = InSettings;
	LastReward = Reward;

	EnsureWidgetInitialized();

	const FVector EyeLocation = EyeTransform.GetLocation();
	FRotator GazeRot = EyeTransform.GetRotation().Rotator();
	// Ограничиваем наклон по вертикали, чтобы даже при взгляде в пол карточка читалась удобно.
	GazeRot.Pitch = FMath::Clamp(GazeRot.Pitch, -30.0f, 22.0f);
	GazeRot.Roll = 0.0f;

	const FVector Forward = GazeRot.Vector();
	const FVector Right = FRotationMatrix(GazeRot).GetScaledAxis(EAxis::Y);
	const FVector Up = FRotationMatrix(GazeRot).GetScaledAxis(EAxis::Z);

	float Distance = FMath::Max(Settings.MinDistanceCm, Settings.DistanceCm);
	if (const UWorld* World = GetWorld())
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SaoKillResultWallCheck), false, this);
		if (IgnoreTraceActor)
		{
			Params.AddIgnoredActor(IgnoreTraceActor);
		}
		if (World->LineTraceSingleByChannel(Hit, EyeLocation, EyeLocation + Forward * Distance, ECC_Visibility, Params))
		{
			Distance = FMath::Clamp(Hit.Distance - 15.0f, Settings.MinDistanceCm, Distance);
		}
	}

	BaseLocation = EyeLocation + Forward * Distance + Right * Settings.LateralOffsetCm + Up * Settings.VerticalOffsetCm;

	FRotator Facing = (EyeLocation - BaseLocation).Rotation();
	Facing.Yaw += Settings.YawTiltDeg;
	Facing.Roll = 0.0f;

	SetActorLocationAndRotation(BaseLocation, Facing);

	if (ResultWidget)
	{
		ResultWidget->SetPanelOpacity(Settings.PanelOpacity);
		ResultWidget->SetResult(Reward.Exp, Reward.Col, Reward.Items);
		ResultWidget->SetFadeAlpha(Settings.FadeInSeconds > KINDA_SMALL_NUMBER ? 0.0f : 1.0f);
	}

	if (WidgetComponent)
	{
		const float InitScale = Settings.WidgetScale * (Settings.FadeInSeconds > KINDA_SMALL_NUMBER ? 0.85f : 1.0f);
		WidgetComponent->SetRelativeLocation(FVector::ZeroVector);
		WidgetComponent->SetRelativeScale3D(FVector(InitScale));
		WidgetComponent->SetVisibility(true);
		WidgetComponent->RequestRenderUpdate();
	}

	if (!Settings.SoundPath.IsEmpty() && LoadedSoundPath != Settings.SoundPath)
	{
		LoadedSoundPath = Settings.SoundPath;
		OpenSound = LoadObject<USoundBase>(nullptr, *Settings.SoundPath);
	}
	if (OpenSound && Settings.SoundVolume > KINDA_SMALL_NUMBER)
	{
		UGameplayStatics::PlaySoundAtLocation(this, OpenSound, BaseLocation, Settings.SoundVolume);
	}

	Elapsed = 0.0f;
	bShowing = true;
	SetActorTickEnabled(true);
}

void ASaoKillResultActor::HideResult()
{
	bShowing = false;
	Elapsed = 0.0f;
	SetActorTickEnabled(false);

	if (WidgetComponent)
	{
		WidgetComponent->SetVisibility(false);
		WidgetComponent->SetRelativeLocation(FVector::ZeroVector);
		WidgetComponent->SetRelativeScale3D(FVector(Settings.WidgetScale));
	}
}

float ASaoKillResultActor::GetRemainingSeconds() const
{
	if (!bShowing)
	{
		return 0.0f;
	}
	const float Total = Settings.FadeInSeconds + Settings.DisplayDurationSeconds + Settings.FadeOutSeconds;
	return FMath::Max(0.0f, Total - Elapsed);
}

void ASaoKillResultActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bShowing)
	{
		SetActorTickEnabled(false);
		return;
	}

	Elapsed += DeltaSeconds;

	const float FadeIn = FMath::Max(0.0f, Settings.FadeInSeconds);
	const float Hold = FMath::Max(0.1f, Settings.DisplayDurationSeconds);
	const float FadeOut = FMath::Max(0.0f, Settings.FadeOutSeconds);
	const float Total = FadeIn + Hold + FadeOut;

	if (Elapsed >= Total)
	{
		HideResult();
		return;
	}

	float Alpha = 1.0f;
	float ScaleX = 1.0f;
	float ScaleZ = 1.0f;

	if (FadeIn > KINDA_SMALL_NUMBER && Elapsed < FadeIn)
	{
		const float K = FMath::Clamp(Elapsed / FadeIn, 0.0f, 1.0f);
		const float Eased = 1.0f - FMath::Pow(1.0f - K, 3.0f);
		Alpha = Eased;
		ScaleX = FMath::Lerp(0.94f, 1.0f, Eased);
		ScaleZ = FMath::Lerp(0.72f, 1.0f, Eased);
	}
	else if (FadeOut > KINDA_SMALL_NUMBER && Elapsed > (FadeIn + Hold))
	{
		const float K = FMath::Clamp((Elapsed - FadeIn - Hold) / FadeOut, 0.0f, 1.0f);
		const float Eased = 1.0f - FMath::Pow(1.0f - K, 2.0f);
		Alpha = 1.0f - Eased;
		ScaleX = FMath::Lerp(1.0f, 0.94f, Eased);
		ScaleZ = FMath::Lerp(1.0f, 0.94f, Eased);
	}

	if (ResultWidget)
	{
		ResultWidget->SetFadeAlpha(Alpha);
	}

	if (WidgetComponent)
	{
		const float Period = FMath::Max(0.5f, Settings.IdleBobPeriodSec);
		const float BobZ = FMath::Sin(2.0f * UE_PI * Elapsed / Period) * Settings.IdleBobCm;
		WidgetComponent->SetRelativeLocation(FVector(0.0f, 0.0f, BobZ));
		WidgetComponent->SetRelativeScale3D(FVector(
			Settings.WidgetScale,
			Settings.WidgetScale * ScaleX,
			Settings.WidgetScale * ScaleZ));
		WidgetComponent->RequestRenderUpdate();
	}
}
