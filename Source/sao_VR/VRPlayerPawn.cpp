// Copyright Epic Games, Inc. All Rights Reserved.

#include "VRPlayerPawn.h"

#include "SaoVRLog.h"

#include "Audio/SaoAudioSubsystem.h"
#include "Components/AudioComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HeadMountedDisplayTypes.h"
#include "Health/HealthComponent.h"
#include "IHeadMountedDisplay.h"
#include "IXRTrackingSystem.h"
#include "Logging/SaoLogMacros.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "MotionControllerComponent.h"
#include "AbilitySystemComponent.h"

#include "Avatar/SaoAvatarComponent.h"
#include "Combat/SaoDamage.h"
#include "Combat/SaoPlayerDeathComponent.h"
#include "Effects/SaoSkyDomeComponent.h"
#include "Effects/SaoWindEffectComponent.h"
#include "Effects/SaoPostProcessComponent.h"
#include "HUD/SaoHealthHudComponent.h"
#include "HUD/SaoHealthHudWidget.h"
#include "HUD/SaoKillResultComponent.h"
#include "Menu/SaoVRMenuComponent.h"
#include "Menu/SaoVRMenuActor.h"
#include "Skills/SaoWeaponActor.h"
#include "Inventory/SaoInventoryComponent.h"
#include "Inventory/SaoInventoryAbsorbEffect.h"
#include "Inventory/SaoInventoryItemComponent.h"
#include "Inventory/SaoInventoryTypes.h"
#include "Net/SaoVRPoseComponent.h"
#include "Progression/SaoProgressionSubsystem.h"
#include "Skills/SaoMotionSlotComponent.h"
#include "Skills/SaoSkillComponent.h"
#include "VR/SaoVRHandsComponent.h"
#include "VR/SaoVRInputComponent.h"
#include "Mirror/SaoMirrorActor.h"

// --------------------------------------------------------------- СЃРµС‚СЊ (РїРѕР·Р°)
// Р¤РёС‡Р° РІС‹РєР»СЋС‡РµРЅР° РїРѕ СѓРјРѕР»С‡Р°РЅРёСЋ: РїРѕРєР° cvar = 0, РєР°РґСЂ РїРµС€РєРё РїР»Р°С‚РёС‚ СЂРѕРІРЅРѕ РѕРґРЅСѓ
// РїСЂРѕРІРµСЂРєСѓ int. Р’РєР»СЋС‡Р°С‚СЊ С‚РѕР»СЊРєРѕ РІРјРµСЃС‚Рµ СЃ bReplicates Сѓ РїРµС€РєРё: Р±РµР· СЂРµРїР»РёРєР°С†РёРё
// ServerSendPose РЅРµРєСѓРґР° РёРґС‚Рё, Рё РїРѕР·Р° РЅРµ СѓР№РґС‘С‚ РЅРё РѕРґРЅРѕРјСѓ РєР»РёРµРЅС‚Сѓ.
static TAutoConsoleVariable<int32> CVarSaoNetPoseSend(
	TEXT("Sao.Net.PoseSend"),
	0,
	TEXT("1 = include this pawn in VR pose replication (still requires bReplicates on the pawn).\n")
	TEXT("1 = СЃР»Р°С‚СЊ РїРѕР·Сѓ VR-СЂРёРіР° СЃ СЌС‚РѕР№ РїРµС€РєРё (РІСЃС‘ СЂР°РІРЅРѕ С‚СЂРµР±СѓРµС‚ bReplicates Сѓ РїРµС€РєРё)."),
	ECVF_Default);

/** РћРґРёРЅ bool РЅР° РєР°РґСЂ: РµРґРёРЅСЃС‚РІРµРЅРЅР°СЏ СЃС‚РѕРёРјРѕСЃС‚СЊ РІС‹РєР»СЋС‡РµРЅРЅРѕР№ С„РёС‡Рё. */
static bool IsPoseSendEnabled()
{
	return CVarSaoNetPoseSend.GetValueOnGameThread() != 0;
}

AVRPlayerPawn::AVRPlayerPawn()
{
	PrimaryActorTick.bCanEverTick = true;

	// РљР°РїСЃСѓР»Сѓ РґРІРёРіР°РµС‚ CharacterMovement: РіСЂР°РІРёС‚Р°С†РёСЏ, СЃС‚СѓРїРµРЅСЊРєРё, СѓРїРѕСЂ РІ СЃС‚РµРЅС‹.
	GetCapsuleComponent()->InitCapsuleSize(34.0f, 88.0f);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = false;
	Move->MaxWalkSpeed = MoveSpeed;
	Move->BrakingDecelerationWalking = 2000.0f;
	Move->GroundFriction = 8.0f;

	// РќРѕР»СЊ VR-РїСЂРѕСЃС‚СЂР°РЅСЃС‚РІР° вЂ” РЅР° РїРѕР»Сѓ РїРѕРґ РєР°РїСЃСѓР»РѕР№ (РїРѕР»РѕР¶РµРЅРёРµ HMD РѕС‚СЃС‡РёС‚С‹РІР°РµС‚СЃСЏ РѕС‚ РїРѕР»Р°).
	VROrigin = CreateDefaultSubobject<USceneComponent>(TEXT("VROrigin"));
	VROrigin->SetupAttachment(GetCapsuleComponent());
	VROrigin->SetRelativeLocation(FVector(0.0f, 0.0f, -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()));

	VRCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("VRCamera"));
	VRCamera->SetupAttachment(VROrigin);
	VRCamera->bLockToHmd = true;
	VRCamera->bUsePawnControlRotation = false;
	VRCamera->SetRelativeLocation(FVector::ZeroVector);

	LeftController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("LeftController"));
	LeftController->SetupAttachment(VROrigin);
	LeftController->SetTrackingMotionSource(FName(TEXT("Left")));

	RightController = CreateDefaultSubobject<UMotionControllerComponent>(TEXT("RightController"));
	RightController->SetupAttachment(VROrigin);
	RightController->SetTrackingMotionSource(FName(TEXT("Right")));

	// ---- РїРѕРґСЃРёСЃС‚РµРјС‹ РїРµС€РєРё ------------------------------------------------
	// РљР°Р¶РґР°СЏ вЂ” РѕС‚РґРµР»СЊРЅС‹Р№ UActorComponent СЃРѕ СЃРІРѕРµР№ РѕС‚РІРµС‚СЃС‚РІРµРЅРЅРѕСЃС‚СЊСЋ (СЃРј. VRPlayerPawn.h).
	// РЎРѕР·РґР°СЋС‚СЃСЏ РІ РєРѕРЅСЃС‚СЂСѓРєС‚РѕСЂРµ, С‡С‚РѕР±С‹ РїРѕРїР°СЃС‚СЊ РІ CDO Рё СЃСѓС‰РµСЃС‚РІРѕРІР°С‚СЊ СЃ РїРµСЂРІРѕРіРѕ РєР°РґСЂР°.
	VRInput = CreateDefaultSubobject<USaoVRInputComponent>(TEXT("VRInput"));
	HandsComponent = CreateDefaultSubobject<USaoVRHandsComponent>(TEXT("Hands"));
	MenuComponent = CreateDefaultSubobject<USaoVRMenuComponent>(TEXT("Menu"));
	InventoryComponent = CreateDefaultSubobject<USaoInventoryComponent>(TEXT("Inventory"));
	HudComponent = CreateDefaultSubobject<USaoHealthHudComponent>(TEXT("Hud"));
	KillResultComponent = CreateDefaultSubobject<USaoKillResultComponent>(TEXT("KillResult"));
	DeathComponent = CreateDefaultSubobject<USaoPlayerDeathComponent>(TEXT("Death"));
	SkyDomeComponent = CreateDefaultSubobject<USaoSkyDomeComponent>(TEXT("SkyDome"));

	// ---- РІРµС‚РµСЂ РІ Р»РёС†Рѕ ----------------------------------------------------
	// РљРѕРјРїРѕРЅРµРЅС‚ СЃРѕР·РґР°С‘С‚СЃСЏ РІ РєРѕРЅСЃС‚СЂСѓРєС‚РѕСЂРµ, Р° РЅРµ С‚РѕР»СЊРєРѕ РІ BeginPlay: С‚Р°Рє РѕРЅ РїРѕРїР°РґР°РµС‚
	// РІ CDO РїРµС€РєРё, СЂРµРіРёСЃС‚СЂРёСЂСѓРµС‚СЃСЏ РІРјРµСЃС‚Рµ СЃ РЅРµР№ Рё РіР°СЂР°РЅС‚РёСЂРѕРІР°РЅРЅРѕ СЃСѓС‰РµСЃС‚РІСѓРµС‚ Рє РїРµСЂРІРѕРјСѓ
	// РєР°РґСЂСѓ. BeginPlay Р·РѕРІС‘С‚ EnsureWindEffect() вЂ” РёРґРµРјРїРѕС‚РµРЅС‚РЅСѓСЋ СЃС‚СЂР°С…РѕРІРєСѓ (Live Coding
	// РјРѕРі РїРµСЂРµСЃРѕР±СЂР°С‚СЊ РїРµС€РєСѓ Р±РµР· РЅРѕРІРѕРіРѕ subobject).
	WindEffect = CreateDefaultSubobject<USaoWindEffectComponent>(TEXT("WindEffect"));
	WindEffect->SetupAttachment(VRCamera);
	WindEffect->SetRelativeLocation(FVector::ZeroVector);
	WindEffect->SetRelativeRotation(FRotator::ZeroRotator);

	// ---- РїРѕСЃС‚-РїСЂРѕС†РµСЃСЃ РґР»СЏ Р°РЅРёРјРµ-СЃС‚РёР»СЏ ----------------------------------
	// Cel shading + outline + bloom РЅР°СЃС‚СЂРѕР№РєР°.
	PostProcessComponent = CreateDefaultSubobject<USaoPostProcessComponent>(TEXT("PostProcess"));

	// ------------------------------------------------------------------ СЃРєРёР»Р»С‹
	// ASC Р¶РёРІС‘С‚ РЅР° РїРµС€РєРµ (РІР»Р°РґРµР»РµС† = Р°РІР°С‚Р°СЂ = РїРµС€РєР°). РЎРїРѕСЃРѕР±РЅРѕСЃС‚Рё РІС‹РґР°С‘С‚ USaoSkillComponent,
	// РіРµРѕРјРµС‚СЂРёСЋ motion-СЃР»РѕС‚РѕРІ СЃС‡РёС‚Р°РµС‚ USaoMotionSlotComponent.
	AbilitySystem = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));
	SkillComponent = CreateDefaultSubobject<USaoSkillComponent>(TEXT("SkillComponent"));
	MotionSlots = CreateDefaultSubobject<USaoMotionSlotComponent>(TEXT("MotionSlots"));

	// ---- health -----------------------------------------------------------
	// Р—РґРѕСЂРѕРІСЊРµ Р¶РёРІС‘С‚ РЅР° РїРµС€РєРµ, РєР°Рє Рё Сѓ Р»СЋР±РѕРіРѕ РїРµСЂСЃРѕРЅР°Р¶Р°/РјРѕР±Р°: РѕРґРёРЅ РєРѕРјРїРѕРЅРµРЅС‚,
	// РЅРѕР»СЊ С‚РёРєРѕРІ, РЅР°СЂСѓР¶Сѓ С‚РѕР»СЊРєРѕ РґРµР»РµРіР°С‚С‹.
	HealthComponent = CreateDefaultSubobject<UHealthComponent>(TEXT("HealthComponent"));
	// База HP игрока: 250. Прогрессия берёт этот максимум за точку отсчёта
	// (AVRPlayerPawn::ApplyProgressionBonuses), поэтому задаём его до BeginPlay.
	if (HealthComponent)
	{
		HealthComponent->MaxHealth = BaseMaxHealth;
	}

	// ---- СЃРµС‚СЊ ------------------------------------------------------------
	// РљРѕРјРїРѕРЅРµРЅС‚ РїРѕР·С‹ РµСЃС‚СЊ Сѓ РїРµС€РєРё РІСЃРµРіРґР° (CDO), РЅРѕ СЃР°Рј РЅРёС‡РµРіРѕ РЅРµ РґРµР»Р°РµС‚, РїРѕРєР°
	// РЅРµ РІРєР»СЋС‡С‘РЅ Sao.Net.PoseSend: СЂРµРїР»РёРєР°С†РёСЏ РїРµС€РєРё РІ СЌС‚РѕРј С€Р°РіРµ РќР• РІРєР»СЋС‡Р°РµС‚СЃСЏ.
	PoseComponent = CreateDefaultSubobject<USaoVRPoseComponent>(TEXT("PoseComponent"));

	// ---- РјРѕРґСѓР»СЊРЅС‹Р№ Р°РІР°С‚Р°СЂ (Mutable) ---------------------------------------
	// РљРѕРјРїРѕРЅРµРЅС‚ РІСЃРµРіРґР° РЅР° РїРµС€РєРµ; РµСЃР»Рё CO РµС‰С‘ РЅРµ СЃРіРµРЅРµСЂРёСЂРѕРІР°РЅ, РѕРЅ С‚РёС…Рѕ РЅРёС‡РµРіРѕ
	// РЅРµ РґРµР»Р°РµС‚ Рё С€Р°Р±Р»РѕРЅРЅС‹Рµ РєРёСЃС‚Рё РѕСЃС‚Р°СЋС‚СЃСЏ СЂР°Р±РѕС‡РёРјРё.
	AvatarComponent = CreateDefaultSubobject<USaoAvatarComponent>(TEXT("Avatar"));
}

