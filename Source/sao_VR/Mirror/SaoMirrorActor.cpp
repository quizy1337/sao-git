// Copyright Epic Games, Inc. All Rights Reserved.

#include "Mirror/SaoMirrorActor.h"

#include "Audio/SaoAudioSubsystem.h"

#include "Avatar/SaoAvatarComponent.h"
#include "Avatar/SaoAvatarSubsystem.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/PlatformTime.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Logging/SaoLogMacros.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ConfigCacheIni.h"
#include "Net/SaoNet.h"
#include "SaoVRLog.h"
#include "VR/SaoVRHandsComponent.h"
#include "VRPlayerPawn.h"

ASaoMirrorActor::ASaoMirrorActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Root->SetMobility(EComponentMobility::Movable);

	MirrorPlane = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MirrorPlane"));
	MirrorPlane->SetupAttachment(Root);
	MirrorPlane->SetMobility(EComponentMobility::Movable);
	MirrorPlane->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MirrorPlane->SetGenerateOverlapEvents(false);
	MirrorPlane->SetCastShadow(false);
	// Плоскость /Engine/BasicShapes/Plane лежит в XY и смотрит по +Z (U вдоль +X, V вдоль +Y).
	// Yaw=-90, Roll=+90 ставят её вертикально «лицом» в +X актора (к игроку),
	// с локальной +X вдоль -Y (ширина, U) и локальной +Y вдоль -Z (высота, V сверху вниз).
	MirrorPlane->SetRelativeRotation(FRotator(0.0f, -90.0f, 90.0f));

	FrameMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FrameMesh"));
	FrameMesh->SetupAttachment(Root);
	FrameMesh->SetMobility(EComponentMobility::Movable);
	FrameMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FrameMesh->SetGenerateOverlapEvents(false);
	FrameMesh->SetVisibility(false);

	Capture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("MirrorCapture"));
	Capture->SetupAttachment(Root);
	Capture->SetMobility(EComponentMobility::Movable);
	// Р—Р°С…РІР°С‚ РїРѕ С‚СЂРµР±РѕРІР°РЅРёСЋ: bCaptureEveryFrame=false + CaptureScene() РїРѕ С‡Р°СЃС‚РѕС‚Рµ.
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->bEnableClipPlane = true;
	// Дальность и тени — дефолты из UPROPERTY; в рантайме перекрываются ключами
	// [SaoVR.Mirror] CaptureMaxViewDistanceCm / bCaptureShadows (см. BeginPlay).
	// 6000 см давали 633 draw / 4.69 мс на кадр захвата; в ростовом зеркале
	// 1.1×1.85 м дальше ~12 м всё равно ничего не читается.
	Capture->MaxViewDistanceOverride = CaptureMaxViewDistanceCm;
	Capture->ShowFlags.SetDynamicShadows(bCaptureShadows);
	// Атмосфера/туман/объёмный туман/прозрачность в отражении не нужны и стоят проходов.
	Capture->ShowFlags.SetAtmosphere(false);
	Capture->ShowFlags.SetFog(false);
	Capture->ShowFlags.SetVolumetricFog(false);
	Capture->ShowFlags.SetTranslucency(false);
	// В UE 5.8 CaptureScene() проверяет IsVisible() (SceneCaptureComponent.cpp:826):
	// компонент остаётся visible, а при bCaptureEveryFrame=false и bCaptureOnMovement=false
	// захват происходит только при явном CaptureScene() в радиусе активации.

	MenuWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("MirrorMenu"));
	MenuWidgetComponent->SetupAttachment(Root);
	MenuWidgetComponent->SetWidgetSpace(EWidgetSpace::World);
	MenuWidgetComponent->SetDrawSize(FVector2D(USaoMirrorMenuWidget::CanvasW, USaoMirrorMenuWidget::CanvasH));
	MenuWidgetComponent->SetPivot(FVector2D(0.5f, 0.5f));
	MenuWidgetComponent->SetTwoSided(true);
	MenuWidgetComponent->SetBlendMode(EWidgetBlendMode::Transparent);
	MenuWidgetComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MenuWidgetComponent->SetGenerateOverlapEvents(false);
	MenuWidgetComponent->SetVisibility(false);

	// Р—Р°С…РІР°С‚ РЅРµ РґРѕР»Р¶РµРЅ РІРёРґРµС‚СЊ СЃРѕР±СЃС‚РІРµРЅРЅРѕРµ РїРѕР»РѕС‚РЅРѕ.
	MirrorPlane->SetHiddenInSceneCapture(true);
}

