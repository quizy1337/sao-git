// Copyright Epic Games, Inc. All Rights Reserved.

#include "HUD/SaoHealthHudComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/WidgetComponent.h"
#include "CoreGlobals.h"
#include "Health/HealthComponent.h"
#include "HUD/SaoHealthHudWidget.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ConfigCacheIni.h"
#include "SaoVRLog.h"
#include "VRPlayerPawn.h"

USaoHealthHudComponent::USaoHealthHudComponent()
{
	// Компонент не тикает сам: покадровую доводку зовёт пешка (TickHud).
	// Так плашка доводится после поворота стиком в том же кадре, а не на следующий.
	PrimaryComponentTick.bCanEverTick = false;

	// ---- HUD --------------------------------------------------------------
	// Мировой UMG: в VR он рендерится в оба глаза (AddToViewport в стерео не
	// работает), в плоском PIE выглядит как обычный экранный HUD.
	//
	// Сам виджет (UWidgetComponent) здесь НЕ создаётся: сценовый компонент как
	// подобъект другого компонента в движке не задокументирован и в PIE не
	// проверялся. Живёт он в EnsureHealthHud -> CreateHealthHudComponent
	// (NewObject + RegisterComponent), как купол неба, — этот путь проверен.

	// Материал «поверх всего» (translucent + Disable Depth Test): стены HUD не
	// перекрывают, HUD рисуется поверх любой геометрии. Ссылка мягкая, чтобы
	// cook видел зависимость, а отсутствие ассета не ломало класс.
	HealthHudMaterial = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Game/HUD/M_HudAlwaysOnTop.M_HudAlwaysOnTop")));
}

UWidgetComponent* USaoHealthHudComponent::CreateHealthHudComponent()
{
	if (!Pawn)
	{
		return nullptr;
	}

	// Outer — пешка: только так компонент попадает в её список компонентов и
	// регистрируется штатно. Имя фиксированное: второй такой же не появится,
	// вызовы идут из-под проверки !HealthHudComponent.
	UWidgetComponent* NewHud = NewObject<UWidgetComponent>(Pawn, TEXT("HealthHudComponent"));

	// Привязка к КАМЕРЕ, а не к VR-корню: позу шлема движок применяет к камере в
	// конце кадра (bLockToHmd), и дочерний компонент наследует её в том же кадре.
	// Если же считать мировую позу самим по GetComponentRotation, плашка отстаёт
	// от реально отрисованного вида — ровно тот дефект, который видел quizy:
	// «смотришь вверх/вниз — плашка уезжает». Смещение задаётся ниже, относительно
	// камеры, а не мира.
	UCameraComponent* VRCamera = Pawn->GetVRCamera();
	USceneComponent* VROrigin = Pawn->GetVROrigin();
	if (VRCamera)
	{
		NewHud->SetupAttachment(VRCamera);
	}
	else if (VROrigin)
	{
		NewHud->SetupAttachment(VROrigin);
	}

	NewHud->SetWidgetSpace(EWidgetSpace::World);
	NewHud->SetDrawSize(FVector2D(USaoHealthHudWidget::CanvasWidth, USaoHealthHudWidget::CanvasHeight));
	NewHud->SetPivot(FVector2D(0.0f, 0.0f));
	NewHud->SetRelativeRotation(FRotator(0.0f, 180.0f, 0.0f));
	NewHud->SetRelativeLocation(HealthHudOffsetCm);
	NewHud->SetRelativeScale3D(FVector(HealthHudScale));
	NewHud->SetWidgetClass(USaoHealthHudWidget::StaticClass());
	// Render target обновляется только по событию смены HP, а не каждый кадр.
	NewHud->SetManuallyRedraw(true);
	NewHud->SetTwoSided(false);
	NewHud->SetBlendMode(EWidgetBlendMode::Transparent);
	// Среди прозрачной геометрии HUD рисуется последним: чужие стёкла/эффекты его не закрасят.
	// Сеттера в 5.8 нет — это публичное свойство UPrimitiveComponent.
	NewHud->TranslucencySortPriority = 100;
	NewHud->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	NewHud->SetGenerateOverlapEvents(false);
	NewHud->SetDrawAtDesiredSize(false);
	NewHud->SetVisibility(false);

	// Регистрация после настроек: виджет создаётся уже с нужной канвой/материалом,
	// а не пересоздаётся на первом же изменении.
	NewHud->RegisterComponent();

	return NewHud;
}