bool AVRPlayerPawn::IsLocalViewerPawn() const
{
	// РџРѕРєР° РїРµС€РєР° РЅРµ СЂРµРїР»РёС†РёСЂСѓРµС‚СЃСЏ (bReplicates=false), Р»РѕРєР°Р»СЊРЅС‹С… РєРѕРїРёР№ РЅРµ Р±С‹РІР°РµС‚
	// Рё РїСЂРѕРІРµСЂРєР° РІСЃРµРіРґР° true вЂ” РїРѕРІРµРґРµРЅРёРµ РѕРґРёРЅРѕС‡РЅРѕР№ РёРіСЂС‹ РЅРµ РјРµРЅСЏРµС‚СЃСЏ.
	if (IsLocallyControlled())
	{
		return true;
	}

	// BeginPlay РјРѕР¶РµС‚ РѕС‚СЂР°Р±РѕС‚Р°С‚СЊ СЂР°РЅСЊС€Рµ PossessedBy: РІ standalone РїРµС€РєР° Р±РµР·
	// РєРѕРЅС‚СЂРѕР»Р»РµСЂР° РІСЃС‘ СЂР°РІРЅРѕ РѕР±СЏР·Р°РЅР° СЃРѕР±СЂР°С‚СЊ СЃРІРѕР№ РІРёРґ, РёРЅР°С‡Рµ РєСѓРїРѕР» Рё РѕСЂСѓР¶РёРµ
	// РїСЂРѕСЃС‚Рѕ РЅРµ РїРѕСЏРІСЏС‚СЃСЏ.
	const UWorld* World = GetWorld();
	return World != nullptr && World->GetNetMode() == NM_Standalone;
}

void AVRPlayerPawn::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(InventoryComponent))
	{
		// Эффект живёт отдельным актором: подписка не удлиняет жизнь ни инвентарю, ни пешке.
		InventoryComponent->OnItemStoring.AddLambda(
			[](AActor* Item, ASaoVRMenuActor* Menu, const FVector& TargetWorld)
			{
				ASaoInventoryAbsorbEffect::SpawnForItem(Item, Menu, TargetWorld);
			});
	}
	if (IsLocalViewerPawn())
	{
		// Грузим заранее: отпускание предмета не должно платить за загрузку ассетов в кадре.
		ASaoInventoryAbsorbEffect::PreloadSystem();
	}

	GetCharacterMovement()->MaxWalkSpeed = MoveSpeed;

	// РџСЂС‹Р¶РѕРє: СЃРёР»Р° РёР· Config/DefaultGame.ini, СЃРµРєС†РёСЏ [SaoVR.Locomotion] JumpVelocity вЂ”
	// С‡С‚РѕР±С‹ РІС‹СЃРѕС‚Сѓ РјРѕР¶РЅРѕ Р±С‹Р»Рѕ РєСЂСѓС‚РёС‚СЊ Р±РµР· РїРµСЂРµСЃР±РѕСЂРєРё. 420 вЂ” РґРµС„РѕР»С‚ CharacterMovement
	// (в‰€90 СЃРј РІС‹СЃРѕС‚С‹, ~0.86 СЃ РІ РІРѕР·РґСѓС…Рµ).
	float JumpVelocity = 420.0f;
	if (GConfig != nullptr)
	{
		GConfig->GetFloat(TEXT("SaoVR.Locomotion"), TEXT("JumpVelocity"), JumpVelocity, GGameIni);
	}
	GetCharacterMovement()->JumpZVelocity = JumpVelocity;

	// HMD-РїРѕР·Р° СЃС‡РёС‚Р°РµС‚СЃСЏ РѕС‚ РїРѕР»Р°, Р° РЅРµ РѕС‚ С†РµРЅС‚СЂР° РєР°РїСЃСѓР»С‹.
	const bool bHasHmd = GEngine && GEngine->XRSystem.IsValid() &&
		GEngine->XRSystem->GetHMDDevice() && GEngine->XRSystem->GetHMDDevice()->IsHMDConnected();

	if (bHasHmd)
	{
		GEngine->XRSystem->SetTrackingOrigin(EHMDTrackingOrigin::LocalFloor);
		UE_LOG(LogSaoVR, Warning, TEXT("VR pawn: tracking origin = LocalFloor (XR system %s, HMD connected)"),
			*GEngine->XRSystem->GetSystemName().ToString());
	}
	else
	{
		// РЁР»РµРјР° РЅРµС‚: XR-СЃРёСЃС‚РµРјР° OpenXR РІ СЂРµРґР°РєС‚РѕСЂРµ РІСЃС‘ СЂР°РІРЅРѕ СЃСѓС‰РµСЃС‚РІСѓРµС‚, РїРѕСЌС‚РѕРјСѓ
		// РїСЂРѕРІРµСЂСЏРµРј РёРјРµРЅРЅРѕ РїРѕРґРєР»СЋС‡РµРЅРёРµ HMD. РРЅР°С‡Рµ РєР°РјРµСЂР° РІРёСЃРµР»Р° Р±С‹ РЅР° СѓСЂРѕРІРЅРµ РїРѕР»Р°.
		VRCamera->SetRelativeLocation(FVector(0.0f, 0.0f, 160.0f));
		UE_LOG(LogSaoVR, Warning, TEXT("VR pawn: no HMD connected, running flat, camera lifted to 160 cm"));
	}

	// РџРѕСЂСЏРґРѕРє РІР°Р¶РµРЅ: РєРёСЃС‚Рё СЃРѕР·РґР°СЋС‚СЃСЏ СЂР°РЅСЊС€Рµ РјРµРЅСЋ вЂ” Р¶РµСЃС‚-СЃРІР°Р№Рї Р±РµСЂС‘С‚ РёСЃС‚РѕС‡РЅРёРєРѕРј
	// РєРѕРЅС‡РёРє РїР°Р»СЊС†Р° РІРёРґРёРјРѕР№ РєРёСЃС‚Рё, Р° СЂСѓРєР° РєР»Р°РґС‘С‚СЃСЏ РІ РєРѕРЅС‚СЂРѕР»Р»РµСЂ РІ Hands::Init.
	if (VRInput)
	{
		VRInput->Init(this);
	}
	// РљРёСЃС‚Рё, РјРµРЅСЋ, РєСѓРїРѕР», РїРѕСЃС‚-РїСЂРѕС†РµСЃСЃ Рё РІРµС‚РµСЂ вЂ” В«СЃРІРѕР№В» РІРёРґ. РЎРѕР±РёСЂР°РµРј СЌС‚Рѕ РѕРґРЅРёРј
	// РёРґРµРјРїРѕС‚РµРЅС‚РЅС‹Рј РІС‹Р·РѕРІРѕРј: BeginPlay РЅР° РєР»РёРµРЅС‚Рµ РјРѕР¶РµС‚ РѕС‚СЂР°Р±РѕС‚Р°С‚СЊ РґРѕ possession,
	// Рё С‚РѕРіРґР° Р±РµР· РїРѕРІС‚РѕСЂРЅРѕРіРѕ Р·Р°С…РѕРґР° РёР· С…СѓРєРѕРІ РєРѕРЅС‚СЂРѕР»Р»РµСЂР° Сѓ РёРіСЂРѕРєР° РЅРµ Р±С‹Р»Рѕ Р±С‹ РЅРё
	// РєРёСЃС‚РµР№, РЅРё РєСѓРїРѕР»Р°. РџРѕСЂСЏРґРѕРє РІРЅСѓС‚СЂРё вЂ” РїСЂРµР¶РЅРёР№ (РєРёСЃС‚Рё СЂР°РЅСЊС€Рµ РјРµРЅСЋ).
	if (IsLocalViewerPawn())
	{
		EnsureLocalViewInitialized();
	}
	if (HudComponent)
	{
		HudComponent->Init(this);
	}
	if (KillResultComponent)
	{
		KillResultComponent->Init(this);
	}
	// Death РЅР°РјРµСЂРµРЅРЅРѕ РќР• РіРµР№С‚РёС‚СЃСЏ: РїСЂРµР·РµРЅС‚Р°С†РёСЏ СЃРјРµСЂС‚Рё С‡СѓР¶РѕРіРѕ РёРіСЂРѕРєР° РґРѕР»Р¶РЅР° СѓРјРµС‚СЊ
	// РѕС‚СЂР°Р±РѕС‚Р°С‚СЊ РЅР° РєР»РёРµРЅС‚Р°С…, РєРѕС‚РѕСЂС‹Рµ РµРіРѕ РІРёРґСЏС‚ (СЌС‚Рѕ РѕС‚РґРµР»СЊРЅРѕРµ СЂРµС€РµРЅРёРµ).
	if (DeathComponent)
	{
		DeathComponent->Init(this);
	}
	if (HealthComponent && IsLocalViewerPawn())
	{
		HealthComponent->OnDamaged.AddUniqueDynamic(this, &AVRPlayerPawn::HandlePlayerDamaged);
		HealthComponent->OnHealed.AddUniqueDynamic(this, &AVRPlayerPawn::HandlePlayerHealed);
	}

	// Р‘РµР· С€Р»РµРјР° Р¶РµСЃС‚-СЃРІР°Р№Рї РїСЂРѕРІРµСЂРёС‚СЊ РЅРµС‡РµРј, РїРѕСЌС‚РѕРјСѓ РІРєР»СЋС‡Р°РµРј РґРµРјРѕ-С†РёРєР» СЃРїРµС†РёР°Р»СЊРЅРѕ
	// РґР»СЏ Р·Р°РїРёСЃРё РІРёРґРµРѕ: РјРµРЅСЋ СЂР°СЃРєСЂС‹РІР°РµС‚СЃСЏ СЃР°РјРѕ, РІСЃРµ РєСЂСѓР¶РєРё РїРѕ РѕС‡РµСЂРµРґРё В«РЅР°Р¶РёРјР°СЋС‚СЃСЏВ».
	// РўРѕР»СЊРєРѕ В«СЃРІРѕРµРјСѓВ» РІРёРґСѓ: РґРµРјРѕ СЃРїР°РІРЅРёС‚ Р°РєС‚РѕСЂ РјРµРЅСЋ Рё РёРіСЂР°РµС‚ Р·РІСѓРєРё.
	if (IsLocalViewerPawn() && !bHasHmd && MenuComponent)
	{
		MenuComponent->StartFlatPreviewDemo();
	}

	// РћСЂСѓР¶РёРµ, РЅРѕР¶РЅС‹ Рё СЃС‚РѕР» СЃРїР°РІРЅРёС‚ InitializeSkills() вЂ” С‚РѕР¶Рµ С‚РѕР»СЊРєРѕ Сѓ Р»РѕРєР°Р»СЊРЅРѕРіРѕ РёРіСЂРѕРєР°.
	if (IsLocalViewerPawn())
	{
		EnsureSkillsInitialized();
	}
	// Зеркало кастомизации: в уровне его может не быть — ставим кодом у спавна.
	if (IsLocalViewerPawn())
	{
		EnsureMirrorActor();
		if (UGameInstance* GI = GetGameInstance())
		{
			if (USaoProgressionSubsystem* Prog = GI->GetSubsystem<USaoProgressionSubsystem>())
			{
				Prog->BindPawn(this);
			}
		}
	}
}