void ASaoMirrorActor::BeginPlay()
{
	Super::BeginPlay();

	// Р—РµСЂРєР°Р»Рѕ РїРѕ РІС‹СЃРѕС‚Рµ: С†РµРЅС‚СЂ РїРѕР»РѕС‚РЅР° РЅР° СѓСЂРѕРІРЅРµ РіСЂСѓРґРё.
	if (GConfig != nullptr)
	{
		const TCHAR* Section = TEXT("SaoVR.Mirror");
		GConfig->GetFloat(Section, TEXT("ActivationRadiusCm"), ActivationRadiusCm, GGameIni);
		GConfig->GetFloat(Section, TEXT("MenuDistanceCm"), MenuDistanceCm, GGameIni);
		GConfig->GetFloat(Section, TEXT("CaptureHz"), CaptureHz, GGameIni);
		GConfig->GetInt(Section, TEXT("RenderTargetSize"), RenderTargetSize, GGameIni);
		float SizeX = static_cast<float>(MirrorSizeCm.X);
		float SizeY = static_cast<float>(MirrorSizeCm.Y);
		if (GConfig->GetFloat(Section, TEXT("MirrorSizeXCm"), SizeX, GGameIni))
		{
			MirrorSizeCm.X = SizeX;
		}
		if (GConfig->GetFloat(Section, TEXT("MirrorSizeYCm"), SizeY, GGameIni))
		{
			MirrorSizeCm.Y = SizeY;
		}
		GConfig->GetFloat(Section, TEXT("MirrorCenterHeightCm"), MirrorCenterHeightCm, GGameIni);
		GConfig->GetFloat(Section, TEXT("MenuOffsetRightCm"), MenuOffsetRightCm, GGameIni);
		GConfig->GetFloat(Section, TEXT("MenuOffsetUpCm"), MenuOffsetUpCm, GGameIni);
		GConfig->GetString(Section, TEXT("FrameMesh"), FrameMeshPath, GGameIni);
		GConfig->GetString(Section, TEXT("MirrorMaterial"), MirrorMaterialPath, GGameIni);
		GConfig->GetFloat(Section, TEXT("CaptureMaxViewDistanceCm"), CaptureMaxViewDistanceCm, GGameIni);
		GConfig->GetBool(Section, TEXT("bCaptureShadows"), bCaptureShadows, GGameIni);
	}

	// Порядок: OnRegister() уже скопировал ShowFlags из архетипа, первый CaptureScene()
	// будет только в Tick — поэтому ini-значения встают до первого кадра захвата.
	if (Capture)
	{
		Capture->MaxViewDistanceOverride = CaptureMaxViewDistanceCm;
		Capture->ShowFlags.SetDynamicShadows(bCaptureShadows);
	}

	SetActorLocation(GetActorLocation() + FVector(0.0f, 0.0f, MirrorCenterHeightCm));

	// РџРѕР»РѕС‚РЅРѕ Рё СЂР°РјР°.
	if (UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, *PlaneMeshPath))
	{
		MirrorPlane->SetStaticMesh(Plane);
		// После Yaw=-90, Roll=+90 локальная X идёт вдоль Y (ширина MirrorSizeCm.X),
		// а локальная Y — вдоль Z (высота MirrorSizeCm.Y).
		MirrorPlane->SetRelativeScale3D(FVector(MirrorSizeCm.X / 100.0f, MirrorSizeCm.Y / 100.0f, 1.0f));
	}
	else
	{
		SAO_LOG(LogSaoVR, Warning, TEXT("mirror: РјРµС€ РїРѕР»РѕС‚РЅР° РЅРµ РЅР°Р№РґРµРЅ (%s)"), *PlaneMeshPath);
	}

	if (!FrameMeshPath.IsEmpty())
	{
		if (UStaticMesh* Frame = LoadObject<UStaticMesh>(nullptr, *FrameMeshPath))
		{
			FrameMesh->SetStaticMesh(Frame);
			FrameMesh->SetHiddenInSceneCapture(true);
			FrameMesh->SetCastShadow(true);
			FrameMesh->SetVisibility(true);
		}
	}

	// Рендер-таргет с пропорциональным вертикальным разрешением и материал.
	const float MaxSideCm = FMath::Max(1.0f, FMath::Max(MirrorSizeCm.X, MirrorSizeCm.Y));
	const int32 TargetW = FMath::Clamp(FMath::RoundToInt(static_cast<float>(RenderTargetSize) * (MirrorSizeCm.X / MaxSideCm)), 128, 2048);
	const int32 TargetH = FMath::Clamp(FMath::RoundToInt(static_cast<float>(RenderTargetSize) * (MirrorSizeCm.Y / MaxSideCm)), 128, 2048);
	MirrorTarget = UKismetRenderingLibrary::CreateRenderTarget2D(
		this, TargetW, TargetH, RTF_RGBA8, FLinearColor::Black, false);
	Capture->TextureTarget = MirrorTarget;
	// Страховка на случай, если актор в сохранённом уровне унаследовал bVisible=false.
	Capture->SetVisibility(true);

	if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *MirrorMaterialPath))
	{
		MirrorMID = UMaterialInstanceDynamic::Create(Material, this);
		if (MirrorMID && MirrorTarget)
		{
			MirrorMID->SetTextureParameterValue(TEXT("MirrorTexture"), MirrorTarget);
			MirrorPlane->SetMaterial(0, MirrorMID);
		}
	}
	else
	{
		// РџРѕРєР° РјР°С‚РµСЂРёР°Р»Р° РЅРµС‚, РїРѕР»РѕС‚РЅРѕ РѕСЃС‚Р°С‘С‚СЃСЏ С‚С‘РјРЅС‹Рј вЂ” РЅРѕ Р»РѕРіРёРєР° Рё РјРµРЅСЋ СЂР°Р±РѕС‚Р°СЋС‚.
		SAO_LOG(LogSaoVR, Warning, TEXT("mirror: РјР°С‚РµСЂРёР°Р» РЅРµ РЅР°Р№РґРµРЅ (%s)"), *MirrorMaterialPath);
	}

	// РњРµРЅСЋ СЃРїСЂР°РІР° РѕС‚ СЂР°РјС‹.
	MenuWidgetComponent->SetRelativeLocation(FVector(2.0f, MenuOffsetRightCm, MenuOffsetUpCm));
	MenuWidgetComponent->SetRelativeScale3D(FVector(MenuScaleCm));
	MenuWidgetComponent->SetWidgetClass(USaoMirrorMenuWidget::StaticClass());
	MenuWidgetComponent->InitWidget();
	MenuWidget = Cast<USaoMirrorMenuWidget>(MenuWidgetComponent->GetUserWidgetObject());
	MenuWidgetComponent->SetVisibility(false);

	SAO_LOG(LogSaoVR, Log, TEXT("mirror: РіРѕС‚РѕРІ (loc=%s size=%.0fx%.0f menu=%s)"),
		*GetActorLocation().ToCompactString(), MirrorSizeCm.X, MirrorSizeCm.Y,
		MenuWidget ? TEXT("ok") : TEXT("missing"));
}