void USaoHealthHudComponent::AttachHealthHudToCamera()
{
	if (!HealthHudComponent || !Pawn)
	{
		return;
	}

	// Камера — приоритет: к её позе движок применяет позу шлема, поэтому плашка
	// в кадре стоит намертво. VR-корень — только запасной вариант (камеры нет).
	USceneComponent* Target = Pawn->GetVRCamera();
	if (!Target)
	{
		Target = Pawn->GetVROrigin();
	}
	if (Target && HealthHudComponent->GetAttachParent() != Target)
	{
		// KeepRelativeTransform: смещение/поворот/масштаб задаются нами и не
		// должны зависеть от того, где сейчас стоит камера в мире.
		HealthHudComponent->AttachToComponent(Target, FAttachmentTransformRules::KeepRelativeTransform);
		HealthHudComponent->SetRelativeLocationAndRotation(
			HealthHudOffsetCm, FRotator(0.0f, 180.0f, 0.0f));
		HealthHudComponent->SetRelativeScale3D(FVector(HealthHudScale));
	}
}

void USaoHealthHudComponent::Init(AVRPlayerPawn* InPawn)
{
	if (!InPawn)
	{
		return;
	}

	Pawn = InPawn;

	// Виджет создаётся и ставится по глазам здесь же: порядок не зависит от того,
	// позовёт ли пешка PossessedBy раньше BeginPlay. Повторный Init безопасен.
	EnsureHealthHud();
}

void USaoHealthHudComponent::TickHud(float DeltaSeconds)
{
	UpdateHealthHudFloating(DeltaSeconds);
}

void USaoHealthHudComponent::EnsureHealthHud()
{
	if (!Pawn || !Pawn->IsLocallyControlled())
	{
		return;
	}

	// Ленивое создание: на момент конструктора компонента VR-рига пешки ещё нет
	// (или он не зарегистрирован), поэтому виджет делается здесь и один раз.
	if (!HealthHudComponent)
	{
		HealthHudComponent = CreateHealthHudComponent();
	}
	if (!HealthHudComponent)
	{
		return;
	}

	// Страховка на случай, когда VR-корень появился позже: привязка идемпотентна.
	AttachHealthHudToCamera();

	// Здоровье живёт на пешке: создание компонента здоровья и подписки на его
	// делегаты (смерть/смена HP) — дело пешки, HUD только привязывается к нему.
	UHealthComponent* HealthComponent = Pawn->GetHealthComponent();

	if (!HealthHudWidget)
	{
		if (!HealthHudComponent->GetWidgetClass())
		{
			HealthHudComponent->SetWidgetClass(USaoHealthHudWidget::StaticClass());
		}
		HealthHudComponent->InitWidget();
		HealthHudWidget = Cast<USaoHealthHudWidget>(HealthHudComponent->GetUserWidgetObject());
	}

	if (HealthHudWidget)
	{
		HealthHudWidget->SetHostWidgetComponent(HealthHudComponent);
		HealthHudWidget->SetPlayerName(PlayerDisplayName);
		HealthHudWidget->BindHealthComponent(HealthComponent);
	}

	HealthHudComponent->SetRelativeScale3D(FVector(HealthHudScale));
	HealthHudComponent->SetVisibility(bHudEnabled);
	HealthHudComponent->RequestRenderUpdate();

	// Материал «поверх всего» и стартовая поза: HUD больше не висит на камере,
	// поэтому перед первым кадром его нужно поставить по глазам.
	EnsureHealthHudMaterial();
	if (!bHudFloatSettingsLoaded)
	{
		LoadHudFloatSettings();
	}
	SnapHealthHudToView();

	UE_LOG(LogSaoVR, Log, TEXT("VR pawn: health HUD ready (widget=%s, hp=%.0f/%.0f)"),
		HealthHudWidget ? TEXT("ok") : TEXT("missing"),
		HealthComponent ? HealthComponent->GetHealth() : 0.0f,
		HealthComponent ? HealthComponent->GetMaxHealth() : 0.0f);
}