void AVRPlayerPawn::InitializeSkills()
{
	if (bSkillsInitialized || !AbilitySystem || !SkillComponent || !MotionSlots)
	{
		return;
	}

	bSkillsInitialized = true;

	// Owner = Avatar = РїРµС€РєР°: ASC Р±РµР· РѕС‚РґРµР»СЊРЅРѕРіРѕ PlayerState, СЃРїРѕСЃРѕР±РЅРѕСЃС‚Рё РЅР° РІР»Р°РґРµР»СЊС†Рµ.
	AbilitySystem->InitAbilityActorInfo(this, this);

	SkillComponent->Initialize(AbilitySystem, LeftController, RightController, VROrigin, VRCamera, MotionSlots);

	// РџСЂРёС‘РјРѕС‡РЅС‹Р№ СЃР°РјРѕС‚РµСЃС‚ РІСЃРµР№ С†РµРїРѕС‡РєРё. Р¤Р»Р°Рі РІ ini: [SaoVR.Skills] SelfTestOnBeginPlay=true
	// (С‡РёС‚Р°РµС‚СЃСЏ РЅР° СЃС‚Р°СЂС‚Рµ, РїРѕСЌС‚РѕРјСѓ РїРѕСЃР»Рµ РїСЂР°РІРєРё ini СЂРµРґР°РєС‚РѕСЂ РЅР°РґРѕ РїРµСЂРµР·Р°РїСѓСЃС‚РёС‚СЊ).
	// РРЅСЉРµРєС†РёСЏ РІРІРѕРґР° РІ PIE РІ СЌС‚РѕРј РїСЂРѕРµРєС‚Рµ РЅРµ СЂР°Р±РѕС‚Р°РµС‚, РїРѕСЌС‚РѕРјСѓ СЃС†РµРЅР°СЂРёР№ РіРѕРЅСЏРµС‚СЃСЏ РёР· РєРѕРґР°.
	bool bSelfTest = false;
	GConfig->GetBool(TEXT("SaoVR.Skills"), TEXT("SelfTestOnBeginPlay"), bSelfTest, GGameIni);
	if (bSelfTest || FParse::Param(FCommandLine::Get(), TEXT("SaoSkillsSelfTest")))
	{
		UE_LOG(LogSaoVR, Log, TEXT("РЎРєРёР»Р»С‹: Р·Р°РїСѓСЃРєР°СЋ РїСЂРёС‘РјРѕС‡РЅС‹Р№ СЃР°РјРѕС‚РµСЃС‚ SaoSkillsSelfTest"));
		SkillComponent->RunSelfTest();
	}
}

void AVRPlayerPawn::EnsureSkillsInitialized()
{
	if (bSkillsInitialized)
	{
		return;
	}

	// InitializeSkills() СЃР°Рј РІС‹СЃС‚Р°РІР»СЏРµС‚ bSkillsInitialized вЂ” Рё РЅР°РјРµСЂРµРЅРЅРѕ РЅРµ РІС‹СЃС‚Р°РІР»СЏРµС‚,
	// РµСЃР»Рё РєРѕРјРїРѕРЅРµРЅС‚С‹ РЅРµ РіРѕС‚РѕРІС‹. Р—РґРµСЃСЊ С„Р»Р°Рі РІС‚РѕСЂРѕР№ СЂР°Р· РЅРµ РїРёС€РµРј: РёРЅР°С‡Рµ РЅРµСѓРґР°С‡РЅР°СЏ
	// РїРѕРїС‹С‚РєР° (РЅР°РїСЂРёРјРµСЂ, РёР· СЂР°РЅРЅРµРіРѕ С…СѓРєР° РєРѕРЅС‚СЂРѕР»Р»РµСЂР°) РЅР°РІСЃРµРіРґР° Р·Р°РїСЂРµС‚РёР»Р° Р±С‹ РїРѕРІС‚РѕСЂ.
	InitializeSkills();
}

void AVRPlayerPawn::EnsureLocalViewInitialized()
{
	if (bLocalViewInitialized)
	{
		return;
	}

	// РљРёСЃС‚Рё СЂР°РЅСЊС€Рµ РјРµРЅСЋ: Р¶РµСЃС‚-СЃРІР°Р№Рї Р±РµСЂС‘С‚ РёСЃС‚РѕС‡РЅРёРєРѕРј РєРѕРЅС‡РёРє РїР°Р»СЊС†Р° РІРёРґРёРјРѕР№ РєРёСЃС‚Рё,
	// Р° СЂСѓРєР° РєР»Р°РґС‘С‚СЃСЏ РІ РєРѕРЅС‚СЂРѕР»Р»РµСЂ РІ Hands::Init.
	if (HandsComponent)
	{
		HandsComponent->Init(this);
	}
	// РђРІР°С‚Р°СЂ вЂ” РїРѕСЃР»Рµ РєРёСЃС‚РµР№: Сѓ РЅРµРіРѕ С‚РѕС‚ Р¶Рµ СЃРєРµР»РµС‚, Р° РєРёСЃС‚Рё РґР°СЋС‚ РєРѕРЅС‡РёРєРё РїР°Р»СЊС†РµРІ
	// РґР»СЏ РјРµРЅСЋ Рё С…РІР°С‚Р° РјРµС‡Р°, РїРѕРєР° Mutable РЅРµ СЃРіРµРЅРµСЂРёСЂРѕРІР°Р» С‚РµР»Рѕ.
	if (AvatarComponent)
	{
		AvatarComponent->Init(this);
	}
	if (MenuComponent)
	{
		MenuComponent->Init(this);
	}

	// РљСѓРїРѕР» РЅРµР±Р° (СЃС„РµСЂР° 800 Рј + Destroy() С‡СѓР¶РёС… SaoSkyDome* РІ РјРёСЂРµ) Рё РїРѕСЃС‚-РїСЂРѕС†РµСЃСЃ:
	// Сѓ РЅРµ-Р»РѕРєР°Р»СЊРЅРѕР№ РєРѕРїРёРё РїРµС€РєРё СЌС‚Рѕ Р±С‹Р»Рё Р±С‹ Р»РёС€РЅРёРµ РјРёСЂРѕРІС‹Рµ Р°РєС‚РѕСЂС‹.
	if (SkyDomeComponent)
	{
		SkyDomeComponent->Init(this);
	}
	if (PostProcessComponent)
	{
		PostProcessComponent->Init(this);
	}

	// Р’РµС‚РµСЂ вЂ” РїСЂРѕС†РµРґСѓСЂРЅС‹Р№ РјРµС€ РЅР° VRCamera; Р±РµР· РїСЂРёРІСЏР·РєРё Рє СЃРІРѕРµР№ РєР°РјРµСЂРµ РѕРЅ Р±РµСЃРїРѕР»РµР·РµРЅ.
	EnsureWindEffect();

	bLocalViewInitialized = true;
}

UAbilitySystemComponent* AVRPlayerPawn::GetAbilitySystemComponent() const
{
	return AbilitySystem;
}

void AVRPlayerPawn::SaoSkillsStatus()
{
	InitializeSkills();

	const FString Status = SkillComponent
		? SkillComponent->GetStatusString()
		: FString(TEXT("СЃРёСЃС‚РµРјР° СЃРєРёР»Р»РѕРІ РЅРµ РёРЅРёС†РёР°Р»РёР·РёСЂРѕРІР°РЅР°"));

	UE_LOG(LogSaoVR, Log, TEXT("=== SAO SKILLS ===\n%s"), *Status);
}

void AVRPlayerPawn::SaoSkillsReload()
{
	InitializeSkills();

	if (SkillComponent)
	{
		SkillComponent->ReloadSettings();
	}
}

void AVRPlayerPawn::SaoSkillsSelfTest()
{
	InitializeSkills();

	if (SkillComponent)
	{
		SkillComponent->RunSelfTest();
	}
}

void AVRPlayerPawn::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	// Р’ BeginPlay РїРµС€РєР° РјРѕР¶РµС‚ Р±С‹С‚СЊ РµС‰С‘ РЅРµ РїРѕРґ РєРѕРЅС‚СЂРѕР»РµРј вЂ” Р·РґРµСЃСЊ HUD СЃРѕР·РґР°С‘С‚СЃСЏ РіР°СЂР°РЅС‚РёСЂРѕРІР°РЅРЅРѕ.
	if (HudComponent)
	{
		HudComponent->EnsureHealthHud();
	}

	// PossessedBy РІ СЃРµС‚РµРІРѕР№ РёРіСЂРµ РІС‹Р·С‹РІР°РµС‚СЃСЏ С‚РѕР»СЊРєРѕ РЅР° СЃРµСЂРІРµСЂРµ (Pawn.h: В«Only called on
	// the server (or in standalone)В»): РІ standalone СЌС‚Рѕ РІС‚РѕСЂРѕР№ С€Р°РЅСЃ РїРѕСЃР»Рµ BeginPlay,
	// РЅР° listen server вЂ” РјРѕРјРµРЅС‚, РєРѕРіРґР° РїРµС€РєР° С…РѕСЃС‚Р° СЃС‚Р°РЅРѕРІРёС‚СЃСЏ Р»РѕРєР°Р»СЊРЅРѕР№. Р’РЅСѓС‚СЂРё
	// Super::PossessedBy СѓР¶Рµ СЃСЂР°Р±РѕС‚Р°Р» NotifyControllerChanged (Pawn.cpp:709), РїРѕСЌС‚РѕРјСѓ
	// Р·РґРµСЃСЊ РІС‹Р·РѕРІ С‡Р°С‰Рµ РІСЃРµРіРѕ РїСѓСЃС‚РѕР№ вЂ” РїР°СЂРЅСѓСЋ РёРЅРёС†РёР°Р»РёР·Р°С†РёСЋ РіР°СЃСЏС‚ С„Р»Р°РіРё.
	if (IsLocalViewerPawn())
	{
		EnsureLocalViewInitialized();
		EnsureSkillsInitialized();
		if (UGameInstance* GI = GetGameInstance())
		{
			if (USaoProgressionSubsystem* Prog = GI->GetSubsystem<USaoProgressionSubsystem>())
			{
				Prog->BindPawn(this);
			}
		}
	}
}

