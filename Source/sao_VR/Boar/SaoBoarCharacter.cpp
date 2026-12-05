// Copyright Epic Games, Inc. All Rights Reserved.

#include "Boar/SaoBoarCharacter.h"

#include "Animation/AnimSequence.h"
#include "Audio/SaoAudioSubsystem.h"
#include "Boar/SaoBoarAIController.h"
#include "CollisionQueryParams.h"
#include "Combat/SaoDamage.h"
#include "Combat/SaoMobDeathComponent.h"
#include "Combat/SaoSparkBurst.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Health/HealthComponent.h"
#include "Hostility/SaoHostilityComponent.h"
#include "Hostility/SaoHostilityMarkerComponent.h"
#include "HUD/SaoKillResultComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoWeaponActor.h"
#include "Targets/SaoHealthBeltComponent.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY(LogSaoBoar);

namespace
{
	/** Путь меша кабана: те же координаты, что у Tools/assetgen/import_boar.py. */
	const TCHAR* const BoarMeshPath = TEXT("/Game/SaoAssets/Boar/SM_SaoBoar.SM_SaoBoar");

	/** Скелетный кабан: 3 LOD, шерсть 2K, кости 32 — из Tools/assetgen/boar_frenzy_custom. */
	const TCHAR* const BoarSkeletalMeshPath = TEXT("/Game/SaoAssets/FrenzyBoar/SK_FrenzyBoar.SK_FrenzyBoar");

	/** Клипы: имена ровно такие, какими их импортирует ue_import_frenzy_boar_anims.py. */
	const TCHAR* const BoarAnimIdlePath = TEXT("/Game/SaoAssets/FrenzyBoar/Anim_Idle.Anim_Idle");
	const TCHAR* const BoarAnimWalkPath = TEXT("/Game/SaoAssets/FrenzyBoar/Anim_Walk.Anim_Walk");
	const TCHAR* const BoarAnimRunPath = TEXT("/Game/SaoAssets/FrenzyBoar/Anim_Run.Anim_Run");
	const TCHAR* const BoarAnimAttackPath = TEXT("/Game/SaoAssets/FrenzyBoar/Anim_Attack.Anim_Attack");

	/** С какой высоты «смотрит» кабан, см над центром капсулы (у кабана глаза низко). */
	constexpr float BoarEyeHeightCm = 22.0f;
}