void USaoHealthHudComponent::EnsureHealthHudMaterial()
{
	if (bHudMaterialApplied || !HealthHudComponent)
	{
		return;
	}

	UMaterialInterface* HudMaterial = HealthHudMaterial.LoadSynchronous();
	if (!HudMaterial)
	{
		// Страховка на случай, если ассет не попал в кук: HUD остаётся видимым,
		// но вернётся к обычному пасстроку, и стены снова начнут его перекрывать.
		HudMaterial = LoadObject<UMaterialInterface>(
			nullptr, TEXT("/Game/HUD/M_HudAlwaysOnTop.M_HudAlwaysOnTop"));
	}

	if (!HudMaterial)
	{
		UE_LOG(LogSaoVR, Warning,
			TEXT("HUD: РјР°С‚РµСЂРёР°Р» /Game/HUD/M_HudAlwaysOnTop РЅРµ РЅР°Р№РґРµРЅ вЂ” HUD Р±СѓРґРµС‚ РїРµСЂРµРєСЂС‹РІР°С‚СЊСЃСЏ РіРµРѕРјРµС‚СЂРёРµР№"));
		return;
	}

	// UWidgetComponent рисует UMG квадом и материал берёт из GetMaterial(0):
	// SetMaterial пересоздаёт MID и заново подставляет в него текстуру SlateUI.
	HealthHudComponent->SetMaterial(0, HudMaterial);
	bHudMaterialApplied = true;

	const UMaterial* BaseMaterial = HudMaterial->GetMaterial();
	UE_LOG(LogSaoVR, Log, TEXT("HUD: РјР°С‚РµСЂРёР°Р» %s, DisableDepthTest=%d вЂ” СЂРёСЃСѓРµС‚СЃСЏ РїРѕРІРµСЂС… РіРµРѕРјРµС‚СЂРёРё"),
		*HudMaterial->GetPathName(), (BaseMaterial && BaseMaterial->bDisableDepthTest) ? 1 : 0);
}

void USaoHealthHudComponent::LoadHudFloatSettings()
{
	bHudFloatSettingsLoaded = true;

	// Подгонка «плавания» без пересборки — секция [SaoVR.Hud] в Config/DefaultGame.ini.
	// Ключа в ini нет — остаётся значение по умолчанию из заголовка.
	static const TCHAR* const Section = TEXT("SaoVR.Hud");
	GConfig->GetBool(Section, TEXT("FloatEnabled"), bHudFloatEnabled, GGameIni);
	GConfig->GetFloat(Section, TEXT("RotationSpeed"), HudFloatRotationSpeed, GGameIni);
	GConfig->GetFloat(Section, TEXT("LocationSpeed"), HudFloatLocationSpeed, GGameIni);
	GConfig->GetFloat(Section, TEXT("MaxLagDeg"), HudFloatMaxLagDeg, GGameIni);
	GConfig->GetFloat(Section, TEXT("SnapAngleDeg"), HudFloatSnapAngleDeg, GGameIni);
	GConfig->GetFloat(Section, TEXT("SnapDistanceCm"), HudFloatSnapDistanceCm, GGameIni);
	GConfig->GetFloat(Section, TEXT("IdleBobCm"), HudIdleBobCm, GGameIni);
	GConfig->GetFloat(Section, TEXT("IdleBobPeriodSec"), HudIdleBobPeriodSec, GGameIni);
	GConfig->GetFloat(Section, TEXT("IdleSwayDeg"), HudIdleSwayDeg, GGameIni);
	GConfig->GetFloat(Section, TEXT("IdleSwayPeriodSec"), HudIdleSwayPeriodSec, GGameIni);

	// Опечатка в ini не должна ломать HUD: нулевая скорость означала бы,
	// что плашка никогда не догонит взгляд.
	HudFloatRotationSpeed = FMath::Max(HudFloatRotationSpeed, 0.1f);
	HudFloatLocationSpeed = FMath::Max(HudFloatLocationSpeed, 0.1f);
	HudFloatMaxLagDeg = FMath::Clamp(HudFloatMaxLagDeg, 0.0f, 90.0f);
	HudFloatSnapAngleDeg = FMath::Max(HudFloatSnapAngleDeg, HudFloatMaxLagDeg + 1.0f);
	HudFloatSnapDistanceCm = FMath::Max(HudFloatSnapDistanceCm, 10.0f);
	HudIdleBobCm = FMath::Clamp(HudIdleBobCm, 0.0f, 20.0f);
	HudIdleSwayDeg = FMath::Clamp(HudIdleSwayDeg, 0.0f, 15.0f);
	HudIdleBobPeriodSec = FMath::Max(HudIdleBobPeriodSec, 0.5f);
	HudIdleSwayPeriodSec = FMath::Max(HudIdleSwayPeriodSec, 0.5f);

	UE_LOG(LogSaoVR, Log,
		TEXT("HUD float: enabled=%d rotSpeed=%.1f/s locSpeed=%.1f/s maxLag=%.0fdeg snapAngle=%.0fdeg bob=%.1fcm sway=%.1fdeg"),
		bHudFloatEnabled ? 1 : 0, HudFloatRotationSpeed, HudFloatLocationSpeed, HudFloatMaxLagDeg,
		HudFloatSnapAngleDeg, HudIdleBobCm, HudIdleSwayDeg);
}