void AVRPlayerPawn::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();

	// На owning-клиенте PossessedBy не вызывается вовсе: контроллер приходит через
	// APlayerController::ClientRestart_Implementation (PlayerController.cpp:855), а
	// репликация контроллера — в APawn::OnRep_Controller (Pawn.cpp:641-644); оба пути
	// ведут в этот хук. Непоссессированный павн (UnPossessed, Pawn.cpp:735) сюда тоже
	// попадает — но там IsLocalViewerPawn() уже решает, а флаги не дадут
	// инициализироваться дважды.
	if (IsLocalViewerPawn())
	{
		EnsureLocalViewInitialized();
		EnsureSkillsInitialized();
		if (UGameInstance* GI = GetGameInstance())
		{
			if (USaoProgressionSubsystem* Prog = GI->GetSubsystem<USaoProgressionSubsystem>())
			{
				Prog->BindPawn(this);
			}
		}
	}
}

FTransform AVRPlayerPawn::GetVREyeTransform() const
{
	return VRCamera ? VRCamera->GetComponentTransform() : GetActorTransform();
}

bool AVRPlayerPawn::IsPlayerDead() const
{
	return DeathComponent && DeathComponent->IsPlayerDead();
}

// ---------------------------------------------------------------- menu (С„Р°СЃР°Рґ)
void AVRPlayerPawn::ToggleMenu(const FString& TriggerName)
{
	if (MenuComponent)
	{
		MenuComponent->ToggleMenu(TriggerName);
	}
}

void AVRPlayerPawn::OpenMenu(const FString& TriggerName)
{
	if (MenuComponent)
	{
		MenuComponent->OpenMenu(TriggerName);
	}
}

void AVRPlayerPawn::OpenMenuAt(const FVector& SwipeStart, const FString& TriggerName)
{
	if (MenuComponent)
	{
		MenuComponent->OpenMenuAt(SwipeStart, TriggerName);
	}
}

void AVRPlayerPawn::CloseMenu(const FString& TriggerName)
{
	if (MenuComponent)
	{
		MenuComponent->CloseMenu(TriggerName);
	}
}

void AVRPlayerPawn::SaoMenuToggle()
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuToggle();
	}
}

void AVRPlayerPawn::SaoMenuOpen()
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuOpen();
	}
}

void AVRPlayerPawn::SaoMenuClose()
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuClose();
	}
}

void AVRPlayerPawn::SaoMenuGestureDebug(bool bActive)
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuGestureDebug(bActive);
	}
}

void AVRPlayerPawn::SaoMenuTouch(int32 ButtonNumber)
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuTouch(ButtonNumber);
	}
}

void AVRPlayerPawn::SaoMenuAvatarConfirm()
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuAvatarConfirm();
	}
}

void AVRPlayerPawn::SaoMenuProgNode(int32 NodeId)
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuProgNode(NodeId);
	}
}

void AVRPlayerPawn::SaoMenuSubTouch(int32 SubNumber)
{
	if (MenuComponent) { MenuComponent->SaoMenuSubTouch(SubNumber); }
}

void AVRPlayerPawn::SaoMenuSub3Touch(int32 Sub3Number)
{
	if (MenuComponent) { MenuComponent->SaoMenuSub3Touch(Sub3Number); }
}

void AVRPlayerPawn::SaoMenuSub3Action(int32 Action)
{
	if (MenuComponent) { MenuComponent->SaoMenuSub3Action(Action); }
}

void AVRPlayerPawn::SaoMenuSub4Touch(int32 Sub4Number)
{
	if (MenuComponent) { MenuComponent->SaoMenuSub4Touch(Sub4Number); }
}

void AVRPlayerPawn::SaoMenuDialogAction(int32 Action)
{
	if (MenuComponent) { MenuComponent->SaoMenuDialogAction(Action); }
}

void AVRPlayerPawn::SaoMenuMapZoom(int32 BtnIndex)
{
	if (MenuComponent) { MenuComponent->SaoMenuMapZoom(BtnIndex); }
}

void AVRPlayerPawn::SaoMenuProgAction(int32 Action)
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuProgAction(Action);
	}
}

void AVRPlayerPawn::SaoMenuAppraisalConfirm()
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuAppraisalConfirm();
	}
}

void AVRPlayerPawn::SaoMenuDistance(float DistanceCm)
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuDistance(DistanceCm);
	}
}

void AVRPlayerPawn::SaoMenuSwipeTest()
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuSwipeTest();
	}
}

void AVRPlayerPawn::SaoMenuStatus()
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuStatus();
	}
}

void AVRPlayerPawn::SaoMenuCloseDistance(float DistanceCm)
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuCloseDistance(DistanceCm);
	}
}

void AVRPlayerPawn::SaoMenuDistanceTest()
{
	if (MenuComponent)
	{
		MenuComponent->SaoMenuDistanceTest();
	}
}

// ----------------------------------------------------------------- inventory
void AVRPlayerPawn::SaoInventoryStatus()
{
	const USaoInventoryComponent* Inventory = GetInventory();
	if (!IsValid(Inventory))
	{
		UE_LOG(LogSaoVR, Warning, TEXT("[SaoInventory.Status] inventory=none"));
		return;
	}
	const TArray<FSaoInventoryItemRecord> Items = Inventory->GetItems();
	UE_LOG(LogSaoVR, Display, TEXT("[SaoInventory.Status] items=%d last=%d"),
		Items.Num(), static_cast<int32>(Inventory->GetLastStoreResult()));
	for (const FSaoInventoryItemRecord& Item : Items)
	{
		UE_LOG(LogSaoVR, Display, TEXT("[SaoInventory.Status] id=%s type=%s name=%s weapon=%d damage=%.1f"),
			*Item.ItemId.ToString(), *Item.ItemType.ToString(), *Item.DisplayName.ToString(),
			Item.bIsWeapon ? 1 : 0, Item.WeaponDamage);
	}
}

void AVRPlayerPawn::SaoInventorySelfTest()
{
	USaoInventoryComponent* Inventory = GetInventory();
	USaoSkillComponent* Skills = GetSkillComponent();
	ASaoWeaponActor* Weapon = Skills ? Skills->GetWeapon() : nullptr;
	if (!IsValid(Inventory) || !IsValid(Weapon))
	{
		UE_LOG(LogSaoVR, Error, TEXT("[SaoInventory.SelfTest] FAIL: inventory=%d weapon=%d"),
			IsValid(Inventory) ? 1 : 0, IsValid(Weapon) ? 1 : 0);
		return;
	}

	if (!Weapon->IsHeld() && !Skills->TryGrab(EControllerHand::Right))
	{
		UE_LOG(LogSaoVR, Error, TEXT("[SaoInventory.SelfTest] FAIL: рука не взяла оружие"));
		return;
	}

	USaoVRMenuComponent* MenuComp = GetMenu();
	if (!MenuComp)
	{
		UE_LOG(LogSaoVR, Error, TEXT("[SaoInventory.SelfTest] FAIL: нет компонента меню"));
		return;
	}
	if (!MenuComp->IsMenuVisible())
	{
		MenuComp->OpenMenu(TEXT("SaoInventorySelfTest"));
	}
	ASaoVRMenuActor* MenuActor = MenuComp->GetMenuActor();
	if (!IsValid(MenuActor) || !MenuActor->IsMenuVisible())
	{
		UE_LOG(LogSaoVR, Error, TEXT("[SaoInventory.SelfTest] FAIL: меню не открылось"));
		return;
	}

	// Опорная точка — центр панели: заведомо внутри границ меню.
	const FVector Target = MenuActor->GetActorTransform().GetLocation();
	const bool bNear = Inventory->IsReleaseLocationNearMenu(Target);
	ESaoInventoryStoreResult Reason = ESaoInventoryStoreResult::Busy;
	const bool bCan = Inventory->CanStoreReleasedActor(Weapon, Target, &Reason);
	UE_LOG(LogSaoVR, Display, TEXT("[SaoInventory.SelfTest] near=%d can=%d reason=%d items_before=%d"),
		bNear ? 1 : 0, bCan ? 1 : 0, static_cast<int32>(Reason), Inventory->GetItems().Num());
	if (!bCan)
	{
		UE_LOG(LogSaoVR, Error, TEXT("[SaoInventory.SelfTest] FAIL: предмет не принят (reason=%d)"), static_cast<int32>(Reason));
		return;
	}

	Weapon->ReleaseGrab();
	// Для проверки глазами ставим меч перед панелью: в реальной игре он там и есть
	// (игрок подносит руку к меню), а не у бедра, как в тестовом хвате.
	const FTransform PreviewPose(MenuActor->GetActorRotation(),
		Target + MenuActor->GetActorForwardVector() * 45.0f);
	Weapon->PlaceAtRest(PreviewPose);
	UE_LOG(LogSaoVR, Display, TEXT("[SaoInventory.SelfTest] preview_pose=%s menu=%s"),
		*PreviewPose.GetLocation().ToCompactString(), *Target.ToCompactString());
	const bool bStored = Inventory->TryStoreReleasedActor(Weapon, Target);

	ASaoInventoryAbsorbEffect* Effect = nullptr;
	for (TActorIterator<ASaoInventoryAbsorbEffect> It(GetWorld()); It; ++It)
	{
		Effect = *It;
		break;
	}
	const int32 Particles = IsValid(Effect) ? Effect->GetSurfaceParticleCount() : 0;
	const bool bEffectActive = IsValid(Effect) && Effect->HasActiveNiagara();
	const bool bItemHidden = Weapon->IsHidden();
	const bool bInInventory = IsValid(Weapon->GetInventoryItem()) && Weapon->GetInventoryItem()->IsInInventory();

	UE_LOG(LogSaoVR, Display,
		TEXT("[SaoInventory.SelfTest] stored=%d hidden=%d in_inventory=%d effect=%d particles=%d items_after=%d"),
		bStored ? 1 : 0, bItemHidden ? 1 : 0, bInInventory ? 1 : 0, bEffectActive ? 1 : 0, Particles,
		Inventory->GetItems().Num());

	const bool bPass = bStored && bItemHidden && bInInventory && bEffectActive && Particles > 0;
	UE_LOG(LogSaoVR, Display, TEXT("[SaoInventory.SelfTest] RESULT %s"), bPass ? TEXT("PASS") : TEXT("FAIL"));
}

void AVRPlayerPawn::SaoInventoryRetrieve()
{
	USaoInventoryComponent* Inventory = GetInventory();
	USaoVRMenuComponent* MenuComp = GetMenu();
	ASaoVRMenuActor* MenuActor = MenuComp ? MenuComp->GetMenuActor() : nullptr;
	if (!IsValid(Inventory) || !IsValid(MenuActor))
	{
		UE_LOG(LogSaoVR, Warning, TEXT("[SaoInventory.Retrieve] inventory/menu недоступны"));
		return;
	}
	const TArray<FSaoInventoryItemRecord> Items = Inventory->GetItems();
	if (Items.IsEmpty())
	{
		UE_LOG(LogSaoVR, Warning, TEXT("[SaoInventory.Retrieve] инвентарь пуст"));
		return;
	}

	// Возврат перед панелью, лицом к игроку: предмет снова можно взять рукой.
	const FTransform Place = FTransform(MenuActor->GetActorRotation(),
		MenuActor->GetActorLocation() + MenuActor->GetActorForwardVector() * 20.0);
	AActor* Restored = nullptr;
	const bool bOk = Inventory->TryRetrieve(Items[0].ItemId, Place, Restored);
	UE_LOG(LogSaoVR, Display, TEXT("[SaoInventory.Retrieve] ok=%d actor=%s hidden=%d items=%d"),
		bOk ? 1 : 0, IsValid(Restored) ? *Restored->GetName() : TEXT("none"),
		(IsValid(Restored) && Restored->IsHidden()) ? 1 : 0, Inventory->GetItems().Num());
}