FTransform ASaoMirrorActor::ComputeMirroredCameraTransform(const FVector& EyeLocation, const FTransform& EyeTransform) const
{
	const FVector PlanePoint = GetActorLocation();
	const FVector Normal = GetActorForwardVector();

	// РћС‚СЂР°Р¶РµРЅРёРµ РїРѕР·РёС†РёРё РѕС‚РЅРѕСЃРёС‚РµР»СЊРЅРѕ РїР»РѕСЃРєРѕСЃС‚Рё Р·РµСЂРєР°Р»Р°.
	const float DistanceToPlane = FVector::DotProduct(EyeLocation - PlanePoint, Normal);
	const FVector MirroredLocation = EyeLocation - Normal * (2.0f * DistanceToPlane);

	// РћС‚СЂР°Р¶РµРЅРёРµ РѕСЃРµР№: РёР·РѕР±СЂР°Р¶РµРЅРёРµ РїРѕР»СѓС‡Р°РµС‚СЃСЏ Р·РµСЂРєР°Р»СЊРЅС‹Рј, РєР°Рє РІ РЅР°СЃС‚РѕСЏС‰РµРј Р·РµСЂРєР°Р»Рµ.
	const FQuat EyeRotation = EyeTransform.GetRotation();
	const FVector Forward = EyeRotation.GetForwardVector().MirrorByVector(Normal);
	const FVector Up = EyeRotation.GetUpVector().MirrorByVector(Normal);

	const FRotator MirroredRotation = FRotationMatrix::MakeFromXZ(Forward, Up).Rotator();

	return FTransform(MirroredRotation, MirroredLocation, FVector::OneVector);
}