ASaoBoarCharacter::ASaoBoarCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	// Капсула кабана r=55/hh=70 (требование задачи). Она же — хитбокс для
	// USaoBladeHitComponent: тот меряет покрытие диаметром 2r=110 см и высоту
	// попадания долей от 2*hh=140 см, поэтому зоны ноги/тело/голова получаются
	// сами, без отдельной модели зон на меше.
	GetCapsuleComponent()->InitCapsuleSize(55.0f, 70.0f);

	// Профиль зон кабана: морда начинается примерно с половины роста (140 см),
	// ноги — ниже 30%. Без этого удар по голове кабана считался бы «телом».
	ZoneLegsMaxFraction = 0.30f;
	ZoneHeadMinFraction = 0.55f;

	// Меш кабана (FBX из Tools/assetgen/build_boar.py, морда в +X, низ на z=0).
	// Если ассета нет — намеренно остаётся цилиндр базы: игра не должна
	// зависеть от того, успели ли импортировать FBX.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> BoarMeshFinder(BoarMeshPath);
	if (BoarMeshFinder.Succeeded() && BodyMesh)
	{
		BodyMesh->SetStaticMesh(BoarMeshFinder.Object);
	}
	else
	{
		UE_LOG(LogSaoBoar, Warning,
			TEXT("SM_SaoBoar не найден (%s): остаётся цилиндр-заглушка. Запусти Tools/assetgen/import_boar.py"),
			BoarMeshPath);
	}

	if (BodyMesh)
	{
		// Масштаб базы (0.36/0.36/1.72) подобран под цилиндр; готовому мешу он врёт.
		BodyMesh->SetRelativeScale3D(FVector(BoarMeshScale));
		// Пивот FBX — центр опоры (низ копыт), а капсула в UE отсчитывается от
		// центра тела, поэтому меш опускается на половину высоты капсулы.
		BodyMesh->SetRelativeLocation(
			FVector(0.0f, 0.0f, -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()));
		BodyMesh->SetRelativeRotation(FRotator::ZeroRotator);
		// Тень оставляем: по ней игрок читает дистанцию до кабана в VR.
		BodyMesh->SetCastShadow(true);
	}

	// ------------------------------------------------------------------ скелет
	// Новый компонент, а не смена типа BodyMesh: базовый тип уже сохранённого в
	// карте компонента менять нельзя (Serial size mismatch). Новый сабобжект
	// подхватывают и акторы, размещённые до этой правки.
	SkeletalMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("SkeletalMesh"));
	SkeletalMesh->SetupAttachment(GetCapsuleComponent());
	SkeletalMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SkeletalMesh->SetGenerateOverlapEvents(false);
	SkeletalMesh->SetCastShadow(true);
	// Пивот нашего FBX — центр копыт, как и у старого меша.
	SkeletalMesh->SetRelativeLocation(
		FVector(0.0f, 0.0f, -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()));
	SkeletalMesh->SetRelativeRotation(FRotator::ZeroRotator);
	SkeletalMesh->SetRelativeScale3D(FVector(SkeletalMeshScale));
	SkeletalMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	// Пока меша нет — компонент невидим; BodyMesh тогда работает как заглушка.
	SkeletalMesh->SetVisibility(false);

	// Глаза-угли: два маленьких шара на кости Head. Материал — уже готовый
	// красный unlit M_SaoBoar_Eyes (из импорта Boar/FrenzyBoar), поэтому глаза
	// не зависят от emissive-текстуры туши. Позиции ставятся в BeginPlay.
	{
		static ConstructorHelpers::FObjectFinder<UStaticMesh> EyeSphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		static ConstructorHelpers::FObjectFinder<UMaterialInterface> EyeMaterialFinder(TEXT("/Game/SaoAssets/Boar/M_SaoBoar_Eyes.M_SaoBoar_Eyes"));
		auto CreateEye = [this](const TCHAR* Name)
		{
			UStaticMeshComponent* Eye = CreateDefaultSubobject<UStaticMeshComponent>(Name);
			Eye->SetupAttachment(SkeletalMesh, TEXT("Head"));
			Eye->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Eye->SetGenerateOverlapEvents(false);
			Eye->SetCastShadow(false);
			Eye->SetUsingAbsoluteScale(true);
			Eye->SetWorldScale3D(FVector(0.055f));
			if (EyeSphereFinder.Succeeded())
			{
				Eye->SetStaticMesh(EyeSphereFinder.Object);
			}
			if (EyeMaterialFinder.Succeeded())
			{
				Eye->SetMaterial(0, EyeMaterialFinder.Object);
			}
			Eye->SetVisibility(false);
			return Eye;
		};
		EyeGlowLeft = CreateEye(TEXT("EyeGlowLeft"));
		EyeGlowRight = CreateEye(TEXT("EyeGlowRight"));
	}

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> BoarSkeletalFinder(BoarSkeletalMeshPath);
	if (BoarSkeletalFinder.Succeeded())
	{
		SkeletalMesh->SetSkeletalMeshAsset(BoarSkeletalFinder.Object);
		SkeletalMesh->SetVisibility(true);
		// Прячем процедурный меш уже на шаблоне класса, а не только в BeginPlay:
		// иначе в редакторе и в первом кадре игры две модели стоят друг в друге.
		// Видимость не сериализуется, поэтому сохранённые в карте кабаны тоже
		// подхватят это значение из CDO.
		if (BodyMesh)
		{
			BodyMesh->SetVisibility(false);
		}
	}
	else
	{
		UE_LOG(LogSaoBoar, Warning,
			TEXT("SK_FrenzyBoar не найден (%s): остаётся процедурный статик-меш без анимаций"),
			BoarSkeletalMeshPath);
	}

	// Клипы. Каждый грузится отдельно: если пака нет, остаёмся без анимации, но
	// геймплей (урон, погоня, смерть) не ломается.
	static ConstructorHelpers::FObjectFinder<UAnimSequence> IdleFinder(BoarAnimIdlePath);
	static ConstructorHelpers::FObjectFinder<UAnimSequence> WalkFinder(BoarAnimWalkPath);
	static ConstructorHelpers::FObjectFinder<UAnimSequence> RunFinder(BoarAnimRunPath);
	static ConstructorHelpers::FObjectFinder<UAnimSequence> AttackFinder(BoarAnimAttackPath);
	AnimIdle = IdleFinder.Succeeded() ? IdleFinder.Object : nullptr;
	AnimWalk = WalkFinder.Succeeded() ? WalkFinder.Object : nullptr;
	AnimRun = RunFinder.Succeeded() ? RunFinder.Object : nullptr;
	AnimAttack = AttackFinder.Succeeded() ? AttackFinder.Object : nullptr;

	MobDeathComponent = CreateDefaultSubobject<USaoMobDeathComponent>(TEXT("MobDeathComponent"));

	// Парящий HP-пояс (тот же, что на спарринг-грушах), но с радиусом под длину кабана.
	HealthBelt = CreateDefaultSubobject<USaoHealthBeltComponent>(TEXT("HealthBelt"));
	if (HealthBelt)
	{
		HealthBelt->SetupAttachment(GetCapsuleComponent());
		HealthBelt->SetRelativeLocation(FVector(0.0f, 0.0f, HealthBeltZOffsetCm));
		HealthBelt->BeltRadiusCm = HealthBeltRadiusCm;
		HealthBelt->BeltHeightCm = HealthBeltHeightCm;
	}

	// Авто-владение: APawn хранит AIControllerClass как TSubclassOf<AController>,
	// поэтому свой контроллер без AIModule достаточно — SpawnDefaultController
	// просто спавнит его и делает Possess (Pawn.cpp:384 в 5.8).
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	AIControllerClass = ASaoBoarAIController::StaticClass();
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->MaxWalkSpeed = RunSpeedCmPerSecond;      // 380 см/с (требование)
		Move->bOrientRotationToMovement = false;       // доворот считаем сами, плавно
		Move->bUseControllerDesiredRotation = false;
		Move->BrakingDecelerationWalking = 1800.0f;
		// Без контроллера физика всё равно должна идти: кабан может стоять
		// спящим (culling) и падать на землю после спавна.
		Move->bRunPhysicsWithNoController = true;
	}

	if (HealthComponent)
	{
		HealthComponent->MaxHealth = BoarMaxHealth;   // 150 (требование quizy 2026-12-04)
	}

	if (Hostility)
	{
		// Моб, а не человек: правила цвета у моба свои (мстит обидчику, агро).
		Hostility->Role = ESaoHostilityRole::Mob;
		Hostility->ColorPollInterval = 0.2f;
	}

	if (Marker)
	{
		// Ромб — над кабаном (верх капсулы 140 см, меш 109 см), +40% к прежнему размеру.
		Marker->HeightAboveAnchorCm = 15.0f;
		Marker->MarkerWidthCm = 22.4f;
		Marker->MarkerAspectRatio = 1.5f;
	}

	// Респавн на площади: 8 с (требование задачи). База сама скроет актор,
	// поднимет HP и покажет его снова.
	// Респавном владеет сам кабан (свой таймер в HandleBoarDied): база тоже умеет
	// респавнить, и два владельца давали двойное оживление (нашёл ревьюер, HIGH).
	bAutoRespawn = false;
	RespawnDelaySeconds = RespawnDelayAfterDeath;
}