// -------------------------------------------------------------------- health
float AVRPlayerPawn::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent,
	AController* EventInstigator, AActor* DamageCauser)
{
	// Super СЂР°СЃСЃС‹Р»Р°РµС‚ OnTakeAnyDamage Рё РІРѕР·РІСЂР°С‰Р°РµС‚ СЂРµР°Р»СЊРЅС‹Р№ СѓСЂРѕРЅ; РґР°Р»СЊС€Рµ вЂ” РІ РєРѕРјРїРѕРЅРµРЅС‚.
	const float AppliedDamage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (AppliedDamage > 0.0f && HealthComponent)
	{
		SaoDamage::ApplyToComponent(HealthComponent, AppliedDamage, DamageCauser, EventInstigator);
	}
	return AppliedDamage;
}

void AVRPlayerPawn::SaoHpSet(float Percent)
{
	if (!HealthComponent)
	{
		return;
	}

	const float ClampedPercent = FMath::Clamp(Percent, 0.0f, 100.0f);
	HealthComponent->SetHealth(HealthComponent->GetMaxHealth() * ClampedPercent / 100.0f);
	UE_LOG(LogSaoVR, Log, TEXT("SaoHpSet %.1f%% -> %.1f/%.1f"),
		ClampedPercent, HealthComponent->GetHealth(), HealthComponent->GetMaxHealth());
}

void AVRPlayerPawn::SaoHpDamage(float Amount)
{
	if (!HealthComponent)
	{
		return;
	}

	const float Applied = SaoDamage::ApplyToComponent(HealthComponent, Amount);
	UE_LOG(LogSaoVR, Log, TEXT("SaoHpDamage %.1f (applied %.1f) -> %.1f/%.1f"),
		Amount, Applied, HealthComponent->GetHealth(), HealthComponent->GetMaxHealth());
}

void AVRPlayerPawn::SaoHpHeal(float Amount)
{
	if (!HealthComponent)
	{
		return;
	}

	const float Applied = SaoDamage::HealToComponent(HealthComponent, Amount);
	UE_LOG(LogSaoVR, Log, TEXT("SaoHpHeal %.1f (applied %.1f) -> %.1f/%.1f"),
		Amount, Applied, HealthComponent->GetHealth(), HealthComponent->GetMaxHealth());
}

void AVRPlayerPawn::SaoHudShow()
{
	if (HudComponent)
	{
		HudComponent->SaoHudShow();
	}
}

void AVRPlayerPawn::SaoHudFloat(int32 bEnable)
{
	if (HudComponent)
	{
		HudComponent->SaoHudFloat(bEnable);
	}
}

void AVRPlayerPawn::SaoHudStatus()
{
	if (HudComponent)
	{
		HudComponent->SaoHudStatus();
	}
}

void AVRPlayerPawn::SaoKillResultTest(int32 Exp, int32 Col, int32 Items)
{
	if (!KillResultComponent)
	{
		return;
	}
	FSaoMobKillReward Reward;
	Reward.Exp = Exp;
	Reward.Col = Col;
	Reward.Items = Items;
	Reward.MobName = TEXT("TestMob");
	KillResultComponent->ShowKillResult(Reward);
}

void AVRPlayerPawn::SaoKillResultHide()
{
	if (KillResultComponent)
	{
		KillResultComponent->HideKillResult();
	}
}

void AVRPlayerPawn::SaoKillResultStatus()
{
	if (KillResultComponent)
	{
		KillResultComponent->LogStatus();
	}
}

// ------------------------------------------------------------ прогрессия
void AVRPlayerPawn::ApplyProgressionBonuses(const FSaoProgressionBonuses& Bonuses, int32 NewLevel)
{
	if (HealthComponent)
	{
		if (!bBaseMaxHealthCaptured)
		{
			BaseMaxHealth = FMath::Max(1.0f, HealthComponent->GetMaxHealth());
			bBaseMaxHealthCaptured = true;
		}
		const float OldMax = HealthComponent->GetMaxHealth();
		const float TargetMax = BaseMaxHealth + FMath::Max(0.0f, Bonuses.BonusMaxHealth);
		if (!FMath::IsNearlyEqual(OldMax, TargetMax))
		{
			const float Delta = TargetMax - OldMax;
			HealthComponent->SetMaxHealth(TargetMax, false);
			if (Delta > 0.0f && HealthComponent->IsAlive())
			{
				HealthComponent->Heal(Delta);
			}
		}
	}

	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->MaxWalkSpeed = MoveSpeed * FMath::Max(0.5f, Bonuses.MoveSpeedScale);
	}

	if (SkillComponent)
	{
		SkillComponent->ApplyProgressionBonuses(Bonuses);
	}

	if (HudComponent)
	{
		if (USaoHealthHudWidget* HudWidget = HudComponent->GetHealthHudWidget())
		{
			HudWidget->SetPlayerLevel(FMath::Max(1, NewLevel));
		}
	}
}

void AVRPlayerPawn::SaoProgStatus()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (USaoProgressionSubsystem* Prog = GI->GetSubsystem<USaoProgressionSubsystem>())
		{
			UE_LOG(LogSaoVR, Log, TEXT("[SaoProg.Status] %s"), *Prog->GetStatusString());
			return;
		}
	}
	UE_LOG(LogSaoVR, Warning, TEXT("[SaoProg.Status] subsystem missing"));
}

void AVRPlayerPawn::SaoProgGrantSP(int32 Amount)
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (USaoProgressionSubsystem* Prog = GI->GetSubsystem<USaoProgressionSubsystem>())
		{
			Prog->AddSkillPoints(Amount);
			UE_LOG(LogSaoVR, Log, TEXT("[SaoProg.GrantSP] %s"), *Prog->GetStatusString());
		}
	}
}

void AVRPlayerPawn::SaoProgUpgrade(int32 NodeId)
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (USaoProgressionSubsystem* Prog = GI->GetSubsystem<USaoProgressionSubsystem>())
		{
			FString Msg;
			const bool bOk = Prog->TryUpgradeNode(NodeId, &Msg);
			UE_LOG(LogSaoVR, Log, TEXT("[SaoProg.Upgrade] ok=%d node=%d msg=%s | %s"),
				bOk ? 1 : 0, NodeId, *Msg, *Prog->GetStatusString());
		}
	}
}

void AVRPlayerPawn::SaoProgReset()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (USaoProgressionSubsystem* Prog = GI->GetSubsystem<USaoProgressionSubsystem>())
		{
			Prog->ResetProgression();
			UE_LOG(LogSaoVR, Log, TEXT("[SaoProg.Reset] %s"), *Prog->GetStatusString());
		}
	}
}

// --------------------------------------------------------------------- СЂСѓРєРё
void AVRPlayerPawn::SaoHandsPose(float Pitch, float Yaw, float Roll)
{
	if (HandsComponent)
	{
		HandsComponent->SaoHandsPose(Pitch, Yaw, Roll);
	}
}

void AVRPlayerPawn::SaoHandsPoseLeft(float Pitch, float Yaw, float Roll)
{
	if (HandsComponent)
	{
		HandsComponent->SaoHandsPoseLeft(Pitch, Yaw, Roll);
	}
}

void AVRPlayerPawn::SaoHandsPoseRight(float Pitch, float Yaw, float Roll)
{
	if (HandsComponent)
	{
		HandsComponent->SaoHandsPoseRight(Pitch, Yaw, Roll);
	}
}

void AVRPlayerPawn::SaoHandsCurl(float Grip, float Trigger)
{
	if (HandsComponent)
	{
		HandsComponent->SaoHandsCurl(Grip, Trigger);
	}
}

void AVRPlayerPawn::SaoHandsStatus()
{
	if (HandsComponent)
	{
		HandsComponent->SaoHandsStatus();
	}
}

void AVRPlayerPawn::SaoHandsSelfTest()
{
	if (HandsComponent)
	{
		HandsComponent->SaoHandsSelfTest();
	}
}

// -------------------------------------------------------------------- СЌС„С„РµРєС‚С‹
void AVRPlayerPawn::EnsureWindEffect()
{
	if (!VRCamera)
	{
		return;
	}

	if (!WindEffect)
	{
		// РЎС‚СЂР°С…РѕРІРѕС‡РЅС‹Р№ РїСѓС‚СЊ (Live Coding / СЃС‚Р°СЂС‹Р№ CDO): СЃРѕР·РґР°С‘Рј РєРѕРјРїРѕРЅРµРЅС‚ РЅР° С…РѕРґСѓ.
		WindEffect = NewObject<USaoWindEffectComponent>(this, TEXT("WindEffect"));
		if (!WindEffect)
		{
			return;
		}
		WindEffect->SetupAttachment(VRCamera);
		WindEffect->RegisterComponent();
		AddInstanceComponent(WindEffect);
	}
	else if (WindEffect->GetAttachParent() != VRCamera)
	{
		// РљРѕРјРїРѕРЅРµРЅС‚ СѓР¶Рµ Р·Р°СЂРµРіРёСЃС‚СЂРёСЂРѕРІР°РЅ вЂ” SetupAttachment Р·РґРµСЃСЊ РЅРµР»СЊР·СЏ.
		WindEffect->AttachToComponent(VRCamera, FAttachmentTransformRules::KeepRelativeTransform);
	}

	WindEffect->SetRelativeLocation(FVector::ZeroVector);
	WindEffect->SetRelativeRotation(FRotator::ZeroRotator);
	WindEffect->SetComponentTickEnabled(true);

	UE_LOG(LogSaoVR, Log, TEXT("effects: wind attached to VRCamera (streaks=%d, shake-free: only particles)"),
		WindEffect->MaxStreaks);
}

void AVRPlayerPawn::UpdateWindEffect()
{
	if (!WindEffect)
	{
		return;
	}

	// GetVelocity().Size() вЂ” С„Р°РєС‚РёС‡РµСЃРєРѕРµ РґРІРёР¶РµРЅРёРµ РєР°РїСЃСѓР»С‹ (CharacterMovement РІРєР»СЋС‡Р°СЏ
	// root motion РІС‹РїР°РґР°), Р° РЅРµ РЅР°РјРµСЂРµРЅРёРµ РёРіСЂРѕРєР°: СЃС‚РѕСЏ РЅР° РјРµСЃС‚Рµ СЃ РѕС‚РєР»РѕРЅС‘РЅРЅС‹Рј СЃС‚РёРєРѕРј
	// (СѓРїС‘С‚СЃСЏ РІ СЃС‚РµРЅСѓ) РІРµС‚СЂР° Р±С‹С‚СЊ РЅРµ РґРѕР»Р¶РЅРѕ.
	const float SpeedCmPerSecond = IsPlayerDead() ? 0.0f : static_cast<float>(GetVelocity().Size());
	WindEffect->UpdateWindFromSpeed(SpeedCmPerSecond);
}

void AVRPlayerPawn::UpdateFootstepAudio(float DeltaSeconds)
{
	if (!IsLocalViewerPawn() || IsPlayerDead())
	{
		StepDistanceAccumCm = 0.0f;
		return;
	}

	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp || MoveComp->IsFalling())
	{
		return;
	}

	const float Speed = static_cast<float>(GetVelocity().Size2D());
	if (Speed < 40.0f)
	{
		StepDistanceAccumCm = 0.0f;
		return;
	}

	// Путь, а не время: на медленном шаге звук не частит, на бегу шаг длиннее.
	StepDistanceAccumCm += Speed * DeltaSeconds;
	const float Stride = FMath::Lerp(StepStrideCm, StepStrideCm * 1.25f,
		FMath::Clamp((Speed - 150.0f) / 450.0f, 0.0f, 1.0f));
	if (StepDistanceAccumCm < Stride)
	{
		return;
	}
	StepDistanceAccumCm -= Stride;

	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		const float Volume = FMath::Clamp(0.55f + Speed / 900.0f * 0.45f, 0.55f, 1.0f);
		Audio->PlaySfx(ESaoSound::StepStone, Volume);
	}
}