void ASaoMirrorActor::CaptureMirror(const FVector& EyeLocation, const FTransform& EyeTransform)
{
	if (!Capture || !MirrorTarget)
	{
		return;
	}

	const FTransform CameraTransform = ComputeMirroredCameraTransform(EyeLocation, EyeTransform);
	Capture->SetWorldLocationAndRotation(CameraTransform.GetLocation(), CameraTransform.GetRotation());

	// РљР»РёРї РїРѕ РїР»РѕСЃРєРѕСЃС‚Рё Р·РµСЂРєР°Р»Р°: РІСЃС‘, С‡С‚Рѕ Р·Р° РїРѕР»РѕС‚РЅРѕРј, РІ РѕС‚СЂР°Р¶РµРЅРёРµ РЅРµ РїРѕРїР°РґР°РµС‚.
	Capture->ClipPlaneBase = GetActorLocation();
	Capture->ClipPlaneNormal = GetActorForwardVector();

	Capture->CaptureScene();
}

void ASaoMirrorActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	APlayerController* PC = SaoNet::GetLocalPlayerController(this);
	AVRPlayerPawn* PlayerPawn = PC ? Cast<AVRPlayerPawn>(PC->GetPawn()) : nullptr;
	if (!PlayerPawn)
	{
		bPlayerNear = false;
		bMenuOpen = false;
		return;
	}

	const FTransform EyeTransform = PlayerPawn->GetVREyeTransform();
	const FVector EyeLocation = EyeTransform.GetLocation();
	const float DistanceCm = FVector::Dist(EyeLocation, GetActorLocation());

	const bool bWasPlayerNear = bPlayerNear;
	bPlayerNear = DistanceCm <= ActivationRadiusCm;

	if (bPlayerNear)
	{
		const float Interval = (CaptureHz > 0.0f) ? 1.0f / CaptureHz : 0.0f;
		CaptureAccumulator += DeltaSeconds;
		if (!bWasPlayerNear || Interval <= 0.0f || CaptureAccumulator >= Interval)
		{
			CaptureAccumulator = 0.0f;
			CaptureMirror(EyeLocation, EyeTransform);
		}
	}

	UpdateMenuVisibility(DeltaSeconds, PlayerPawn, DistanceCm);

	if (bMenuOpen)
	{
		RefreshMenuAppearance();
		HandleFingertipPress(PlayerPawn, DistanceCm);
	}
}