void USaoHealthHudComponent::SnapHealthHudToView()
{
	// Следующий UpdateHealthHudFloating увидит «невалидный» кадр и поставит
	// плашку ровно по глазам — без разъезда через пол-комнаты.
	bHudFrameValid = false;
	UpdateHealthHudFloating(0.0f);
}

void USaoHealthHudComponent::UpdateHealthHudFloating(float DeltaSeconds)
{
	if (!Pawn || !HealthHudComponent)
	{
		return;
	}

	UCameraComponent* VRCamera = Pawn->GetVRCamera();
	if (!VRCamera || !Pawn->IsLocallyControlled() || !HealthHudComponent->IsVisible())
	{
		return;
	}

	if (!bHudFloatSettingsLoaded)
	{
		LoadHudFloatSettings();
	}

	// Жёсткая привязка (по умолчанию): виджет висит на камере, место в кадре
	// задаёт его ОТНОСИТЕЛЬНЫЙ трансформ. Двигать плашку в мире не нужно —
	// значит, кадр не может «отстать» от вида и уехать при наклоне головы.
	if (!bHudFloatEnabled)
	{
		HealthHudComponent->SetRelativeLocationAndRotation(
			HealthHudOffsetCm, FRotator(0.0f, 180.0f, 0.0f));
		HealthHudComponent->SetRelativeScale3D(FVector(HealthHudScale));

		// Кадр глаз держим актуальным: его печатает SaoHudStatus, по нему же
		// считается «место в кадре» в автотесте hud_drift.py.
		HudFrameLocation = VRCamera->GetComponentLocation();
		HudFrameRotation = VRCamera->GetComponentRotation();
		bHudFrameValid = true;
		return;
	}

	const FVector EyeLocation = VRCamera->GetComponentLocation();
	const FRotator CameraRotation = VRCamera->GetComponentRotation();
	// Крен головы в плашку не переносим: HUD остаётся ровным по горизонту —
	// наклон головы не должен наклонять текст (это тоже укачивает).
	const FRotator EyeRotation(CameraRotation.Pitch, CameraRotation.Yaw, 0.0f);

	// Резкие события не сглаживаем: иначе после телепорта или снап-поворота
	// плашка будет эффектно, но укачивающе ехать через весь экран.
	bool bSnap = !bHudFloatEnabled || !bHudFrameValid || DeltaSeconds <= 0.0f || DeltaSeconds > 0.25f;
	if (!bSnap)
	{
		const FRotator Jump = (EyeRotation - HudFrameRotation).GetNormalized();
		const float JumpDeg = FMath::Max(FMath::Abs(Jump.Pitch), FMath::Abs(Jump.Yaw));
		bSnap = JumpDeg > HudFloatSnapAngleDeg
			|| FVector::Dist(EyeLocation, HudFrameLocation) > HudFloatSnapDistanceCm;
	}

	if (bSnap)
	{
		HudFrameLocation = EyeLocation;
		HudFrameRotation = EyeRotation;
		bHudFrameValid = true;
	}
	else
	{
		// Шлем догоняется с демпфированием: сначала угол (это и есть «плавание»),
		// позиция — почти жёстко, иначе на ходу плашка отставала бы назад, к лицу.
		HudFrameRotation = FMath::RInterpTo(HudFrameRotation, EyeRotation, DeltaSeconds, HudFloatRotationSpeed);
		HudFrameLocation = FMath::VInterpTo(HudFrameLocation, EyeLocation, DeltaSeconds, HudFloatLocationSpeed);

		// Клип отставания: «плавание» не должно уводить плашку из поля зрения.
		const FRotator Lag = (EyeRotation - HudFrameRotation).GetNormalized();
		const float LagDeg = FMath::Max(FMath::Abs(Lag.Pitch), FMath::Abs(Lag.Yaw));
		if (LagDeg > HudFloatMaxLagDeg)
		{
			const float Scale = HudFloatMaxLagDeg / LagDeg;
			HudFrameRotation = EyeRotation - FRotator(Lag.Pitch * Scale, Lag.Yaw * Scale, 0.0f);
		}
	}

	// «Дыхание»: две несинхронные синусоиды — плашка живая, а не приколотая к лицу.
	// Амплитуды маленькие (см и доли градуса): читается как парение, а не как дрожь.
	float BobZ = 0.0f;
	float SwayYaw = 0.0f;
	if (bHudFloatEnabled)
	{
		HudFloatTime += DeltaSeconds;
		BobZ = FMath::Sin(2.0f * UE_PI * HudFloatTime / HudIdleBobPeriodSec) * HudIdleBobCm;
		SwayYaw = FMath::Sin(2.0f * UE_PI * HudFloatTime / HudIdleSwayPeriodSec + 1.1f) * HudIdleSwayDeg;
	}

	const FVector HudLocation =
		HudFrameLocation + HudFrameRotation.RotateVector(HealthHudOffsetCm + FVector(0.0f, 0.0f, BobZ));
	const FRotator HudRotation = HudFrameRotation + FRotator(0.0f, 180.0f + SwayYaw, 0.0f);

	HealthHudComponent->SetWorldLocationAndRotation(HudLocation, HudRotation);
}