void ASaoBoarCharacter::PostInitializeComponents()
{
	// Дом нужен контроллеру УЖЕ в OnPossess, а OnPossess вызывается внутри
	// APawn::PostInitializeComponents (SpawnDefaultController). Поэтому точку
	// спавна записываем до Super — иначе мозг построил бы патруль вокруг нуля.
	HomeLocation = GetActorLocation();
	Super::PostInitializeComponents();
}

void ASaoBoarCharacter::BeginPlay()
{
	// База в своём BeginPlay подписывается на OnDeath первой — так она успевает
	// скрыть актор и запустить респавн раньше наших осколков.
	Super::BeginPlay();

	if (BodyMesh)
	{
		// Экземпляр мог переопределить BoarMeshScale — дефолт класса не последняя инстанция.
		BodyMesh->SetRelativeScale3D(FVector(BoarMeshScale));
	}

	// Старый процедурный меш скрываем только если скелетный реально загрузился:
	// иначе кабан остался бы невидимым совсем.
	const bool bHasSkeletal = SkeletalMesh && SkeletalMesh->GetSkeletalMeshAsset();
	if (bHasSkeletal)
	{
		SkeletalMesh->SetRelativeScale3D(FVector(SkeletalMeshScale));
		SkeletalMesh->SetVisibility(true, true);
		if (BodyMesh)
		{
			BodyMesh->SetVisibility(false, true);
		}
		// Первый клип — Idle; дальше Tick переключает по состоянию FSM.
		AnimState = ESaoBoarState::Idle;
		PlayBoarAnim(AnimIdle, true, 1.0f);
		PlaceEyeGlowOnHead();
	}

	if (HealthComponent)
	{
		HealthComponent->SetMaxHealth(BoarMaxHealth, true);
		HealthComponent->OnDeath.AddDynamic(this, &ASaoBoarCharacter::HandleBoarDied);
	}

	if (HealthBelt)
	{
		HealthBelt->SetRelativeLocation(FVector(0.0f, 0.0f, HealthBeltZOffsetCm));
		HealthBelt->BeltRadiusCm = HealthBeltRadiusCm;
		HealthBelt->BeltHeightCm = HealthBeltHeightCm;
		HealthBelt->BindHealthComponent(HealthComponent);
		HealthBelt->RefreshBeltVisual();
		HealthBelt->SetHiddenInGame(false, true);
		HealthBelt->SetVisibility(true, true);
	}

	if (Hostility)
	{
		// Frenzy Boar — агрессор с рождения: красный ромб сразу, без «обидели».
		Hostility->SetMobColor(ESaoHostilityColor::Red);
	}

	UE_LOG(LogSaoBoar, Log,
		TEXT("%s: кабан в %s, HP %.0f, бег %.0f см/с, патруль r=%.0f см, меш %s%s"),
		*GetNameSafe(this), *HomeLocation.ToCompactString(), BoarMaxHealth,
		RunSpeedCmPerSecond, PatrolRadiusCm,
		BodyMesh && BodyMesh->GetStaticMesh() ? *BodyMesh->GetStaticMesh()->GetName() : TEXT("нет"),
		bHasSkeletal ? TEXT(" (скрыт: виден скелетный SK_FrenzyBoar)") : TEXT(""));
}

void ASaoBoarCharacter::PlaceEyeGlowOnHead()
{
	if (!SkeletalMesh || !EyeGlowLeft || !EyeGlowRight)
	{
		return;
	}

	SkeletalMesh->RefreshBoneTransforms();
	const int32 HeadIndex = SkeletalMesh->GetBoneIndex(TEXT("Head"));
	if (HeadIndex == INDEX_NONE)
	{
		return;
	}

	const FTransform HeadXform = SkeletalMesh->GetBoneTransform(HeadIndex, FTransform::Identity);
	if (HeadXform.GetLocation().SizeSquared() < 1.0f)
	{
		return;
	}

	// Точные центры глаз и клыков из FBX Boar/FrenzyBoar (см): морда +X, право +Y, вверх +Z.
	// InverseTransformPosition автоматически учитывает возможный scale=100 у скелета Blender.
	const FVector EyeLeftMesh(65.2f, 12.2f, 66.9f);
	const FVector EyeRightMesh(65.2f, -12.2f, 66.9f);
	EyeGlowLeft->SetRelativeLocation(HeadXform.InverseTransformPosition(EyeLeftMesh));
	EyeGlowRight->SetRelativeLocation(HeadXform.InverseTransformPosition(EyeRightMesh));
	EyeGlowLeft->SetWorldScale3D(FVector(0.055f));
	EyeGlowRight->SetWorldScale3D(FVector(0.055f));

	MuzzleLocalInHead = HeadXform.InverseTransformPosition(FVector(88.0f, 0.0f, 58.0f));
	bHeadCalibrated = true;
}

void ASaoBoarCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WakeTimer);
		World->GetTimerManager().ClearTimer(BoarRespawnTimer);
	}
	if (MobDeathComponent)
	{
		MobDeathComponent->ResetDeath();
	}
	bPendingKillNotification = false;
	LastDeathKiller.Reset();
	LastDeathKillerController.Reset();
	Super::EndPlay(EndPlayReason);
}

void ASaoBoarCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Смерть могла прийти не через делегат (например, актор убит из консоли).
	if (!bDeathHandled && IsDead())
	{
		HandleBoarDied(nullptr, nullptr);
	}

	if (bDeathHandled)
	{
		// Ждём респавна базы: она вернёт HP и покажет актор.
		if (!IsDead())
		{
			HandleBoarRevived();
		}
		return;
	}

	// Entity culling: дальше CullingDistanceCm не тикаем вообще, в том числе
	// мозгом. Просыпаемся по таймеру (UpdateCulling -> SleepBrain -> RecheckAwareness).
	UpdateCulling();
	if (!bBrainAwake)
	{
		return;
	}

	UpdateAttackPose(DeltaSeconds);
	UpdateFacing(DeltaSeconds);
	UpdateAnimation(DeltaSeconds);
	UpdateHoofAudio(DeltaSeconds);

	// Мозг тикает вместе с телом, а не отдельным тиком контроллера: у AController
	// в этом проекте тик не доезжает (проверено: ctrlTick=1, awake=1, но AI Tick
	// не исполнялся — ни ввод, ни смещение не меняли позицию). Тело уже
	// отсечено по дистанции, поэтому это ещё и дешевле.
	if (ASaoBoarAIController* Brain = GetBoarController())
	{
		Brain->TickBrain(DeltaSeconds);
	}
}

float ASaoBoarCharacter::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent,
	AController* EventInstigator, AActor* DamageCauser)
{
	// База уже отправляет урон в UHealthComponent — здесь только реакция.
	const float Applied = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (Applied > 0.0f && !IsDead())
	{
		LastDamageCauser = DamageCauser;
		NotifyDamagedBy(DamageCauser);

		// Визг боли — событие, а не фон: с кулдауном, чтобы серия ударов не сливалась.
		const UWorld* World = GetWorld();
		const double Now = World ? World->GetTimeSeconds() : 0.0;
		if (Now >= NextHurtSoundTime)
		{
			NextHurtSoundTime = Now + 0.7;
			if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
			{
				Audio->PlaySfxAt(ESaoSound::BoarHurt, GetActorLocation(), 1.0f, 0.10f);
			}
		}
	}
	return Applied;
}

bool ASaoBoarCharacter::IsDead() const
{
	return HealthComponent ? HealthComponent->IsDead() : false;
}

AActor* ASaoBoarCharacter::GetPlayerTarget() const
{
	return UGameplayStatics::GetPlayerPawn(this, 0);
}

float ASaoBoarCharacter::GetPlayerDistanceCm() const
{
	const AActor* Player = GetPlayerTarget();
	if (!Player)
	{
		return TNumericLimits<float>::Max();
	}
	return static_cast<float>(FVector::Dist(Player->GetActorLocation(), GetActorLocation()));
}

bool ASaoBoarCharacter::IsPlayerWithin(float RadiusCm) const
{
	return GetPlayerDistanceCm() <= RadiusCm;
}

FVector ASaoBoarCharacter::GetEyeLocation() const
{
	return GetActorLocation() + FVector(0.0f, 0.0f, BoarEyeHeightCm);
}

bool ASaoBoarCharacter::HasLineOfSightToPlayer() const
{
	const UWorld* World = GetWorld();
	const APawn* PlayerPawn = Cast<APawn>(GetPlayerTarget());
	if (!World || !PlayerPawn)
	{
		return false;
	}

	// Трасса от глаз кабана к глазам игрока: стены площади закрывают обзор,
	// сам игрок из трассы исключён (иначе своя же капсула даёт попадание).
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(SaoBoarLineOfSight), false, this);
	Params.AddIgnoredActor(PlayerPawn);

	const bool bBlocked = World->LineTraceSingleByChannel(
		Hit, GetEyeLocation(), PlayerPawn->GetPawnViewLocation(), ECC_Visibility, Params);
	return !bBlocked;
}

void ASaoBoarCharacter::ApplyBite()
{
	if (IsDead())
	{
		return;
	}

	AActor* Player = GetPlayerTarget();
	if (!Player)
	{
		return;
	}

	// Урон идёт в общий UHealthComponent игрока (требование задачи). Именно туда
	// же кладёт урон и AVRPlayerPawn::TakeDamage, так что HUD/эффекты видят одно
	// и то же событие независимо от пути — укус или клинок.
	UHealthComponent* PlayerHealth = Player->FindComponentByClass<UHealthComponent>();
	if (!PlayerHealth || PlayerHealth->IsDead())
	{
		return;
	}

	// Парирование укуса: игрок держит меч перед мордой. Урона нет — только искры,
	// звон стали и разворот кабана на повторную погоню.
	FVector ParryPoint = FVector::ZeroVector;
	if (TryParryBite(Player, ParryPoint))
	{
		if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
		{
			Audio->PlaySfxAt(ESaoSound::ShieldBlock, ParryPoint, 1.0f, 0.05f);
		}
		if (UWorld* World = GetWorld())
		{
			const FVector SparkDir = (Player->GetActorLocation() - GetActorLocation()).GetSafeNormal();
			ASaoSparkBurst::SpawnBurst(World, ParryPoint, SparkDir, 14, 460.0f, 0.35f);
		}
		SetEyeGlowVisible(false);
		UE_LOG(LogSaoBoar, Log,
			TEXT("[playtest] BOAR PARRY %s: укус отбит мечом в (%.1f %.1f %.1f), урон 0"),
			*GetNameSafe(Player), ParryPoint.X, ParryPoint.Y, ParryPoint.Z);
		return;
	}

	const float Applied = SaoDamage::ApplyToComponent(PlayerHealth, AttackDamage, this, GetController());

	// Укус слышно на самом кабане: звук идёт от морды, а не из центра капсулы.
	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfxAt(ESaoSound::BoarBite, GetMuzzleLocation(), 1.0f, 0.08f);
	}
	UE_LOG(LogSaoBoar, Log, TEXT("%s кусает %s: %.0f урона (применено %.1f)"),
		*GetNameSafe(this), *GetNameSafe(Player), AttackDamage, Applied);
}