void ASaoMirrorActor::UpdateMenuVisibility(float DeltaSeconds, AVRPlayerPawn* PlayerPawn, float DistanceCm)
{
	const bool bShouldOpen = DistanceCm <= MenuDistanceCm;
	const bool bChanged = (bShouldOpen != bMenuOpen);
	bMenuOpen = bShouldOpen;

	if (bChanged)
	{
		if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
		{
			Audio->PlaySfx(bMenuOpen ? ESaoSound::MenuOpen : ESaoSound::MenuClose, 0.65f, 0.03f);
		}
	}

	const float TargetAlpha = bShouldOpen ? 1.0f : 0.0f;
	MenuAlpha = FMath::FInterpConstantTo(MenuAlpha, TargetAlpha, DeltaSeconds, 4.0f);

	if (MenuWidgetComponent)
	{
		const bool bVisible = MenuAlpha > 0.01f;
		MenuWidgetComponent->SetVisibility(bVisible);

		// РњРµРЅСЋ СЃР»РµРіРєР° В«РІС‹РµР·Р¶Р°РµС‚В» РёР· СЂР°РјС‹, РєР°Рє РєСЂСѓР¶РєРё РіР»Р°РІРЅРѕРіРѕ РјРµРЅСЋ.
		const float Slide = (1.0f - MenuAlpha) * 18.0f;
		MenuWidgetComponent->SetRelativeLocation(
			FVector(2.0f + Slide, MenuOffsetRightCm, MenuOffsetUpCm));
	}

	if (MenuWidget)
	{
		MenuWidget->SetPanelAlpha(MenuAlpha);
	}
}

void ASaoMirrorActor::RefreshMenuAppearance()
{
	USaoAvatarSubsystem* Subsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaoAvatarSubsystem>() : nullptr;
	if (Subsystem && MenuWidget)
	{
		MenuWidget->SetAppearance(Subsystem->GetAppearance());
	}
}