void USaoHealthHudComponent::SaoHudFloat(int32 bEnable)
{
	bHudFloatEnabled = bEnable != 0;
	// Переключаемся без рывка: следующий кадр видит «невалидный» кадр и ставит
	// плашку по глазам, а дальше она снова догоняет шлем (или висит жёстко).
	bHudFrameValid = false;
	UE_LOG(LogSaoVR, Log, TEXT("HUD float: %s"), bHudFloatEnabled ? TEXT("on") : TEXT("off"));
}

void USaoHealthHudComponent::SaoHudStatus()
{
	const bool bVisible = HealthHudComponent && HealthHudComponent->IsVisible();
	UMaterialInterface* HudMaterial = HealthHudComponent ? HealthHudComponent->GetMaterial(0) : nullptr;
	const UMaterial* BaseMaterial = HudMaterial ? HudMaterial->GetMaterial() : nullptr;

	UCameraComponent* VRCamera = Pawn ? Pawn->GetVRCamera() : nullptr;

	float DistanceCm = 0.0f;
	float LagDeg = 0.0f;
	if (HealthHudComponent && VRCamera)
	{
		DistanceCm = FVector::Dist(VRCamera->GetComponentLocation(), HealthHudComponent->GetComponentLocation());
		const FRotator CameraRotation = VRCamera->GetComponentRotation();
		const FRotator Lag =
			(FRotator(CameraRotation.Pitch, CameraRotation.Yaw, 0.0f) - HudFrameRotation).GetNormalized();
		LagDeg = FMath::Max(FMath::Abs(Lag.Pitch), FMath::Abs(Lag.Yaw));
	}

	// Место плашки В КАДРЕ. Компонент висит на камере, поэтому это его
	// относительное смещение: X — вперёд, Y — вправо, Z — вверх, см.
	// Углы от оси взгляда — ровно то, что видит игрок; их печатаем, чтобы
	// автотест (hud_drift.py) мог доказать, что они не зависят от наклона.
	float ViewYawDeg = 0.0f;
	float ViewPitchDeg = 0.0f;
	if (HealthHudComponent)
	{
		const FVector Relative = HealthHudComponent->GetRelativeLocation();
		ViewYawDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Relative.Y, Relative.X)));
		ViewPitchDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Relative.Z, Relative.X)));
	}

	// К чему прикреплён виджет и его относительная поза. Это и есть контракт
	// жёсткой привязки: parent=VRCamera и неизменный rel ⇒ плашка не может
	// сдвинуться в кадре при любом наклоне головы. По этим двум числам
	// автотест hud_drift.py проверяет требование.
	const TCHAR* ParentName = TEXT("none");
	FString ParentNameStorage;
	FVector Relative = FVector::ZeroVector;
	if (HealthHudComponent)
	{
		Relative = HealthHudComponent->GetRelativeLocation();
		if (const USceneComponent* AttachParent = HealthHudComponent->GetAttachParent())
		{
			ParentNameStorage = AttachParent->GetName();
			ParentName = *ParentNameStorage;
		}
	}

	UE_LOG(LogSaoVR, Log,
		TEXT("HUD status: visible=%d float=%d material=%s depthTestOff=%d dist=%.0fcm lag=%.1fdeg bobAmp=%.2fcm viewYaw=%.2fdeg viewPitch=%.2fdeg parent=%s rel=(%.1f,%.1f,%.1f)"),
		bVisible ? 1 : 0, bHudFloatEnabled ? 1 : 0,
		HudMaterial ? *HudMaterial->GetName() : TEXT("none"),
		(BaseMaterial && BaseMaterial->bDisableDepthTest) ? 1 : 0,
		DistanceCm, LagDeg, HudIdleBobCm, ViewYawDeg, ViewPitchDeg,
		ParentName, Relative.X, Relative.Y, Relative.Z);
}

void USaoHealthHudComponent::SaoHudShow()
{
	EnsureHealthHud();
}

void USaoHealthHudComponent::SetHudEnabled(bool bEnabled)
{
	bHudEnabled = bEnabled;
	if (HealthHudComponent)
	{
		HealthHudComponent->SetVisibility(bHudEnabled);
	}
}