void ASaoBoarCharacter::SetEyeGlowVisible(bool bVisible)
{
	bEyeGlowVisible = bVisible;
	const bool bShow = bVisible && !IsDead() && SkeletalMesh && SkeletalMesh->IsVisible();
	if (EyeGlowLeft)
	{
		EyeGlowLeft->SetVisibility(bShow, true);
	}
	if (EyeGlowRight)
	{
		EyeGlowRight->SetVisibility(bShow, true);
	}
}

FVector ASaoBoarCharacter::GetMuzzleLocation() const
{
	if (bHeadCalibrated && SkeletalMesh && SkeletalMesh->GetSkeletalMeshAsset())
	{
		const int32 HeadIndex = SkeletalMesh->GetBoneIndex(TEXT("Head"));
		if (HeadIndex != INDEX_NONE)
		{
			const FTransform HeadXform = SkeletalMesh->GetBoneTransform(HeadIndex, FTransform::Identity);
			const FVector MuzzleComponent = HeadXform.TransformPosition(MuzzleLocalInHead);
			return SkeletalMesh->GetComponentTransform().TransformPosition(MuzzleComponent);
		}
	}
	return GetActorLocation() + GetActorForwardVector() * 88.0f + FVector(0.0f, 0.0f, -12.0f);
}

bool ASaoBoarCharacter::TryParryBite(AActor* Player, FVector& OutParryPoint) const
{
	if (!Player)
	{
		return false;
	}

	const USaoSkillComponent* Skills = Player->FindComponentByClass<USaoSkillComponent>();
	const ASaoWeaponActor* Weapon = Skills ? Skills->GetWeapon() : nullptr;
	if (!Weapon || !Weapon->IsHeld())
	{
		return false;
	}

	FVector BladeBase = FVector::ZeroVector;
	FVector BladeTip = FVector::ZeroVector;
	Weapon->GetCombatBladeSpanWorld(BladeBase, BladeTip);

	const FVector Muzzle = GetMuzzleLocation();
	FVector PointOnMuzzle = FVector::ZeroVector;
	FVector PointOnBlade = FVector::ZeroVector;
	FMath::SegmentDistToSegmentSafe(Muzzle, Muzzle, BladeBase, BladeTip, PointOnMuzzle, PointOnBlade);
	if (FVector::Dist(PointOnMuzzle, PointOnBlade) > BiteParryRadiusCm)
	{
		return false;
	}

	// Меч должен быть именно перед мордой, а не за головой.
	if (FVector::DotProduct(PointOnBlade - GetActorLocation(), GetActorForwardVector()) <= 0.0f)
	{
		return false;
	}

	OutParryPoint = PointOnBlade;
	return true;
}

void ASaoBoarCharacter::SetLookTarget(AActor* Target)
{
	LookTarget = Target;
}

void ASaoBoarCharacter::PlayAttackWindup()
{
	bAttackPoseActive = true;
	SetEyeGlowVisible(true);

	// Злой хрюк на замахе: игрок слышит, что сейчас будет укус.
	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfxAt(ESaoSound::BoarSnarl, GetActorLocation(), 0.9f, 0.08f);
	}
}

void ASaoBoarCharacter::PlayAggroRoar()
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (Now < NextAggroRoarTime || IsDead())
	{
		return;
	}
	NextAggroRoarTime = Now + 3.0;

	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfxAt(ESaoSound::BoarRoar, GetActorLocation(), 1.0f, 0.07f);
	}
}

void ASaoBoarCharacter::UpdateHoofAudio(float DeltaSeconds)
{
	if (IsDead() || !bBrainAwake)
	{
		HoofDistanceAccumCm = 0.0f;
		return;
	}

	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp || MoveComp->IsFalling())
	{
		return;
	}

	const float Speed = static_cast<float>(GetVelocity().Size2D());
	if (Speed < 30.0f)
	{
		HoofDistanceAccumCm = 0.0f;
		return;
	}

	// Шаг копыта — по пути: у дикого кабана короткий шаг (~75–105 см).
	HoofDistanceAccumCm += Speed * DeltaSeconds;
	const float Stride = FMath::Lerp(75.0f, 105.0f, FMath::Clamp(Speed / 420.0f, 0.0f, 1.0f));
	if (HoofDistanceAccumCm < Stride)
	{
		return;
	}
	HoofDistanceAccumCm -= Stride;

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (Now < NextHoofSoundTime)
	{
		return;
	}
	NextHoofSoundTime = Now + 0.09;

	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfxAt(ESaoSound::Hoof, GetActorLocation(),
			FMath::Clamp(0.45f + Speed / 700.0f, 0.45f, 1.0f), 0.12f);
	}
}