void AVRPlayerPawn::UpdateLowHealthFeedback(float DeltaSeconds)
{
	if (!IsLocalViewerPawn() || !HealthComponent)
	{
		return;
	}

	const float MaxHealth = HealthComponent->GetMaxHealth();
	const float Fraction = MaxHealth > 0.0f ? HealthComponent->GetHealth() / MaxHealth : 1.0f;
	const bool bCritical = !IsPlayerDead() && Fraction <= 0.10f;

	// У самого порога — тихо, ближе к нулю — громче: слышно, что дела плохи.
	const float Target = bCritical
		? FMath::Lerp(0.4f, 1.0f, FMath::Clamp((0.10f - Fraction) / 0.10f, 0.0f, 1.0f))
		: 0.0f;
	LowHealthVignetteAlpha = FMath::FInterpTo(LowHealthVignetteAlpha, Target, DeltaSeconds, 3.0f);

	if (PostProcessComponent)
	{
		PostProcessComponent->SetLowHealthVignette(LowHealthVignetteAlpha);
	}

	if (LowHealthVignetteAlpha > 0.02f)
	{
		if (!HeartbeatAudio)
		{
			USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this);
			USoundBase* Beat = Audio ? Audio->GetSoundAsset(ESaoSound::Heartbeat) : nullptr;
			if (!Beat)
			{
				return;
			}
			HeartbeatAudio = NewObject<UAudioComponent>(this, TEXT("SaoHeartbeatAudio"));
			HeartbeatAudio->SetupAttachment(RootComponent);
			HeartbeatAudio->bAutoActivate = false;
			HeartbeatAudio->bAutoDestroy = false;
			HeartbeatAudio->bAllowSpatialization = false;
			HeartbeatAudio->bIsUISound = true;
			HeartbeatAudio->SetSound(Beat);
			HeartbeatAudio->RegisterComponent();
		}
		if (!HeartbeatAudio->IsPlaying())
		{
			HeartbeatAudio->Play();
		}
		HeartbeatAudio->SetVolumeMultiplier(LowHealthVignetteAlpha * 0.9f);
	}
	else if (HeartbeatAudio && HeartbeatAudio->IsPlaying())
	{
		HeartbeatAudio->FadeOut(0.35f, 0.0f);
	}
}

void AVRPlayerPawn::HandlePlayerDamaged(float DamageAmount, AActor* DamageCauser, AController* InstigatorController)
{
	if (DamageAmount <= 0.0f || !IsLocalViewerPawn())
	{
		return;
	}
	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfx(ESaoSound::PlayerHurt, FMath::Clamp(0.55f + DamageAmount / 40.0f, 0.55f, 1.0f));
	}
}

void AVRPlayerPawn::HandlePlayerHealed(float HealAmount, float NewHealth)
{
	if (HealAmount <= 0.0f || !IsLocalViewerPawn())
	{
		return;
	}
	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfx(ESaoSound::Heal, 0.85f, 0.03f);
	}
}

void AVRPlayerPawn::CapturePoseForNetwork()
{
	// Р РёРіР° РЅРµС‚ (CDO, РїР»РѕСЃРєР°СЏ СЃР±РѕСЂРєР° Р±РµР· РєРѕРЅС‚СЂРѕР»Р»РµСЂРѕРІ) вЂ” СЃРЅРёРјР°С‚СЊ РЅРµС‡РµРіРѕ, РїРѕР·Сѓ РЅРµ РІС‹РґСѓРјС‹РІР°РµРј.
	if (!PoseComponent || !VRCamera || !LeftController || !RightController)
	{
		return;
	}

	// РћСЃРё: РєСѓСЂРѕРє Р±РµСЂС‘Рј Сѓ РєРёСЃС‚РµР№ вЂ” С‚Р°Рј С…СЂР°РЅРёС‚СЃСЏ СЃС‹СЂРѕРµ Р·РЅР°С‡РµРЅРёРµ, РѕРЅРѕ Р¶Рµ Рё СЃ РјРµС‡РѕРј РІ СЂСѓРєРµ.
	// Р“СЂРёРїР° РЅР°СЂСѓР¶Сѓ РЅРµС‚: USaoVRHandsComponent РѕС‚РґР°С‘С‚ С‚РѕР»СЊРєРѕ GetIndexTriggerAlpha,
	// РїРѕСЌС‚РѕРјСѓ РІ СЃРЅРёРјРѕРє СѓС…РѕРґРёС‚ 0.0f, Р° РЅРµ РїСЂРёРґСѓРјР°РЅРЅР°СЏ РѕСЃСЊ.
	const float LeftTrigger = HandsComponent
		? HandsComponent->GetIndexTriggerAlpha(EControllerHand::Left) : 0.0f;
	const float RightTrigger = HandsComponent
		? HandsComponent->GetIndexTriggerAlpha(EControllerHand::Right) : 0.0f;

	// РўСЂР°РЅСЃС„РѕСЂРјС‹ С‡РёС‚Р°РµРј СЂРѕРІРЅРѕ С‚Р°Рє Р¶Рµ, РєР°Рє РѕСЂСѓР¶РёРµ Рё РєРёСЃС‚Рё: РјРёСЂРѕРІРѕР№ С‚СЂР°РЅСЃС„РѕСЂРј
	// MotionController-РєРѕРјРїРѕРЅРµРЅС‚Р°. РљРѕРїРёР№ Рё Р°Р»Р»РѕРєР°С†РёР№ РІ РєР°РґСЂРµ РЅРµС‚.
	PoseComponent->CaptureFromRig(
		VRCamera->GetComponentLocation(), VRCamera->GetComponentRotation(),
		LeftController->GetComponentLocation(), LeftController->GetComponentRotation(),
		RightController->GetComponentLocation(), RightController->GetComponentRotation(),
		0.0f, LeftTrigger, 0.0f, RightTrigger);
}

void AVRPlayerPawn::HandleDebugHealthKey(FKey Key)
{
	if (Key == EKeys::Z)
	{
		SaoHpSet(100.0f);
	}
	else if (Key == EKeys::X)
	{
		SaoHpSet(35.0f);
	}
	else if (Key == EKeys::C)
	{
		SaoHpSet(10.0f);
	}
}

// ------------------------------------------------------------------------ РІРІРѕРґ
void AVRPlayerPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	// Р’СЃСЏ СЂР°СЃРєР»Р°РґРєР° VR Р¶РёРІС‘С‚ РІ РѕС‚РґРµР»СЊРЅРѕРј РєРѕРјРїРѕРЅРµРЅС‚Рµ: РѕРЅ СЃРѕР·РґР°С‘С‚ runtime-IMC/IA
	// Рё РїСЂРёРІСЏР·С‹РІР°РµС‚ РґРµР№СЃС‚РІРёСЏ Рє РЅР°С€РµРјСѓ InputComponent.
	if (VRInput)
	{
		VRInput->SetupInput(PlayerInputComponent);
	}

#if !UE_BUILD_SHIPPING
	// QA-РїСѓС‚СЊ РґР»СЏ С†РІРµС‚РѕРІ HUD: Z = 100%, X = 35%, C = 10%.
	for (const FKey& Key : { EKeys::Z, EKeys::X, EKeys::C })
	{
		PlayerInputComponent->BindKey(Key, IE_Pressed, this, &AVRPlayerPawn::HandleDebugHealthKey);
	}
#endif
}

void AVRPlayerPawn::HandleJumpKey()
{
	// ACharacter::Jump() СЃР°Рј РїСЂРѕРІРµСЂСЏРµС‚ CanJump (РЅР° Р·РµРјР»Рµ, РЅРµ РІ Р·Р°РїСЂРµС‚Рµ), РЅРѕ РЅР°Рј
	// РЅСѓР¶РµРЅ Р»РѕРі: Р±РµР· РЅРµРіРѕ В«РїСЂС‹Р¶РѕРє РЅРµ СЂР°Р±РѕС‚Р°РµС‚В» РЅРµ РѕС‚Р»РёС‡РёС‚СЊ РѕС‚ В«РїСЂС‹Р¶РѕРє РЅРµ РЅР°Р¶Р°Р»СЃСЏВ».
	if (!CanJump())
	{
		UE_LOG(LogSaoVR, Verbose, TEXT("jump: РЅР°Р¶Р°С‚Рѕ, РЅРѕ CanJump()==false (РІ РІРѕР·РґСѓС…Рµ РёР»Рё РїСЂС‹Р¶РѕРє Р·Р°РїСЂРµС‰С‘РЅ)"));
		return;
	}

	Jump();
	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfx(ESaoSound::Jump, 0.75f);
	}
	UE_LOG(LogSaoVR, Log, TEXT("jump: pressed, Z=%.0f, JumpZVelocity=%.0f"),
		GetActorLocation().Z, GetCharacterMovement()->JumpZVelocity);
}

void AVRPlayerPawn::SetPlayerInputEnabled(bool bEnabled)
{
	// Р’РІРѕРґ СЃРЅРёРјР°РµС‚СЃСЏ С‚РѕР»СЊРєРѕ Сѓ СЃРІРѕРµРіРѕ РёРіСЂРѕРєР°: РЅР° СЃРµСЂРІРµСЂРµ GetController() С‡СѓР¶РѕРіРѕ
	// РїР°РІРЅР° вЂ” СЌС‚Рѕ PC СѓРґР°Р»С‘РЅРЅРѕРіРѕ РєР»РёРµРЅС‚Р°, Рё DisableInput С‚Р°Рј РІС‹РєР»СЋС‡РёР» Р±С‹ РІРІРѕРґ
	// Р¶РёРІРѕРјСѓ С‡РµР»РѕРІРµРєСѓ. Р’ standalone IsLocalViewerPawn() РІСЃРµРіРґР° true, РїРѕСЌС‚РѕРјСѓ
	// РїРѕРІРµРґРµРЅРёРµ РѕРґРёРЅРѕС‡РЅРѕР№ РёРіСЂС‹ РЅРµ РјРµРЅСЏРµС‚СЃСЏ.
	if (!IsLocalViewerPawn())
	{
		return;
	}

	APlayerController* PC = Cast<APlayerController>(GetController());

	if (!bEnabled)
	{
		// РЎРјРµСЂС‚СЊ: СЃРЅРёРјР°РµРј РІРІРѕРґ Рё РѕР±РЅСѓР»СЏРµРј РЅР°РєРѕРїР»РµРЅРЅРѕРµ СЃРѕСЃС‚РѕСЏРЅРёРµ. Enhanced Input РїРѕСЃР»Рµ
		// СЃРЅСЏС‚РёСЏ РєРѕРЅС‚РµРєСЃС‚Р° РЅРµ РїСЂРёС€Р»С‘С‚ Completed, РїРѕСЌС‚РѕРјСѓ Р±РµР· СЏРІРЅРѕРіРѕ СЃР±СЂРѕСЃР° РїРµС€РєР°
		// РїРѕСЃР»Рµ РѕР¶РёРІР»РµРЅРёСЏ В«РµС…Р°Р»Р° СЃР°РјР°В».
		if (VRInput)
		{
			VRInput->ResetInputState();
		}
		if (PC)
		{
			DisableInput(PC);
		}
	}
	else if (PC)
	{
		EnableInput(PC);
	}
}