void ASaoMirrorActor::HandleFingertipPress(AVRPlayerPawn* PlayerPawn, float DistanceCm)
{
	if (!MenuWidget || !MenuWidgetComponent || !PlayerPawn)
	{
		return;
	}

	USaoVRHandsComponent* Hands = PlayerPawn->GetHands();
	if (!Hands)
	{
		return;
	}

	PressCooldown = FMath::Max(0.0f, PressCooldown - GetWorld()->GetDeltaSeconds());

	const FTransform WidgetTransform = MenuWidgetComponent->GetComponentTransform();
	const float CanvasHalfW = USaoMirrorMenuWidget::CanvasW * 0.5f;
	const float CanvasHalfH = USaoMirrorMenuWidget::CanvasH * 0.5f;

	for (const EControllerHand Hand : { EControllerHand::Left, EControllerHand::Right })
	{
		UPoseableMeshComponent* PoseMesh = Hands->GetPoseMesh(Hand);
		if (!PoseMesh)
		{
			continue;
		}

		const FName TipBone = (Hand == EControllerHand::Left) ? FName(TEXT("index_03_l")) : FName(TEXT("index_03_r"));
		if (PoseMesh->GetBoneIndex(TipBone) == INDEX_NONE)
		{
			continue;
		}

		const FVector TipWorld = PoseMesh->GetBoneLocation(TipBone);
		const FVector Local = WidgetTransform.InverseTransformPosition(TipWorld);

		// РњРµРЅСЋ вЂ” РїР»РѕСЃРєРѕСЃС‚СЊ РїРµСЂРµРґ Р·РµСЂРєР°Р»РѕРј: X вЂ” РіР»СѓР±РёРЅР°, Y вЂ” РІРїСЂР°РІРѕ, Z вЂ” РІРІРµСЂС….
		if (FMath::Abs(Local.X) > PressDistanceCm)
		{
			continue;
		}

		const float CanvasX = Local.Y / FMath::Max(MenuScaleCm, KINDA_SMALL_NUMBER) + CanvasHalfW;
		const float CanvasY = -Local.Z / FMath::Max(MenuScaleCm, KINDA_SMALL_NUMBER) + CanvasHalfH;

		// Р РµР»СЊСЃ РєР°С‚РµРіРѕСЂРёР№.
		bool bHit = false;
		for (int32 Category = 0; Category < USaoMirrorMenuWidget::CategoryCount; ++Category)
		{
			const FVector2f Center = USaoMirrorMenuWidget::CategoryCenter(Category);
			const float DistPx = (FVector2f(CanvasX, CanvasY) - Center).Size();
			if (DistPx <= USaoMirrorMenuWidget::CategoryRadiusPx)
			{
				bHit = true;
				MenuWidget->SetPressed(Category, INDEX_NONE);
				if (PressCooldown <= 0.0f)
				{
					MenuWidget->SetActiveCategory(Category);
					PressCooldown = 0.28f;
					if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
					{
						Audio->PlaySfx(ESaoSound::UiClick, 0.85f);
					}
				}
				break;
			}
		}

		if (bHit)
		{
			break;
		}

		// Р­Р»РµРјРµРЅС‚С‹ СЃС‚СЂР°РЅРёС†С‹.
		TArray<FSaoMirrorElement> Elements;
		USaoMirrorMenuWidget::GetElements(MenuWidget->GetActiveCategory(), Elements);
		for (int32 Index = 0; Index < Elements.Num(); ++Index)
		{
			const FSaoMirrorElement& Element = Elements[Index];
			const float DistPx = (FVector2f(CanvasX, CanvasY) - Element.Center).Size();
			if (DistPx <= USaoMirrorMenuWidget::ElementRadiusPx)
			{
				bHit = true;
				MenuWidget->SetPressed(MenuWidget->GetActiveCategory(), Index);
				if (PressCooldown <= 0.0f)
				{
					ApplyElement(MenuWidget->GetActiveCategory(), Index);
					PressCooldown = 0.35f;
					if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
					{
						Audio->PlaySfx(ESaoSound::UiSelect, 0.9f);
					}
				}
				break;
			}
		}

		if (bHit)
		{
			break;
		}

		// РЎРІРѕС‚С‡Рё С†РІРµС‚Р°.
		const int32 ActiveCategory = MenuWidget->GetActiveCategory();
		const int32 SwatchCount = USaoMirrorMenuWidget::GetSwatchCount(ActiveCategory);
		for (int32 Index = 0; Index < SwatchCount; ++Index)
		{
			const FVector2f Center = USaoMirrorMenuWidget::SwatchCenter(ActiveCategory, Index);
			const float HalfSize = USaoMirrorMenuWidget::SwatchSizePx * 0.5f;
			if (FMath::Abs(CanvasX - Center.X) <= HalfSize && FMath::Abs(CanvasY - Center.Y) <= HalfSize)
			{
				bHit = true;
				MenuWidget->SetPressed(ActiveCategory, 100 + Index);
				if (PressCooldown <= 0.0f)
				{
					ApplyElement(ActiveCategory, 100 + Index);
					PressCooldown = 0.35f;
					if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
					{
						Audio->PlaySfx(ESaoSound::UiSelect, 0.85f);
					}
				}
				break;
			}
		}

		if (bHit)
		{
			break;
		}
	}
}