void ASaoBoarCharacter::StopAttackWindup()
{
	bAttackPoseActive = false;
	SetEyeGlowVisible(false);
}

void ASaoBoarCharacter::NotifyDamagedBy(AActor* DamageCauser)
{
	if (IsDead())
	{
		return;
	}

	// Спящий кабан (игрок дальше 25 м) всё равно должен проснуться, если его
	// достали: иначе можно безнаказанно бить «выключенного» противника.
	WakeBrain();
	if (ASaoBoarAIController* Brain = GetBoarController())
	{
		Brain->NotifyAggro(DamageCauser);
	}
}

void ASaoBoarCharacter::UpdateFacing(float DeltaSeconds)
{
	FVector FacePoint = FVector::ZeroVector;
	bool bHasFacePoint = false;

	if (const AActor* Target = LookTarget.Get())
	{
		FacePoint = Target->GetActorLocation();
		bHasFacePoint = true;
	}
	else
	{
		const FVector Velocity = GetVelocity();
		if (Velocity.SizeSquared2D() > FMath::Square(20.0f))
		{
			FacePoint = GetActorLocation() + Velocity;
			bHasFacePoint = true;
		}
	}

	if (!bHasFacePoint)
	{
		return;
	}

	FVector Direction = FacePoint - GetActorLocation();
	Direction.Z = 0.0f;
	if (Direction.SizeSquared() < 1.0f)
	{
		return;
	}

	// Меш кабана смотрит в +X, а yaw UE = 0 — тоже +X, поэтому морда идёт ровно
	// по вектору цели без доворота на 90°.
	const FRotator Desired(0.0f, Direction.Rotation().Yaw, 0.0f);
	const FRotator Next = FMath::RInterpConstantTo(GetActorRotation(), Desired,
		DeltaSeconds, TurnRateDegPerSecond);
	SetActorRotation(Next);
}

void ASaoBoarCharacter::UpdateAttackPose(float DeltaSeconds)
{
	// Видимого меша за замах больше нет: замах рисует клип Anim_Attack.
	// Процедурная поза нужна только ветке-заглушке без скелетного ассета.
	if (!BodyMesh || !BodyMesh->IsVisible())
	{
		return;
	}

	const float Target = bAttackPoseActive ? 1.0f : 0.0f;
	AttackPoseAlpha = FMath::FInterpTo(AttackPoseAlpha, Target, DeltaSeconds, 10.0f);

	const float HalfHeight = GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	BodyMesh->SetRelativeLocation(
		FVector(0.0f, 0.0f, -HalfHeight - WindupDropCm * AttackPoseAlpha));
	BodyMesh->SetRelativeRotation(FRotator(-WindupPitchDeg * AttackPoseAlpha, 0.0f, 0.0f));
}

// ---------------------------------------------------------------------- анимация

FString ASaoBoarCharacter::GetCurrentAnimName() const
{
	return CurrentAnim ? CurrentAnim->GetName() : TEXT("нет");
}

void ASaoBoarCharacter::PlayBoarAnim(UAnimSequence* Sequence, bool bLoop, float InPlayRate)
{
	if (!SkeletalMesh || !Sequence)
	{
		return;
	}

	// PlayAnimation перезапускает клип с нуля (SetAnimationAsset -> время 0),
	// поэтому вызывать её на каждый кадр нельзя: клип застынет на первом кадре.
	SkeletalMesh->PlayAnimation(Sequence, bLoop);
	const float Rate = FMath::Clamp(InPlayRate, 0.05f, 4.0f);
	SkeletalMesh->SetPlayRate(Rate);
	CurrentAnim = Sequence;
	CurrentAnimRate = Rate;
}

void ASaoBoarCharacter::UpdateAnimation(float DeltaSeconds)
{
	(void)DeltaSeconds;

	if (!SkeletalMesh || !SkeletalMesh->GetSkeletalMeshAsset())
	{
		return;
	}

	const ESaoBoarState State = GetBrainState();

	// Мёртв: поза заморожена в USaoMobDeathComponent (не роняем на землю).
	if (State == ESaoBoarState::Dead || IsDead())
	{
		AnimState = ESaoBoarState::Dead;
		return;
	}

	// Скорость берём настоящую: клип шага привязан к скорости движения, иначе
	// ноги скользят по земле при другой скорости, чем в Blender.
	const float SpeedCmPerSecond = static_cast<float>(GetVelocity().Size2D());

	UAnimSequence* Wanted = AnimIdle;
	bool bLoop = true;
	float PlayRate = 1.0f;

	switch (State)
	{
	case ESaoBoarState::Patrol:
	case ESaoBoarState::Return:
		Wanted = AnimWalk ? AnimWalk : AnimIdle;
		PlayRate = SpeedCmPerSecond / FMath::Max(1.0f, WalkClipSpeedCmPerSecond);
		break;

	case ESaoBoarState::Chase:
		Wanted = AnimRun ? AnimRun : (AnimWalk ? AnimWalk : AnimIdle);
		PlayRate = SpeedCmPerSecond / FMath::Max(1.0f, RunClipSpeedCmPerSecond);
		break;

	case ESaoBoarState::Attack:
		// Один проигрыш на замах+кулдаун: клип не должен зацикливаться, но и
		// обрываться в середине выпада из-за быстрого перехода FSM.
		Wanted = AnimAttack ? AnimAttack : (AnimIdle ? AnimIdle : AnimRun);
		bLoop = false;
		PlayRate = AttackAnimPlayRate;
		break;

	case ESaoBoarState::Idle:
	case ESaoBoarState::Dead:
	default:
		Wanted = AnimIdle ? AnimIdle : AnimWalk;
		break;
	}

	if (!Wanted)
	{
		return;
	}

	PlayRate = FMath::Clamp(PlayRate, MinAnimPlayRate, MaxAnimPlayRate);

	// Перезапуск только при смене клипа ИЛИ состояния (у Walk/Run один ассет на
	// два состояния, но после атаки клип надо перезапустить с начала).
	if (Wanted != CurrentAnim || State != AnimState)
	{
		PlayBoarAnim(Wanted, bLoop, PlayRate);
		AnimState = State;
	}
	else if (FMath::Abs(PlayRate - CurrentAnimRate) > KINDA_SMALL_NUMBER)
	{
		// Тот же клип — только темп, без перезапуска (иначе дёрганье на бегу).
		SkeletalMesh->SetPlayRate(PlayRate);
		CurrentAnimRate = PlayRate;
	}
}