// ------------------------------------------------------------------------ Tick
void AVRPlayerPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Р’РІРѕРґ Рё Р»РѕРєРѕРјРѕС†РёСЏ вЂ” РґРµР»Рѕ РІР»Р°РґРµР»СЊС†Р° РїРµС€РєРё: РѕСЃРё С‡РёС‚Р°СЋС‚СЃСЏ РёР· Р»РѕРєР°Р»СЊРЅРѕРіРѕ
	// Enhanced Input, Р° AddMovementInput/РїРѕРІРѕСЂРѕС‚ РґРѕР»Р¶РЅС‹ РїСЂРёРјРµРЅСЏС‚СЊ С‚Р°Рј, РіРґРµ РІРІРѕРґ
	// РґРµР№СЃС‚РІРёС‚РµР»СЊРЅРѕ РµСЃС‚СЊ. РЎРµСЂРІРµСЂРЅРѕР№ РєРѕРїРёРё С‡СѓР¶РѕРіРѕ РїР°РІРЅР° СЌС‚Рѕ РЅРµ РЅСѓР¶РЅРѕ: РµС‘ РґРІРёРіР°РµС‚
	// CharacterMovement РїРѕ ServerMove РІР»Р°РґРµР»СЊС†Р°, Р° CMC С‚РёРєР°РµС‚ СЃР°Рј, РІРЅРµ СЌС‚РѕРіРѕ Tick.
	// РџРѕСЌС‚РѕРјСѓ РіРµР№С‚ РїРѕ СЃРµРєС†РёСЏРј, Р° РЅРµ РѕР±С‰РёР№ early-return: СЃРµРєС†РёСЏ РѕСЃС‚Р°С‘С‚СЃСЏ РЅР° РІРёРґСѓ,
	// Рё РїРѕРєР°РґСЂРѕРІР°СЏ СЂР°Р±РѕС‚Р°, РєРѕС‚РѕСЂР°СЏ СЃРµСЂРІРµСЂСѓ РІСЃС‘-С‚Р°РєРё РїРѕРЅР°РґРѕР±РёС‚СЃСЏ, РЅРµ Р±СѓРґРµС‚ РјРѕР»С‡Р°
	// РїСЂРѕРіР»РѕС‡РµРЅР° СЃР»РµРґСѓСЋС‰РёРј, РєС‚Рѕ РґРѕРїРёС€РµС‚ РєРѕРґ РІ РєРѕРЅРµС† Tick.
	if (IsLocalViewerPawn())
	{
		const float ForwardInput = VRInput ? VRInput->GetForwardInput() : 0.0f;
		const float RightInput = VRInput ? VRInput->GetRightInput() : 0.0f;
		const float TurnInput = VRInput ? VRInput->GetTurnInput() : 0.0f;

		const bool bHasMoveInput = !FMath::IsNearlyZero(ForwardInput) || !FMath::IsNearlyZero(RightInput);
		const bool bHasTurnInput = !FMath::IsNearlyZero(TurnInput);

		// Р‘РµРі вЂ” РІ РїР»РѕСЃРєРѕСЃС‚Рё РІР·РіР»СЏРґР° HMD (Р±РµР· РЅР°РєР»РѕРЅР° РІРІРµСЂС…/РІРЅРёР·).
		if (bHasMoveInput)
		{
			const float ViewYaw = VRCamera ? VRCamera->GetComponentRotation().Yaw : GetActorRotation().Yaw;
			const FRotator ViewRotation(0.0f, ViewYaw, 0.0f);
			const FVector ForwardDir = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::X);
			const FVector RightDir = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Y);

			// Р”РёР°РіРѕРЅР°Р»СЊ РЅРµ РґРѕР»Р¶РЅР° Р±С‹С‚СЊ Р±С‹СЃС‚СЂРµРµ РїСЂСЏРјРѕР№: 2D-РІРµРєС‚РѕСЂ СЃС‚РёРєР° РЅРѕСЂРјРёСЂСѓРµРј РїРѕ РјРѕРґСѓР»СЋ.
			FVector2D MoveAxis(ForwardInput, RightInput);
			if (MoveAxis.SizeSquared() > 1.0f)
			{
				MoveAxis.Normalize();
			}

			AddMovementInput(ForwardDir, MoveAxis.X);
			AddMovementInput(RightDir, MoveAxis.Y);
		}

		// РџР»Р°РІРЅС‹Р№ РїРѕРІРѕСЂРѕС‚: СѓРіРѕР» = РѕС‚РєР»РѕРЅРµРЅРёРµ СЃС‚РёРєР° * СЃРєРѕСЂРѕСЃС‚СЊ * СЂРµР°Р»СЊРЅС‹Р№ dt.
		// Р Р°РЅСЊС€Рµ РїРѕРІРѕСЂРѕС‚ РєСЂСѓС‚РёР»СЃСЏ РїСЂСЏРјРѕ РІ РѕР±СЂР°Р±РѕС‚С‡РёРєРµ РІРІРѕРґР° вЂ” С‚РµРїРµСЂСЊ РѕРЅ РІ РѕР±С‹С‡РЅРѕРј
		// С‚РёРєРµ РїРµС€РєРё, РїРѕСЌС‚РѕРјСѓ РЅРµ Р·Р°РІРёСЃРёС‚ РѕС‚ С‚РѕРіРѕ, СЃРєРѕР»СЊРєРѕ СЂР°Р· РїСЂРёС€Р»Рѕ СЃРѕР±С‹С‚РёРµ РѕСЃРё.
		if (bHasTurnInput)
		{
			// Крутим риг вокруг головы игрока, а не вокруг начала play-space.
			// Поза HMD задаётся относительно VROrigin (UCameraComponent::HandleXRCamera
			// делает SetRelativeTransform от трекинга), поэтому один поворот актора
			// описывал голову по дуге радиуса «центр play-space → игрок»: человек
			// уезжал по комнате вместо поворота на месте. Компенсируем сдвиг головы
			// по XY; Z не трогаем — пол и гравитацию держит CharacterMovement.
			const FVector HeadBefore = VRCamera ? VRCamera->GetComponentLocation() : GetActorLocation();

			AddActorWorldRotation(FRotator(0.0f, TurnInput * TurnRateDegPerSec * DeltaSeconds, 0.0f));

			if (VRCamera)
			{
				FVector Correction = HeadBefore - VRCamera->GetComponentLocation();
				Correction.Z = 0.0f;
				if (!Correction.IsNearlyZero())
				{
					// sweep: корректировка не должна протаскивать капсулу сквозь стену.
					AddActorWorldOffset(Correction, /*bSweep=*/true, nullptr, ETeleportType::TeleportPhysics);
				}
			}
		}

		// Р”РёР°РіРЅРѕСЃС‚РёРєР° Р»РѕРєРѕРјРѕС†РёРё: СЂР°Р· РІ СЃРµРєСѓРЅРґСѓ РІРёРґРЅРѕ, СЂРµР°Р»СЊРЅРѕ Р»Рё РїРµС€РєР° РµРґРµС‚ Рё РєСЂСѓС‚РёС‚СЃСЏ.
		// Р§РµСЂРµР· SAO_LOG, Р° РЅРµ UE_LOG: СЃС‚СЂРѕРєР° РїСЂРѕС…РѕРґРёС‚ Р±СЋРґР¶РµС‚ РёРіСЂРѕРІРѕРіРѕ РєРѕРЅС‚СѓСЂР° (Р±Р°Р№С‚/СЃ,
		// СЃРѕРѕР±С‰/СЃ, СЃС…Р»РѕРїС‹РІР°РЅРёРµ РґСѓР±Р»РµР№) вЂ” РґРёР°РіРЅРѕСЃС‚РёРєР° РЅРµ РјРѕР¶РµС‚ СЂР°Р·РґСѓС‚СЊ Р»РѕРі.
		if (bHasMoveInput || bHasTurnInput)
		{
			LocomotionLogAccumulator += DeltaSeconds;
			if (LocomotionLogAccumulator >= 1.0f)
			{
				LocomotionLogAccumulator = 0.0f;
				const FVector Loc = GetActorLocation();
				SAO_LOG(LogSaoVR, Log,
					TEXT("locomotion: loc=(%.0f %.0f %.0f) yaw=%.0f moveF=%.2f moveR=%.2f turn=%.2f"),
					Loc.X, Loc.Y, Loc.Z, GetActorRotation().Yaw, ForwardInput, RightInput, TurnInput);
			}
		}
		else
		{
			LocomotionLogAccumulator = 0.0f;
		}

		// Р”РёР°РіРЅРѕСЃС‚РёРєР° РїСЂС‹Р¶РєР°: РїРµС‡Р°С‚СЊ В«РѕС‚РѕСЂРІР°Р»СЃСЏ/РїСЂРёР·РµРјР»РёР»СЃСЏВ» Рё РІС‹СЃРѕС‚С‹ РІ РІРѕР·РґСѓС…Рµ.
		// Р‘Р»РѕРє РІРЅСѓС‚СЂРё РіРµР№С‚Р°: РѕРЅ С‚РѕР»СЊРєРѕ С‡РёС‚Р°РµС‚ CharacterMovement Рё РїРёС€РµС‚ Р»РѕРі, Р° РЅР°
		// СЃРµСЂРІРµСЂРЅРѕР№ РєРѕРїРёРё С‡СѓР¶РѕРіРѕ РїР°РІРЅР° CMC С‚РёРєР°РµС‚ СЃР°Рј вЂ” РґРѕРєР°Р·Р°С‚РµР»СЊСЃС‚РІРѕ В«РїРµС€РєР°
		// РїР°РґР°РµС‚В» СЃРµСЂРІРµСЂСѓ РЅРµ РЅСѓР¶РЅРѕ, РµРіРѕ РґР°С‘С‚ РєР»РёРµРЅС‚ РІР»Р°РґРµР»СЊС†Р°.
		{
			const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
			const bool bAirborne = MoveComp && MoveComp->IsFalling();

			if (bAirborne != bWasAirborneLogged)
			{
				bWasAirborneLogged = bAirborne;
				SAO_LOG(LogSaoVR, Log, TEXT("jump: %s Z=%.0f"), bAirborne ? TEXT("airborne") : TEXT("landed"),
					GetActorLocation().Z);

				// Приземление слышно тем сильнее, чем быстрее игрок падал.
				if (!bAirborne)
				{
					if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
					{
						const float Strength = FMath::Clamp(0.45f + LastFallSpeedCmS / 700.0f * 0.55f,
							0.45f, 1.0f);
						Audio->PlaySfx(ESaoSound::Land, Strength);
					}
					LastFallSpeedCmS = 0.0f;
				}
			}

			if (bAirborne)
			{
				// Р Р°РЅСЊС€Рµ Р·РґРµСЃСЊ Р±С‹Р» СЃРІРѕР№ Р°РєРєСѓРјСѓР»СЏС‚РѕСЂ РЅР° 0.2 СЃ; SAO_LOG_THROTTLED РґРµР»Р°РµС‚ С‚Рѕ Р¶Рµ,
				// РЅРѕ РІРґРѕР±Р°РІРѕРє РїСЂРѕС…РѕРґРёС‚ С‡РµСЂРµР· Р±СЋРґР¶РµС‚ РёРіСЂРѕРІРѕРіРѕ РєРѕРЅС‚СѓСЂР°.
				SAO_LOG_THROTTLED(LogSaoVR, Log, 0.2, TEXT("jump: air Z=%.0f vz=%.0f"),
					GetActorLocation().Z, MoveComp->Velocity.Z);
				LastFallSpeedCmS = FMath::Max(LastFallSpeedCmS, FMath::Abs(MoveComp->Velocity.Z));
			}

			// Шаги считаются по фактическому пути, а не по таймеру: на месте и в
			// воздухе аккумулятор молчит, на бегу шаг растягивается.
			UpdateFootstepAudio(DeltaSeconds);
			UpdateLowHealthFeedback(DeltaSeconds);
		}
	}

	// РџРѕРєР°РґСЂРѕРІР°СЏ РїСЂРµР·РµРЅС‚Р°С†РёСЏ В«СЃРІРѕРµРіРѕВ» РІРёРґР°: РјРµРЅСЋ, РєРёСЃС‚Рё, РєРѕРЅС‡РёРєРё РїР°Р»СЊС†РµРІ, HUD Рё
	// РІРµС‚РµСЂ. Р’СЃС‘ СЌС‚Рѕ С‡РёС‚Р°РµС‚ Р»РѕРєР°Р»СЊРЅС‹Р№ С‚СЂРµРєРёРЅРі/РєР°РјРµСЂСѓ Рё РЅРёС‡РµРіРѕ РЅРµ РїРёС€РµС‚ РІ РјРёСЂ,
	// С‡С‚Рѕ РїРѕРЅР°РґРѕР±РёР»РѕСЃСЊ Р±С‹ СЃРµСЂРІРµСЂРЅРѕР№ РєРѕРїРёРё С‡СѓР¶РѕРіРѕ РїР°РІРЅР°. HUD РґРѕРїРѕР»РЅРёС‚РµР»СЊРЅРѕ
	// РїСЂРѕРІРµСЂСЏРµС‚ IsLocallyControlled() Сѓ СЃРµР±СЏ РІРЅСѓС‚СЂРё вЂ” РіРµР№С‚ Р·РґРµСЃСЊ Р»РёС€СЊ СЌРєРѕРЅРѕРјРёС‚ РєР°РґСЂ.
	if (IsLocalViewerPawn())
	{
		// РњРµРЅСЋ: РєР°Р¶РґС‹Р№ РєР°РґСЂ РѕС‚РґР°С‘Рј, РіРґРµ РіР»Р°Р·Р° (Р·Р°РєСЂС‹С‚РёРµ В«РѕС‚РѕС€С‘Р» РЅР° 0.5 РјВ») вЂ” Р”Рћ РєРёСЃС‚РµР№,
		// С‡С‚РѕР±С‹ СѓРїРѕСЂ РїР°Р»СЊС†Р° РІ РїР°РЅРµР»СЊ СЃС‡РёС‚Р°Р»СЃСЏ РїРѕ СЃРІРµР¶РµР№ РїРѕР·Рµ РїР°РЅРµР»Рё.
		// РќРёРєР°РєРёС… Р»СѓС‡РµР№/Р»Р°Р·РµСЂР° вЂ” С‚РѕР»СЊРєРѕ РїР°Р»РµС† РїРѕ РєРЅРѕРїРєРµ.
		if (MenuComponent)
		{
			MenuComponent->TickMenu(DeltaSeconds);
		}

		// РљРёСЃС‚Рё: РІРёРґРёРјРѕСЃС‚СЊ, РїРѕР·Р° AnimBP, РїСЂРѕС†РµРґСѓСЂРЅС‹Р№ РіСЂРёРї, СѓРїРѕСЂ РІ РїР°РЅРµР»СЊ РјРµРЅСЋ.
		if (HandsComponent)
		{
			HandsComponent->TickHands(DeltaSeconds);
		}

		// РљРѕРЅС‡РёРєРё РїР°Р»СЊС†РµРІ РґР»СЏ РЎР•РќРЎРћР РќРћР“Рћ РЅР°Р¶Р°С‚РёСЏ вЂ” СѓР¶Рµ РїРѕ РѕР±РЅРѕРІР»С‘РЅРЅС‹Рј РєРёСЃС‚СЏРј.
		if (MenuComponent)
		{
			MenuComponent->UpdateFingertips();
		}

		// HUD РёРґС‘С‚ РїРѕСЃР»РµРґРЅРёРј: РїРѕРІРѕСЂРѕС‚ СЃС‚РёРєРѕРј СѓР¶Рµ РїСЂРёРјРµРЅС‘РЅ, РїРѕР·Р° С€Р»РµРјР° вЂ” СЃР°РјР°СЏ СЃРІРµР¶Р°СЏ.
		if (HudComponent)
		{
			HudComponent->TickHud(DeltaSeconds);
		}

		// Р’РµС‚РµСЂ РІ Р»РёС†Рѕ: С†РµР»СЊ СЃС‡РёС‚Р°РµС‚СЃСЏ РїРѕ Р¤РђРљРўРР§Р•РЎРљРћР™ СЃРєРѕСЂРѕСЃС‚Рё РїРµС€РєРё, Р° РЅРµ РїРѕ РІРІРѕРґСѓ вЂ”
		// РїСЂРё РІС‹РїР°РґРµ root motion РґР°С‘С‚ 1200+ СЃРј/СЃ (РёРЅС‚РµРЅСЃРёРІРЅРѕСЃС‚СЊ 1.0), РЅР° С…РѕРґСЊР±Рµ 600
		// (0.35..0.6), РІ РїРѕРєРѕРµ 0. РЎРјРµСЂС‚СЊ РіР»СѓС€РёС‚ РІРµС‚РµСЂ (bPlayerDead).
		UpdateWindEffect();
	}

	// РЎРµС‚РµРІР°СЏ РїРѕР·Р° СЂРёРіР° (Sao.Net.PoseSend). РџРѕ СѓРјРѕР»С‡Р°РЅРёСЋ РІС‹РєР»СЋС‡РµРЅРѕ: РїСЂРё cvar = 0
	// СЌС‚Рѕ РѕРґРЅР° РїСЂРѕРІРµСЂРєР° int Р·Р° РєР°РґСЂ, РѕСЃС‚Р°Р»СЊРЅРѕРµ РЅРµ РІС‹РїРѕР»РЅСЏРµС‚СЃСЏ РІРѕРІСЃРµ. РЎРЅРёРјРѕРє РёРґС‘С‚
	// РїРѕСЃР»РµРґРЅРёРј: РєРёСЃС‚Рё, РјРµРЅСЋ Рё HUD СѓР¶Рµ РѕР±РЅРѕРІР»РµРЅС‹, РїРѕР·Р° вЂ” СЃР°РјР°СЏ СЃРІРµР¶Р°СЏ.
	if (IsPoseSendEnabled() && PoseComponent && IsLocalViewerPawn())
	{
		CapturePoseForNetwork();
	}
}
// ===========================================================================
//  РњРѕРґСѓР»СЊРЅС‹Р№ Р°РІР°С‚Р°СЂ Рё Р·РµСЂРєР°Р»Рѕ: РѕС‚Р»Р°РґРѕС‡РЅС‹Р№ С„Р°СЃР°Рґ Рё Р°РІС‚РѕСЃРїР°РІРЅ Р·РµСЂРєР°Р»Р°
// ===========================================================================