void ASaoMirrorActor::ApplyElement(int32 Category, int32 Element)
{
	USaoAvatarSubsystem* Subsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaoAvatarSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	FSaoAvatarAppearance Appearance = Subsystem->GetAppearance();

	// Р­Р»РµРјРµРЅС‚С‹ С†РІРµС‚Р° РїСЂРёС…РѕРґСЏС‚ СЃ СЃРјРµС‰РµРЅРёРµРј 100, С‡С‚РѕР±С‹ РЅРµ РїРµСЂРµСЃРµРєР°С‚СЊСЃСЏ СЃ РєСЂСѓР¶РєР°РјРё.
	const bool bSwatch = Element >= 100;
	const int32 SwatchIndex = Element - 100;

	const TArray<FLinearColor>& Palette = USaoMirrorMenuWidget::GetSwatchPalette(Category);

	switch (Category)
	{
	case 0: // С‚РµР»Рѕ
		if (!bSwatch && (Element == 0 || Element == 1))
		{
			Appearance.Gender = (Element == 1) ? ESaoAvatarGender::Female : ESaoAvatarGender::Male;
		}
		break;

	case 1: // РєРѕР¶Р°
		if (bSwatch && Palette.IsValidIndex(SwatchIndex))
		{
			Appearance.SkinColor = Palette[SwatchIndex];
		}
		break;

	case 2: // РІРѕР»РѕСЃС‹: РєСЂСѓР¶РєРё С„РѕСЂРјС‹, СЃРІРѕС‚С‡Рё вЂ” С†РІРµС‚
		if (bSwatch)
		{
			if (Palette.IsValidIndex(SwatchIndex))
			{
				Appearance.HairColor = Palette[SwatchIndex];
			}
		}
		else
		{
			Appearance.HairStyleId = FMath::Clamp(Element, 0, FMath::Max(0, Subsystem->GetHairStyleCount() - 1));
		}
		break;

	case 3: // РіР»Р°Р·Р°
		if (bSwatch && Palette.IsValidIndex(SwatchIndex))
		{
			Appearance.EyeColor = Palette[SwatchIndex];
		}
		break;

	case 4: // РѕРґРµР¶РґР°
		if (!bSwatch)
		{
			if (Element == 0)
			{
				FRandomStream Stream(static_cast<int32>(FPlatformTime::Cycles()));
				Appearance.RandomizeOutfit(Stream,
					Subsystem->GetUpperCount(), Subsystem->GetLowerCount(), Subsystem->GetFootwearCount());
			}
			else
			{
				Appearance.HeightScale = 1.0f;
			}
		}
		break;

	default:
		return;
	}

	Subsystem->SetAppearance(Appearance);

	// РџСЂРёРјРµРЅСЏРµРј СЃСЂР°Р·Сѓ, РЅРµ РґРѕР¶РёРґР°СЏСЃСЊ СЃР»РµРґСѓСЋС‰РµРіРѕ BeginPlay.
	if (APlayerController* PC = SaoNet::GetLocalPlayerController(this))
	{
		if (AVRPlayerPawn* PlayerPawn = Cast<AVRPlayerPawn>(PC->GetPawn()))
		{
			if (USaoAvatarComponent* Avatar = PlayerPawn->GetAvatar())
			{
				Avatar->ApplyAppearance(Appearance);
			}
		}
	}

	RefreshMenuAppearance();
}

FString ASaoMirrorActor::GetStatusString() const
{
	return FString::Printf(
		TEXT("near=%d menu=%d distance=%.1f captureHz=%.1f view=%.0fcm shadows=%d target=%dx%d material=%s widget=%s"),
		bPlayerNear ? 1 : 0, bMenuOpen ? 1 : 0,
		MenuAlpha, CaptureHz,
		Capture ? Capture->MaxViewDistanceOverride : CaptureMaxViewDistanceCm,
		(Capture && Capture->ShowFlags.DynamicShadows) ? 1 : 0,
		MirrorTarget ? MirrorTarget->SizeX : RenderTargetSize,
		MirrorTarget ? MirrorTarget->SizeY : RenderTargetSize,
		MirrorMID ? TEXT("ok") : TEXT("missing"),
		MenuWidget ? TEXT("ok") : TEXT("missing"));
}