void ASaoBoarCharacter::UpdateCulling()
{
	CachedPlayerDistanceCm = GetPlayerDistanceCm();
	if (CachedPlayerDistanceCm > CullingDistanceCm)
	{
		SleepBrain();
	}
	else if (!bBrainAwake)
	{
		// Раньше здесь был только сон: кабан, заспавненный вдали и потом
		// приблизившийся, просыпался лишь по таймеру или от урона.
		WakeBrain();
	}
}

void ASaoBoarCharacter::SleepBrain()
{
	if (!bBrainAwake)
	{
		return;
	}

	bBrainAwake = false;
	bAttackPoseActive = false;

	// Мозг и тело глохнут парой: иначе контроллер продолжал бы двигать
	// «спящего» кабана, потому что у контроллера собственный тик.
	if (ASaoBoarAIController* Brain = GetBoarController())
	{
		Brain->SetActorTickEnabled(false);
	}
	SetActorTickEnabled(false);
	if (HealthBelt)
	{
		HealthBelt->SetComponentTickEnabled(false);
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(WakeTimer, this,
			&ASaoBoarCharacter::RecheckAwareness, CullingRecheckSeconds, true);
	}

	UE_LOG(LogSaoBoar, VeryVerbose, TEXT("%s спит: игрок в %.0f см (порог %.0f)"),
		*GetNameSafe(this), CachedPlayerDistanceCm, CullingDistanceCm);
}

void ASaoBoarCharacter::WakeBrain()
{
	if (bBrainAwake)
	{
		return;
	}

	bBrainAwake = true;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WakeTimer);
	}
	SetActorTickEnabled(true);
	if (HealthBelt && !bDeathHandled)
	{
		HealthBelt->SetComponentTickEnabled(true);
	}
	if (ASaoBoarAIController* Brain = GetBoarController())
	{
		Brain->SetActorTickEnabled(true);
		Brain->NotifyWoke();
	}

	UE_LOG(LogSaoBoar, VeryVerbose, TEXT("%s проснулся"), *GetNameSafe(this));
}

void ASaoBoarCharacter::RecheckAwareness()
{
	// Пока актор спит, респавн отслеживает этот же таймер: тика нет.
	if (bDeathHandled)
	{
		if (!IsDead())
		{
			HandleBoarRevived();
		}
		return;
	}

	if (GetPlayerDistanceCm() <= CullingDistanceCm)
	{
		WakeBrain();
	}
}

ASaoBoarAIController* ASaoBoarCharacter::GetBoarController() const
{
	return Cast<ASaoBoarAIController>(GetController());
}

ESaoBoarState ASaoBoarCharacter::GetBrainState() const
{
	if (const ASaoBoarAIController* Brain = GetBoarController())
	{
		return Brain->GetBoarState();
	}
	return bDeathHandled ? ESaoBoarState::Dead : ESaoBoarState::Idle;
}