void AVRPlayerPawn::SaoAvatarStatus()
{
	if (!AvatarComponent)
	{
		UE_LOG(LogSaoVR, Warning, TEXT("[SaoAvatar] РєРѕРјРїРѕРЅРµРЅС‚ Р°РІР°С‚Р°СЂР° РѕС‚СЃСѓС‚СЃС‚РІСѓРµС‚"));
		return;
	}

	UE_LOG(LogSaoVR, Log, TEXT("[SaoAvatar] %s"), *AvatarComponent->GetStatusString());
}

void AVRPlayerPawn::SaoMirrorStatus()
{
	ASaoMirrorActor* Mirror = MirrorActor;
	if (!Mirror)
	{
		if (UWorld* World = GetWorld())
		{
			Mirror = Cast<ASaoMirrorActor>(UGameplayStatics::GetActorOfClass(World, ASaoMirrorActor::StaticClass()));
		}
	}

	if (!Mirror)
	{
		UE_LOG(LogSaoVR, Warning, TEXT("[SaoMirror] Р·РµСЂРєР°Р»Р° РІ РјРёСЂРµ РЅРµС‚ (SaoMirrorSpawn)"));
		return;
	}

	UE_LOG(LogSaoVR, Log, TEXT("[SaoMirror] %s"), *Mirror->GetStatusString());
}

void AVRPlayerPawn::SaoMirrorSpawn()
{
	// РћС‚Р»Р°РґРѕС‡РЅС‹Р№ РїСѓС‚СЊ: РїРµСЂРµСЃРѕР·РґР°С‚СЊ Р·РµСЂРєР°Р»Рѕ С‚Р°Рј, РіРґРµ СЃРµР№С‡Р°СЃ СЃС‚РѕСЏС‚ РіР»Р°Р·Р° РёРіСЂРѕРєР°.
	if (MirrorActor)
	{
		MirrorActor->Destroy();
		MirrorActor = nullptr;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector EyeLocation = GetVREyeTransform().GetLocation();
	const FVector Forward = GetVREyeTransform().GetRotation().GetForwardVector();
	FVector Location = EyeLocation + Forward * 220.0f;
	Location.Z = GetActorLocation().Z;

	// Р—РµСЂРєР°Р»Рѕ СЃРјРѕС‚СЂРёС‚ РЅР° РёРіСЂРѕРєР°: forward = РѕС‚ Р·РµСЂРєР°Р»Р° Рє РіР»Р°Р·Р°Рј.
	const FVector ToPlayer = (EyeLocation - Location).GetSafeNormal();
	const FRotator Rotation = ToPlayer.Rotation();

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	MirrorActor = World->SpawnActor<ASaoMirrorActor>(ASaoMirrorActor::StaticClass(), Location, Rotation, Params);
	UE_LOG(LogSaoVR, Log, TEXT("[SaoMirror] spawned at %s yaw %.1f"),
		*Location.ToCompactString(), Rotation.Yaw);
}

void AVRPlayerPawn::EnsureMirrorActor()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	bool bAutoSpawn = true;
	if (GConfig != nullptr)
	{
		GConfig->GetBool(TEXT("SaoVR.Mirror"), TEXT("bAutoSpawn"), bAutoSpawn, GGameIni);
	}

	// Р’ СѓСЂРѕРІРЅРµ РјРѕР¶РµС‚ Р±С‹С‚СЊ СѓР¶Рµ СЂР°СЃСЃС‚Р°РІР»РµРЅРЅРѕРµ Р·РµСЂРєР°Р»Рѕ вЂ” С‚РѕРіРґР° РЅРёС‡РµРіРѕ РЅРµ СЃРѕР·РґР°С‘Рј.
	if (ASaoMirrorActor* Existing = Cast<ASaoMirrorActor>(
		UGameplayStatics::GetActorOfClass(World, ASaoMirrorActor::StaticClass())))
	{
		MirrorActor = Existing;
		return;
	}

	if (!bAutoSpawn)
	{
		return;
	}

	// РЎС‚Р°РІРёРј Р·РµСЂРєР°Р»Рѕ РІ 2.5 Рј РїРµСЂРµРґ Р»РёС†РѕРј СЃРїР°РІРЅР° Рё СЂР°Р·РІРѕСЂР°С‡РёРІР°РµРј Рє РёРіСЂРѕРєСѓ.
	FVector SpawnLocation = GetActorLocation();
	FRotator SpawnRotation = GetActorRotation();
	FVector Forward = SpawnRotation.Vector();

	if (const AActor* Start = UGameplayStatics::GetActorOfClass(World, APlayerStart::StaticClass()))
	{
		SpawnLocation = Start->GetActorLocation();
		SpawnRotation = Start->GetActorRotation();
		Forward = SpawnRotation.Vector();
	}

	const FVector MirrorLocation = SpawnLocation + Forward * 250.0f;
	const FRotator MirrorRotation = (-Forward).Rotation();

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	MirrorActor = World->SpawnActor<ASaoMirrorActor>(
		ASaoMirrorActor::StaticClass(), MirrorLocation, MirrorRotation, Params);

	UE_LOG(LogSaoVR, Log, TEXT("[SaoMirror] auto-spawn at %s yaw %.1f"),
		*MirrorLocation.ToCompactString(), MirrorRotation.Yaw);
}