void ASaoBoarCharacter::HandleBoarDied(AActor* Killer, AController* KillerController)
{
	if (bDeathHandled)
	{
		return;
	}
	bDeathHandled = true;

	// Просыпаемся осознанно: смерть выключает тик мозга, а фазы смерти и респавн
	// должны жить. База к этому моменту уже скрыла актор и отключила коллизию/движение.
	WakeBrain();

	if (ASaoBoarAIController* Brain = GetBoarController())
	{
		Brain->NotifyBoarDied();
	}

	bAttackPoseActive = false;
	SetEyeGlowVisible(false);
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->StopMovementImmediately();
	}

	const bool bHasSkeletal = SkeletalMesh && SkeletalMesh->GetSkeletalMeshAsset();
	UMeshComponent* ActiveMesh = bHasSkeletal
		? static_cast<UMeshComponent*>(SkeletalMesh.Get())
		: static_cast<UMeshComponent*>(BodyMesh.Get());

	// База уже спрятала актор целиком. Возвращаем видимость на время залагивания
	// и глитч-эффекта; тело исчезнет ровно в момент появления бирюзовых осколков.
	SetActorHiddenInGame(false);
	if (BodyMesh)
	{
		BodyMesh->SetVisibility(!bHasSkeletal, true);
	}
	if (SkeletalMesh)
	{
		SkeletalMesh->SetVisibility(bHasSkeletal, true);
	}
	if (Marker)
	{
		Marker->SetVisibility(true, true);
	}
	// HP-пояс исчезает мгновенно при смерти (не висит на трупе во время залагивания и глитча).
	if (HealthBelt)
	{
		HealthBelt->SetHealthFraction(0.0f);
		HealthBelt->SetVisibility(false, true);
		HealthBelt->SetHiddenInGame(true, true);
		HealthBelt->SetComponentTickEnabled(false);
	}

	AnimState = ESaoBoarState::Dead;
	CurrentAnimRate = 0.0f;

	LastDeathKiller = Killer;
	LastDeathKillerController = KillerController;
	bPendingKillNotification = true;

	if (MobDeathComponent)
	{
		MobDeathComponent->LagSeconds = DeathLagSeconds;
		MobDeathComponent->GlitchSeconds = DeathGlitchSeconds;
		MobDeathComponent->ShardCount = DeathShardCount;
		MobDeathComponent->ShardLifeSeconds = DeathShardsLifeSeconds;
		MobDeathComponent->BeginDeath(ActiveMesh,
			FSimpleDelegate::CreateUObject(this, &ASaoBoarCharacter::HideCorpse));
	}
	else
	{
		HideCorpse();
	}

	UE_LOG(LogSaoBoar, Log, TEXT("%s убит (%s). Осколки: %d, респавн через %.1f с"),
		*GetNameSafe(this), *GetNameSafe(Killer), DeathShardCount, RespawnDelayAfterDeath);

	OnBoarDied.Broadcast(Killer, KillerController);

	// Респавн: единственный владелец — этот таймер (bAutoRespawn у базового класса
	// намеренно выключен, иначе два оживления конкурируют). Проверено тестом.
	if (UWorld* World = GetWorld())
	{
		FTimerDelegate RespawnDelegate = FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (UHealthComponent* Health = GetHealthComponent())
			{
				Health->Revive();
			}
			HandleBoarRevived();
			UE_LOG(LogSaoBoar, Log, TEXT("%s респавнился в (%.0f %.0f %.0f)"),
				*GetNameSafe(this), GetActorLocation().X, GetActorLocation().Y, GetActorLocation().Z);
		});
		World->GetTimerManager().SetTimer(BoarRespawnTimer, RespawnDelegate, RespawnDelayAfterDeath, false);
	}
}

void ASaoBoarCharacter::HandleBoarRevived()
{
	if (!bDeathHandled)
	{
		return;
	}

	bDeathHandled = false;
	bAttackPoseActive = false;
	AttackPoseAlpha = 0.0f;
	SetEyeGlowVisible(false);
	bPendingKillNotification = false;
	LastDeathKiller.Reset();
	LastDeathKillerController.Reset();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BoarRespawnTimer);
	}
	if (MobDeathComponent)
	{
		MobDeathComponent->ResetDeath();
	}

	// База при смерти скрыла актор, отключила капсулу и движение — возвращаем всё в строй.
	SetActorHiddenInGame(false);
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	}
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->SetMovementMode(MOVE_Walking);
	}
	if (Marker)
	{
		Marker->SetVisibility(true, true);
	}
	if (HealthBelt)
	{
		HealthBelt->SetHiddenInGame(false, true);
		HealthBelt->SetVisibility(true, true);
		HealthBelt->SetComponentTickEnabled(true);
		HealthBelt->BindHealthComponent(GetHealthComponent());
		HealthBelt->RefreshBeltVisual();
	}

	if (BodyMesh)
	{
		// Процедурный меш остаётся скрытым, если есть скелетный.
		const bool bHasSkeletal = SkeletalMesh && SkeletalMesh->GetSkeletalMeshAsset();
		BodyMesh->SetVisibility(!bHasSkeletal, true);
	}

	if (SkeletalMesh && SkeletalMesh->GetSkeletalMeshAsset())
	{
		SkeletalMesh->SetVisibility(true, true);
		AnimState = ESaoBoarState::Idle;
		PlayBoarAnim(AnimIdle, true, 1.0f);
		PlaceEyeGlowOnHead();
	}

	WakeBrain();
	if (ASaoBoarAIController* Brain = GetBoarController())
	{
		Brain->NotifyWoke();
	}

	UE_LOG(LogSaoBoar, Log, TEXT("%s респавнился в %s"), *GetNameSafe(this),
		*GetActorLocation().ToCompactString());
}

void ASaoBoarCharacter::HideCorpse()
{
	SetEyeGlowVisible(false);
	// Сюда приходит коллбэк сразу после глитч-эффекта (в момент появления осколков).
	SetActorHiddenInGame(true);
	if (SkeletalMesh)
	{
		SkeletalMesh->SetVisibility(false, true);
	}
	if (BodyMesh)
	{
		BodyMesh->SetVisibility(false, true);
	}
	if (Marker)
	{
		Marker->SetVisibility(false, true);
	}
	if (HealthBelt)
	{
		HealthBelt->SetVisibility(false, true);
		HealthBelt->SetHiddenInGame(true, true);
		HealthBelt->SetComponentTickEnabled(false);
	}

	if (bPendingKillNotification)
	{
		bPendingKillNotification = false;
		FSaoMobKillReward Reward;
		Reward.Exp = RewardExp;
		Reward.Col = RewardCol;
		Reward.Items = RewardItems;
		Reward = USaoKillResultComponent::ResolveRewardConfig(TEXT("Boar"), Reward);
		Reward.MobName = GetName();
		USaoKillResultComponent::NotifyMobKilled(
			this, LastDeathKiller.Get(), LastDeathKillerController.Get(), Reward);
		LastDeathKiller.Reset();
		LastDeathKillerController.Reset();
	}
}
