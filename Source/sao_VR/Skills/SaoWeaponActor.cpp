// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoWeaponActor.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Combat/SaoBladeHitComponent.h"
#include "Combat/SaoDamage.h"
#include "Audio/SaoAudioSubsystem.h"
#include "Combat/SaoParrySubsystem.h"
#include "Targets/SaoSparringPear.h"
#include "Targets/SaoTargetDummy.h"
#include "Combat/SaoHitMarkComponent.h"
#include "Engine/HitResult.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Health/HealthComponent.h"
#include "Inventory/SaoInventoryItemComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ConfigCacheIni.h"
#include "Skills/SaoBladeTrailComponent.h"
#include "Skills/SaoScabbardActor.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoSkillTypes.h"
#include "Targets/SaoShieldGuardComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "VR/SaoVRHandsComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoWeapon, Log, All);

namespace
{
	// Ассеты лежат в контенте проекта; если их нет — оружие просто будет без свечения,
	// падать из-за отсутствующего ассета в конструкторе нельзя.
	const TCHAR* GMaterialIgnition = TEXT("/Game/Skills/Materials/M_SaoBladeIgnition.M_SaoBladeIgnition");
	const TCHAR* GMaterialTrail = TEXT("/Game/Skills/Materials/M_SaoTrail.M_SaoTrail");

	/** Секция настроек скиллов: физика и хват живут там же, где остальные числа оружия. */
	const TCHAR* const GWeaponSkillsSection = TEXT("SaoVR.Skills");

	/** Секция пресетов рукоятей: Start|End|DefaultGrip|RadiusCm|TwoHanded. */
	const TCHAR* const GWeaponHandlesSection = TEXT("SaoVR.WeaponHandles");

	bool ParseVectorCsv(const FString& Csv, FVector& OutVec)
	{
		TArray<FString> Parts;
		Csv.ParseIntoArray(Parts, TEXT(","), true);
		if (Parts.Num() != 3)
		{
			return false;
		}
		OutVec = FVector(
			FCString::Atof(*Parts[0].TrimStartAndEnd()),
			FCString::Atof(*Parts[1].TrimStartAndEnd()),
			FCString::Atof(*Parts[2].TrimStartAndEnd()));
		return true;
	}

	bool ReadHandlePresetFromIni(
		const FString& MeshName,
		FVector& OutStart,
		FVector& OutEnd,
		FVector& OutGrip,
		float& OutRadiusCm,
		bool& bOutTwoHanded)
	{
		if (MeshName.IsEmpty() || !GConfig)
		{
			return false;
		}

		FString Raw;
		if (!GConfig->GetString(GWeaponHandlesSection, *MeshName, Raw, GGameIni))
		{
			return false;
		}

		TArray<FString> Fields;
		Raw.ParseIntoArray(Fields, TEXT("|"), false);
		if (Fields.Num() < 5)
		{
			return false;
		}

		if (!ParseVectorCsv(Fields[0], OutStart)
			|| !ParseVectorCsv(Fields[1], OutEnd)
			|| !ParseVectorCsv(Fields[2], OutGrip))
		{
			return false;
		}

		OutRadiusCm = FMath::Clamp(FCString::Atof(*Fields[3].TrimStartAndEnd()), 0.8f, 4.0f);
		bOutTwoHanded = FCString::Atoi(*Fields[4].TrimStartAndEnd()) != 0;
		return true;
	}

	float ReadIniFloat(const TCHAR* Key, float Default)
	{
		GConfig->GetFloat(GWeaponSkillsSection, Key, Default, GGameIni);
		return Default;
	}

	bool ReadIniBool(const TCHAR* Key, bool Default)
	{
		GConfig->GetBool(GWeaponSkillsSection, Key, Default, GGameIni);
		return Default;
	}

	/**
	 * Кадр хвата в координатах контроллера для заданной руки.
	 * Ini хранит офсеты под правую кисть; левая кисть отражена по Y
	 * (`[SaoVR.Hands]`), поэтому Y, Yaw и Roll для левой руки инвертируются.
	 */
	FTransform ReadHeldSnapFrame(EControllerHand Hand)
	{
		const float MirrorSign = (Hand == EControllerHand::Left) ? -1.0f : 1.0f;
		const FVector SnapLoc(
			ReadIniFloat(TEXT("GripSnapX"), 1.2f),
			ReadIniFloat(TEXT("GripSnapY"), -2.0f) * MirrorSign,
			ReadIniFloat(TEXT("GripSnapZ"), -2.8f));
		const FRotator SnapRot(
			ReadIniFloat(TEXT("GripSnapPitch"), 0.0f),
			ReadIniFloat(TEXT("GripSnapYaw"), 0.0f) * MirrorSign,
			ReadIniFloat(TEXT("GripSnapRoll"), -90.0f) * MirrorSign);
		return FTransform(SnapRot, SnapLoc);
	}

	bool IsLivingEnemyActor(const AActor* Actor, const AActor* WeaponActor, const AActor* OwnerActor)
	{
		if (!Actor || Actor == WeaponActor || Actor == OwnerActor)
		{
			return false;
		}
		const UHealthComponent* Health = Actor->FindComponentByClass<UHealthComponent>();
		return Health && !Health->IsDead();
	}

	bool IsWorldBlockerComponent(const UPrimitiveComponent* Comp, const AActor* WeaponActor, const AActor* OwnerActor)
	{
		if (!Comp)
		{
			return false;
		}
		const ECollisionEnabled::Type Enabled = Comp->GetCollisionEnabled();
		if (Enabled != ECollisionEnabled::QueryAndPhysics && Enabled != ECollisionEnabled::PhysicsOnly)
		{
			return false;
		}
		if (Comp->GetCollisionResponseToChannel(ECC_WorldDynamic) != ECR_Block
			&& Comp->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block)
		{
			return false;
		}
		const AActor* CompOwner = Comp->GetOwner();
		if (!CompOwner || CompOwner == WeaponActor || CompOwner == OwnerActor)
		{
			return false;
		}
		// Щит спарринг-груши: актор «живой» (есть HealthComponent), но его щит —
		// твёрдая преграда, клинок должен останавливаться как о стену.
		if (Comp->ComponentHasTag(TEXT("SaoBladeBlocker")))
		{
			return true;
		}
		if (CompOwner->IsA<ASaoScabbardActor>() || CompOwner->IsA<APawn>())
		{
			return false;
		}
		if (CompOwner->FindComponentByClass<UHealthComponent>() != nullptr)
		{
			return false;
		}
		return true;
	}
}


ASaoWeaponActor::ASaoWeaponActor()
{
	PrimaryActorTick.bCanEverTick = true;

	// Корнем служит сам меш: симуляция физики надёжно работает только на корневом
	// компоненте (у вложенного тела трансформ не доезжает до картинки). Выравнивание
	// хвата поэтому не сидит в относительном трансформе меша, а складывается с позой
	// при укладке/взятии — см. MakeActorTransformForFrame.
	WeaponMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WeaponMesh"));
	SetRootComponent(WeaponMesh);
	WeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WeaponMesh->SetGenerateOverlapEvents(false);
	WeaponMesh->SetCastShadow(true);
	WeaponMesh->SetMobility(EComponentMobility::Movable);

	// Инвентарь работает с предметом как с данными: тип, имя и блокировка повторного хвата.
	InventoryItem = CreateDefaultSubobject<USaoInventoryItemComponent>(TEXT("InventoryItem"));
	InventoryItem->SetItemType(FName(TEXT("Weapon")));

	// Хитбокс вдоль лезвия. Включает только оверлап по пешкам, физику не трогает.
	BladeHitBox = CreateDefaultSubobject<UBoxComponent>(TEXT("BladeHitBox"));
	BladeHitBox->SetupAttachment(WeaponMesh);
	BladeHitBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	BladeHitBox->SetCollisionObjectType(ECC_WorldDynamic);
	BladeHitBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	BladeHitBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	BladeHitBox->SetGenerateOverlapEvents(true);
	BladeHitBox->SetHiddenInGame(true);
	BladeHitBox->SetCanEverAffectNavigation(false);

	// Шлейф: висит на оружии, но геометрию строит сам по концам лезвия.
	Trail = CreateDefaultSubobject<USaoBladeTrailComponent>(TEXT("Trail"));
	Trail->SetupAttachment(WeaponMesh);

	// Свип-детектор попаданий: считает скорость/покрытие/зону и наносит урон.
	BladeHit = CreateDefaultSubobject<USaoBladeHitComponent>(TEXT("BladeHit"));

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> IgnitionFinder(GMaterialIgnition);
	if (IgnitionFinder.Succeeded())
	{
		IgnitionMaterial = IgnitionFinder.Object;
	}

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> TrailFinder(GMaterialTrail);
	if (TrailFinder.Succeeded())
	{
		TrailMaterial = TrailFinder.Object;
	}

	bAutoBladeTipAtPositiveEnd = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
}

void ASaoWeaponActor::BeginPlay()
{
	Super::BeginPlay();

	MeshBaseRelativeLocation = WeaponMesh->GetRelativeLocation();
	MeshBaseRelativeRotation = WeaponMesh->GetRelativeRotation();

	RebuildBladeGeometry();
	RefreshIgnitionMaterial();
	LoadHeldWeightSettings();

	if (Trail)
	{
		if (TrailMaterial)
		{
			Trail->SetTrailMaterial(TrailMaterial);
		}
		Trail->OnGetBladeSpan.BindUObject(this, &ASaoWeaponActor::GetBladeSpanForTrail);
		Trail->SetTrailColor(IgnitionColor);
	}

	if (BladeHitBox)
	{
		BladeHitBox->OnComponentBeginOverlap.AddDynamic(this, &ASaoWeaponActor::HandleBladeBeginOverlap);
	}

	// Полоса попадания: свип отдаёт реальный путь контакта, оружие вешает след на цель.
	if (BladeHit)
	{
		BladeHit->AddTickPrerequisiteActor(this);
		BladeHit->OnBladeHit.AddUObject(this, &ASaoWeaponActor::HandleBladeHit);
	}

	// Арбитр парирования должен видеть этот клинок: он сравнивает пары лезвий.
	if (USaoParrySubsystem* Parry = USaoParrySubsystem::Get(this))
	{
		Parry->RegisterWeapon(this);
	}
}

void ASaoWeaponActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bHeld)
	{
		SyncHeldHandClampOffset(FVector::ZeroVector);
	}

	if (USaoParrySubsystem* Parry = USaoParrySubsystem::Get(this))
	{
		Parry->UnregisterWeapon(this);
	}

	Super::EndPlay(EndPlayReason);
}

void ASaoWeaponActor::SyncHeldHandClampOffset(const FVector& WorldOffset) const
{
	if (!bHeld)
	{
		return;
	}
	if (AActor* OwnerActor = GetOwner())
	{
		if (USaoVRHandsComponent* Hands = OwnerActor->FindComponentByClass<USaoVRHandsComponent>())
		{
			Hands->SetHeldWeaponClampOffsetWorld(HeldHand, WorldOffset);
		}
	}
}

void ASaoWeaponActor::StartClashRecoil(const FVector& WorldDirection, float StrengthCm, float DurationSec)
{
	const USceneComponent* AttachParent = WeaponMesh ? WeaponMesh->GetAttachParent() : nullptr;
	const FName AttachSocket = WeaponMesh ? WeaponMesh->GetAttachSocketName() : NAME_None;
	const FTransform ParentTransform = AttachParent
		? (AttachSocket != NAME_None
			? AttachParent->GetSocketTransform(AttachSocket, RTS_World)
			: AttachParent->GetComponentTransform())
		: GetActorTransform();

	// Важно использовать InverseTransformVector С учётом масштаба родителя:
	// кости скелетов из Blender несут масштаб 100, без него 11 см превращаются в 11 м.
	const FVector WorldOffset = WorldDirection.GetSafeNormal() * FMath::Max(0.0f, StrengthCm);
	const FVector LocalOffset = ParentTransform.InverseTransformVector(WorldOffset);
	ClashRecoilStrengthCm = static_cast<float>(LocalOffset.Size());
	ClashRecoilDirLocal = LocalOffset.GetSafeNormal();
	if (ClashRecoilDirLocal.IsNearlyZero())
	{
		ClashRecoilDirLocal = FVector::ForwardVector;
	}
	ClashRecoilDuration = FMath::Max(0.02f, DurationSec);
	ClashRecoilTime = ClashRecoilDuration;
}

void ASaoWeaponActor::NotifyClash(AActor* OtherOwner)
{
	// Свип мог уже накопить контакт с телом — сбрасываем, иначе после отскока
	// «доехавший» клинок нанесёт урон случайным касанием.
	if (BladeHit)
	{
		BladeHit->CancelSwing();
	}

	if (bHeld)
	{
		PlayHeldHaptic(0.9f);
	}

	UE_LOG(LogSaoWeapon, Log, TEXT("CLASH %s vs %s"), *GetName(), *GetNameSafe(OtherOwner));
}

void ASaoWeaponActor::HandleBladeHit(AActor* Target, const FSaoDamageBreakdown& Breakdown, const TArray<FVector>& ContactPath)
{
	if (!Target)
	{
		return;
	}

	// Попадание по противнику видно (полоса), слышно (удар) — и должно чувствоваться
	// рукой и самим клинком (требование quizy 2026-11-23).
	TriggerHitFeedback(FMath::Clamp(Breakdown.FinalDamage / 45.0f, 0.0f, 1.0f));

	// По телу и по деревянной мишени — разные звуки: иначе дерево «хлюпает».
	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		const bool bWoodenTarget = Cast<ASaoTargetDummy>(Target) || Cast<ASaoSparringPear>(Target);
		Audio->PlaySfxAt(bWoodenTarget ? ESaoSound::HitWood : ESaoSound::HitFlesh,
			Target->GetActorLocation(), FMath::Clamp(Breakdown.FinalDamage / 45.0f, 0.4f, 1.0f));
	}

	if (ContactPath.Num() < 2)
	{
		return;
	}

	// Слишком короткий путь — это не порез, а касание: полосу не рисуем.
	float PathLengthCm = 0.0f;
	for (int32 Index = 1; Index < ContactPath.Num(); ++Index)
	{
		PathLengthCm += static_cast<float>(FVector::Dist(ContactPath[Index - 1], ContactPath[Index]));
	}
	if (PathLengthCm < 5.0f)
	{
		return;
	}

	USaoHitMarkComponent* Mark = Target->FindComponentByClass<USaoHitMarkComponent>();
	if (!Mark)
	{
		Mark = NewObject<USaoHitMarkComponent>(Target, TEXT("SaoHitMark"));
		if (!Mark)
		{
			return;
		}
		Mark->RegisterComponent();
		if (USceneComponent* Root = Target->GetRootComponent())
		{
			Mark->AttachToComponent(Root, FAttachmentTransformRules::KeepRelativeTransform);
		}
	}

	Mark->ShowHit(ContactPath);
}

void ASaoWeaponActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Вес в руке, столкновения и дрожь — единым проходом, чтобы трансформ меша
	// не выставлялся тремя местами наперегонки (это уже давало «меч дёргается»).
	RefreshMeshTransform(DeltaSeconds);

	// Скорость кончика считаем по физическому положению БЕЗ вибрации/дрожи,
	// иначе 32 Гц вибрация при касании врага даёт ложные 1.5+ м/с.
	FVector CombatBase = FVector::ZeroVector;
	FVector Tip = FVector::ZeroVector;
	GetCombatBladeSpanWorld(CombatBase, Tip);

	TipSpeed = 0.0f;
	if (bHasPrevTip && DeltaSeconds > KINDA_SMALL_NUMBER)
	{
		TipSpeed = static_cast<float>(FVector::Dist(Tip, PrevTip) / DeltaSeconds);
	}
	PrevTip = Tip;
	bHasPrevTip = true;

	UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	// Меч груши озвучивает сама груша в пике клипа; здесь — только меч в руке.
	if (bHeld)
	{
		// >45 м/с — это телепорт контроллера (потеря трекинга или тест-скачок), не мах.
		const float WhooshThreshold = FMath::Max(SwingTipSpeedThreshold, 380.0f);
		const bool bFastSwing = TipSpeed >= WhooshThreshold && TipSpeed <= 4500.0f;
		if (bFastSwing && !bSwingWhooshArmed && Now >= NextSwingWhooshTime)
		{
			bSwingWhooshArmed = true;
			NextSwingWhooshTime = Now + 0.32;
			if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
			{
				const float WhooshVolume = FMath::Clamp(
					TipSpeed / FMath::Max(1.0f, WhooshThreshold * 2.5f), 0.5f, 1.0f);
				Audio->PlaySfxAt(ESaoSound::SwingBlade, Tip, WhooshVolume, 0.10f);
			}
		}
		else if (TipSpeed < WhooshThreshold * 0.55f)
		{
			bSwingWhooshArmed = false;
		}
	}

	// Быстрый взмах (даже без скилла) — это удар: открываем окно урона на SwingDamageWindow.
	if (TipSpeed >= SwingTipSpeedThreshold)
	{
		LastSwingTime = Now;
	}

	// Пока хитбокс клинка находится внутри живого противника — поддерживаем вибрацию
	// клинка и лёгкий тактильный отклик в руке (требование quizy 2026-11-23).
	if (bHeld && BladeHitBox)
	{
		OverlapBuffer.Reset();
		BladeHitBox->GetOverlappingActors(OverlapBuffer);
		bool bTouchingEnemy = false;
		for (const AActor* Other : OverlapBuffer)
		{
			if (IsLivingEnemyActor(Other, this, GetOwner()))
			{
				bTouchingEnemy = true;
				break;
			}
		}
		if (bTouchingEnemy)
		{
			if (HitVibrationTime <= 0.02f)
			{
				StartHitVibration(HitVibrationAmplitudeCm * 0.55f, 0.08f);
			}
			if ((Now - LastContactBuzzTime) >= 0.06)
			{
				LastContactBuzzTime = Now;
				PlayHeldHaptic(HitHapticScale * 0.45f);
			}
		}
	}

	if (FadeOutSpeed > 0.0f)
	{
		Ignition = FMath::Max(0.0f, Ignition - FadeOutSpeed * DeltaSeconds);
		if (Ignition <= 0.0f)
		{
			FadeOutSpeed = 0.0f;
		}
		if (IgnitionDynamic)
		{
			IgnitionDynamic->SetScalarParameterValue(TEXT("Ignition"), Ignition);
		}
		if (IgnitionMesh)
		{
			IgnitionMesh->SetVisibility(Ignition > 0.001f);
		}
	}

	// Урон: либо принудительно (выпад), либо в окне быстрого взмаха. Опрос каждый кадр,
	// а не только BeginOverlap: цель может оказаться внутри коробки ещё до взмаха,
	// и тогда события входа не будет.
	// С 2026-11-18 урон по умолчанию считает USaoBladeHitComponent (свип + зоны),
	// а старый контактный путь оставлен только для сравнения через bUseLegacyContactDamage.
	const bool bDamageActive = bDamageForced || (Now - LastSwingTime) <= SwingDamageWindow;
	if (bUseLegacyContactDamage && bDamageActive && BladeHitBox)
	{
		OverlapBuffer.Reset();
		BladeHitBox->GetOverlappingActors(OverlapBuffer);
		for (AActor* Other : OverlapBuffer)
		{
			ApplyBladeHit(Other);
		}
	}

	// Держим шлейф в цвете свечения: скилл мог сменить цвет на лету.
	if (Trail && Trail->GetTrailColor() != IgnitionColor)
	{
		Trail->SetTrailColor(IgnitionColor);
	}
}

// ---------------------------------------------------------------------- геометрия

void ASaoWeaponActor::RebuildBladeGeometry()
{
	if (!WeaponMesh)
	{
		return;
	}

	FVector Base = BladeBaseLocal;
	FVector Tip = BladeTipLocal;

	if (!bUseExplicitBladePoints)
	{
		if (const UStaticMesh* Mesh = WeaponMesh->GetStaticMesh())
		{
			const FBox Box = Mesh->GetBoundingBox();
			const FVector Extent = Box.GetExtent();
			const FVector Center = Box.GetCenter();

			int32 LongAxis = 0;
			if (Extent.Y >= Extent.X && Extent.Y >= Extent.Z)
			{
				LongAxis = 1;
			}
			else if (Extent.Z >= Extent.X && Extent.Z >= Extent.Y)
			{
				LongAxis = 2;
			}

			const double Min = Center[LongAxis] - Extent[LongAxis];
			const double Max = Center[LongAxis] + Extent[LongAxis];

			Base = Center;
			Tip = Center;
			Base[LongAxis] = bAutoBladeTipAtPositiveEnd ? Min : Max;
			Tip[LongAxis] = bAutoBladeTipAtPositiveEnd ? Max : Min;
		}
	}

	BladeBaseResolved = Base;
	BladeTipResolved = Tip;
	BladeLength = static_cast<float>(FVector::Dist(BladeBaseResolved, BladeTipResolved));

	if (!bUseExplicitHandleGeometry)
	{
		RebuildHandleGeometryFromMesh(WeaponMesh->GetStaticMesh());
	}

	ApplyHitboxShape();
}

void ASaoWeaponActor::ConfigureHandleGeometry(const FVector& InStartLocal, const FVector& InEndLocal, float InRadiusCm, bool bInTwoHanded)
{
	HandleStartLocal = InStartLocal;
	HandleEndLocal = InEndLocal;
	HandleRadiusCm = FMath::Clamp(InRadiusCm, 0.8f, 4.0f);
	bTwoHanded = bInTwoHanded;
	bUseExplicitHandleGeometry = true;
}

void ASaoWeaponActor::RebuildHandleGeometryFromMesh(const UStaticMesh* Mesh)
{
	FVector PresetStart = FVector::ZeroVector;
	FVector PresetEnd = FVector::ZeroVector;
	FVector PresetGrip = FVector::ZeroVector;
	float PresetRadius = 2.0f;
	bool bPresetTwoHanded = false;

	if (Mesh && ReadHandlePresetFromIni(Mesh->GetName(), PresetStart, PresetEnd, PresetGrip, PresetRadius, bPresetTwoHanded))
	{
		HandleStartLocal = PresetStart;
		HandleEndLocal = PresetEnd;
		HandleRadiusCm = PresetRadius;
		bTwoHanded = bPresetTwoHanded;
		if (!bUseExplicitBladePoints)
		{
			SetGripPointLocal(PresetGrip);
		}
		else
		{
			DefaultGripPointLocal = GripPointLocal;
		}
		return;
	}

	// Универсальный фолбэк по габаритам любого незнакомого меша: работает без таблицы под каждый меч.
	if (Mesh)
	{
		const FBox Box = Mesh->GetBoundingBox();
		const FVector Extent = Box.GetExtent();
		const FVector Center = Box.GetCenter();

		int32 LongAxis = 0;
		if (Extent.Y >= Extent.X && Extent.Y >= Extent.Z)
		{
			LongAxis = 1;
		}
		else if (Extent.Z >= Extent.X && Extent.Z >= Extent.Y)
		{
			LongAxis = 2;
		}

		const FVector Scale3D = WeaponMesh ? WeaponMesh->GetRelativeScale3D() : FVector::OneVector;
		const float AxisScale = FMath::Max(FMath::Abs(static_cast<float>(Scale3D[LongAxis])), 0.01f);
		const float LocalLen = static_cast<float>(Extent[LongAxis]) * 2.0f;
		const float WorldLen = LocalLen * AxisScale;
		const float DirSign = bAutoBladeTipAtPositiveEnd ? 1.0f : -1.0f;
		const float HiltOrigin = static_cast<float>(bAutoBladeTipAtPositiveEnd ? (Center[LongAxis] - Extent[LongAxis]) : (Center[LongAxis] + Extent[LongAxis]));

		const bool bAutoTwoHanded = (WorldLen >= 145.0f);
		const float StartWorld = bAutoTwoHanded ? 9.0f : FMath::Clamp(WorldLen * 0.045f, 3.2f, 5.2f);
		const float EndWorld = bAutoTwoHanded
			? FMath::Clamp(WorldLen * 0.23f, 28.0f, 40.0f)
			: FMath::Clamp(WorldLen * 0.16f, 9.5f, 16.5f);

		FVector StartLoc = Center;
		FVector EndLoc = Center;
		StartLoc[LongAxis] = HiltOrigin + DirSign * (StartWorld / AxisScale);
		EndLoc[LongAxis] = HiltOrigin + DirSign * (EndWorld / AxisScale);

		HandleStartLocal = StartLoc;
		HandleEndLocal = EndLoc;
		bTwoHanded = bAutoTwoHanded;
		if (WorldLen < 65.0f)
		{
			HandleRadiusCm = 1.35f;
		}
		else if (bAutoTwoHanded)
		{
			HandleRadiusCm = 2.15f;
		}
		else
		{
			HandleRadiusCm = 1.95f;
		}

		if (!bUseExplicitBladePoints)
		{
			SetGripPointLocal(FMath::Lerp(HandleStartLocal, HandleEndLocal, bTwoHanded ? 0.72f : 0.58f));
		}
		else
		{
			DefaultGripPointLocal = GripPointLocal;
		}
		return;
	}

	// Запасной вариант до загрузки меша: опираемся на явную ось лезвия.
	const FVector Dir = (BladeTipLocal - BladeBaseLocal).GetSafeNormal();
	if (!Dir.IsNearlyZero())
	{
		HandleStartLocal = BladeBaseLocal - Dir * 13.0f;
		HandleEndLocal = BladeBaseLocal - Dir * 2.0f;
	}
	DefaultGripPointLocal = GripPointLocal;
}

void ASaoWeaponActor::ApplyHitboxShape()
{
	if (!BladeHitBox)
	{
		return;
	}

	const FVector BladeVec = BladeTipResolved - BladeBaseResolved;
	const FVector Direction = BladeVec.GetSafeNormal();
	const FVector Middle = (BladeBaseResolved + BladeTipResolved) * 0.5;

	BladeHitBox->SetRelativeLocation(Middle);

	// Коробку разворачиваем по лезвию: локальная +X коробки смотрит вдоль клинка,
	// тогда «ширина» — это ровно Y, который и расширяется на выпаде.
	if (!Direction.IsNearlyZero())
	{
		BladeHitBox->SetRelativeRotation(FRotationMatrix::MakeFromX(Direction).Rotator());
	}

	const float HalfLength = FMath::Max(BladeLength * 0.5f, 1.0f);
	BladeHitBox->SetBoxExtent(
		FVector(HalfLength, HitboxHalfWidth * HitboxWidthScale, HitboxHalfThickness),
		/*bUpdateOverlaps=*/true);
}

FTransform ASaoWeaponActor::GetSamplingTransform() const
{
	if (!WeaponMesh)
	{
		return GetActorTransform();
	}

	const FTransform Relative(MeshBaseRelativeRotation, MeshBaseRelativeLocation, WeaponMesh->GetRelativeScale3D());
	if (const USceneComponent* Parent = WeaponMesh->GetAttachParent())
	{
		return Relative * Parent->GetComponentTransform();
	}

	return Relative;
}

void ASaoWeaponActor::SyncMeshBaseFromComponent()
{
	if (!WeaponMesh)
	{
		return;
	}

	MeshBaseRelativeLocation = WeaponMesh->GetRelativeLocation();
	MeshBaseRelativeRotation = WeaponMesh->GetRelativeRotation();
}

FVector ASaoWeaponActor::GetBladeBaseWorld() const
{
	// Фактический трансформ меша: шлейф и хитбокс обязаны совпадать с тем, что видно.
	return WeaponMesh ? WeaponMesh->GetComponentTransform().TransformPosition(BladeBaseResolved) : GetActorLocation();
}

FVector ASaoWeaponActor::GetBladeTipWorld() const
{
	return WeaponMesh ? WeaponMesh->GetComponentTransform().TransformPosition(BladeTipResolved) : GetActorLocation();
}

void ASaoWeaponActor::GetCombatBladeSpanWorld(FVector& OutBase, FVector& OutTip) const
{
	if (bHeld && bHasPhysicalRelXform && WeaponMesh && HeldComponent.IsValid() && !WeaponMesh->IsSimulatingPhysics())
	{
		const FTransform PhysicalWorld =
			FTransform(LastPhysicalRelRotation, LastPhysicalRelLocation, WeaponMesh->GetRelativeScale3D())
			* HeldComponent->GetComponentTransform();
		OutBase = PhysicalWorld.TransformPosition(BladeBaseResolved);
		OutTip = PhysicalWorld.TransformPosition(BladeTipResolved);
		return;
	}

	OutBase = GetBladeBaseWorld();
	OutTip = GetBladeTipWorld();
}

FVector ASaoWeaponActor::GetSlotAnchorWorld(uint8 AnchorMode) const
{
	// Сенсору слотов — без дрожи: иначе замер скорости шумит (см. GetSamplingTransform).
	const FTransform Stable = GetSamplingTransform();
	switch (static_cast<ESaoWeaponSlotAnchor>(AnchorMode))
	{
	case ESaoWeaponSlotAnchor::BladeTip:
		return Stable.TransformPosition(BladeTipResolved);
	case ESaoWeaponSlotAnchor::BladeMid:
		return Stable.TransformPosition((BladeBaseResolved + BladeTipResolved) * 0.5);
	case ESaoWeaponSlotAnchor::Grip:
	default:
		return Stable.TransformPosition(BladeBaseResolved);
	}
}

FVector ASaoWeaponActor::GetBladeMidWorld() const
{
	return (GetBladeBaseWorld() + GetBladeTipWorld()) * 0.5;
}

bool ASaoWeaponActor::GetBladeSpanForTrail(FVector& OutTip, FVector& OutBase)
{
	if (!WeaponMesh)
	{
		return false;
	}

	// Именно концы лезвия в мире — лента строится по ним, а не по своему «креплению».
	OutTip = GetBladeTipWorld();
	OutBase = GetBladeBaseWorld();
	return true;
}

// ---------------------------------------------------------------------- свечение

void ASaoWeaponActor::RefreshIgnitionMaterial()
{
	if (!WeaponMesh || !IgnitionMaterial)
	{
		return;
	}

	// У меча один материал (Kirito-меч) — слот свечения не назначить. Тогда делаем
	// полупрозрачную копию меша поверх: свечение читается, текстура клинка остаётся.
	if (IgnitionMaterialSlot < 0)
	{
		if (!IgnitionMesh)
		{
			IgnitionMesh = NewObject<UStaticMeshComponent>(this, TEXT("IgnitionOverlay"));
			IgnitionMesh->SetupAttachment(WeaponMesh);
			IgnitionMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			IgnitionMesh->SetGenerateOverlapEvents(false);
			IgnitionMesh->SetCastShadow(false);
			IgnitionMesh->SetReceivesDecals(false);
			IgnitionMesh->SetCanEverAffectNavigation(false);
			IgnitionMesh->SetMobility(EComponentMobility::Movable);
			IgnitionMesh->RegisterComponent();
			IgnitionMesh->SetRelativeTransform(FTransform::Identity);
			// Чуть больше исходного меша: иначе z-fighting по кромкам.
			IgnitionMesh->SetRelativeScale3D(FVector(1.01f));
		}

		if (!IgnitionDynamic)
		{
			IgnitionDynamic = UMaterialInstanceDynamic::Create(IgnitionMaterial, this);
			if (!IgnitionDynamic)
			{
				return;
			}
			IgnitionMesh->SetStaticMesh(WeaponMesh->GetStaticMesh());
			IgnitionMesh->SetMaterial(0, IgnitionDynamic);
		}

		IgnitionDynamic->SetScalarParameterValue(TEXT("Ignition"), Ignition);
		IgnitionDynamic->SetVectorParameterValue(TEXT("GlowColor"), IgnitionColor);
		IgnitionMesh->SetVisibility(Ignition > 0.001f);
		return;
	}

	UMaterialInterface* Current = WeaponMesh->GetMaterial(IgnitionMaterialSlot);

	// Пересоздаём MID только когда материал реально не наш: иначе будем каждый кадр
	// плодить инстансы.
	if (IgnitionDynamic && Current == IgnitionDynamic)
	{
		return;
	}

	IgnitionDynamic = UMaterialInstanceDynamic::Create(IgnitionMaterial, this);
	if (!IgnitionDynamic)
	{
		return;
	}

	WeaponMesh->SetMaterial(IgnitionMaterialSlot, IgnitionDynamic);
	IgnitionDynamic->SetScalarParameterValue(TEXT("Ignition"), Ignition);
	IgnitionDynamic->SetVectorParameterValue(TEXT("GlowColor"), IgnitionColor);
}

void ASaoWeaponActor::SetIgnition(float Alpha)
{
	Ignition = FMath::Clamp(Alpha, 0.0f, 1.0f);
	FadeOutSpeed = 0.0f;

	if (!IgnitionDynamic)
	{
		RefreshIgnitionMaterial();
	}

	if (IgnitionDynamic)
	{
		IgnitionDynamic->SetScalarParameterValue(TEXT("Ignition"), Ignition);
	}
	if (IgnitionMesh)
	{
		IgnitionMesh->SetVisibility(Ignition > 0.001f);
	}
}

void ASaoWeaponActor::SetIgnitionColor(const FLinearColor& InColor)
{
	IgnitionColor = InColor;

	if (IgnitionDynamic)
	{
		IgnitionDynamic->SetVectorParameterValue(TEXT("GlowColor"), IgnitionColor);
	}

	if (Trail)
	{
		Trail->SetTrailColor(IgnitionColor);
	}
}

void ASaoWeaponActor::FadeIgnitionOut(float Duration)
{
	const float SafeDuration = FMath::Max(Duration, 0.01f);
	FadeOutSpeed = FMath::Max(Ignition, 0.0001f) / SafeDuration;
}

void ASaoWeaponActor::FadeIgnitionOutDelayed(float DelaySeconds, float DurationSeconds)
{
	// Таймер ставим на меч: способность после активации заканчивается, и её
	// таймеры снимаются вместе с инстансом — свечение оставалось горящим навсегда.
	const float Delay = FMath::Max(DelaySeconds, 0.0f);
	if (Delay <= 0.0f)
	{
		FadeIgnitionOut(DurationSeconds);
		return;
	}

	TWeakObjectPtr<ASaoWeaponActor> WeakThis(this);
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this,
		[WeakThis, DurationSeconds]()
		{
			if (WeakThis.IsValid())
			{
				WeakThis->FadeIgnitionOut(DurationSeconds);
			}
		}), Delay, false);
}

void ASaoWeaponActor::SetChargeShake(float InAmplitudeCm, float InFrequencyHz)
{
	ChargeShakeAmplitude = FMath::Max(InAmplitudeCm, 0.0f);
	ChargeShakeFrequency = FMath::Max(InFrequencyHz, 1.0f);
}

void ASaoWeaponActor::LoadHeldWeightSettings()
{
	bHeldWeightEnabled = ReadIniBool(TEXT("HeldWeightEnabled"), true);
	HeldMassKg = FMath::Max(ReadIniFloat(TEXT("WeaponMassKg"), 2.0f), 0.1f);
	HeldLagCmPerKgPerG = FMath::Max(ReadIniFloat(TEXT("HeldLagCmPerKgPerG"), 0.35f), 0.0f);
	HeldMaxLagCm = FMath::Max(ReadIniFloat(TEXT("HeldMaxLagCm"), 4.0f), 0.0f);
	HeldMaxTiltDeg = FMath::Clamp(ReadIniFloat(TEXT("HeldMaxTiltDeg"), 9.0f), 0.0f, 45.0f);
	HeldTiltDegPerKgPerRadPerSec = FMath::Max(ReadIniFloat(TEXT("HeldTiltDegPerKgPerRadPerSec"), 2.0f), 0.0f);
	HeldSwingTiltDegPerKgPerG = FMath::Max(ReadIniFloat(TEXT("HeldSwingTiltDegPerKgPerG"), 1.5f), 0.0f);
	HeldFollowRate = FMath::Max(ReadIniFloat(TEXT("HeldFollowRate"), 18.0f), 1.0f);
	HeldDroopCmPerKg = FMath::Max(ReadIniFloat(TEXT("HeldDroopCmPerKg"), 0.35f), 0.0f);
	HeldBladeRadiusCm = FMath::Max(ReadIniFloat(TEXT("HeldBladeRadiusCm"), 1.6f), 0.2f);
	HeldWorldCollisionFactor = FMath::Clamp(ReadIniFloat(TEXT("HeldWorldCollisionFactor"), 1.0f), 0.0f, 1.0f);
	EnemyCollisionFactor = FMath::Clamp(ReadIniFloat(TEXT("EnemyCollisionFactor"), 0.25f), 0.0f, 1.0f);
	HitVibrationAmplitudeCm = FMath::Max(ReadIniFloat(TEXT("HitVibrationAmplitudeCm"), 0.7f), 0.0f);
	HitVibrationFrequencyHz = FMath::Max(ReadIniFloat(TEXT("HitVibrationFrequencyHz"), 32.0f), 1.0f);
	HitVibrationDurationSec = FMath::Max(ReadIniFloat(TEXT("HitVibrationDurationSec"), 0.14f), 0.01f);
	HitHapticScale = FMath::Clamp(ReadIniFloat(TEXT("HitHapticScale"), 0.9f), 0.0f, 1.0f);
}

void ASaoWeaponActor::ResetHeldMotionState()
{
	HeldLagLocal = FVector::ZeroVector;
	HeldTiltLocal = FQuat::Identity;
	ChargeShakeOffsetLocal = FVector::ZeroVector;
	HitVibrationOffsetLocal = FVector::ZeroVector;
	HitVibrationTime = 0.0f;
	HitVibrationDuration = 0.0f;
	HitVibrationAmplitude = 0.0f;
	PrevHandWorldLocation = FVector::ZeroVector;
	PrevHandVelocity = FVector::ZeroVector;
	SmoothedHandVelocity = FVector::ZeroVector;
	SmoothedHandAccel = FVector::ZeroVector;
	PrevHandWorldRotation = FQuat::Identity;
	bHasPrevHandXform = false;
	PrevHeldBladeBase = FVector::ZeroVector;
	PrevHeldBladeTip = FVector::ZeroVector;
	PrevHeldBladeMid = FVector::ZeroVector;
	PrevHeldBladeQuat = FQuat::Identity;
	bHasPrevHeldBlade = false;
	PrevDesiredBladeBase = FVector::ZeroVector;
	PrevDesiredBladeTip = FVector::ZeroVector;
	bHasPrevDesiredBlade = false;
	LastHeldClampOffsetWorld = FVector::ZeroVector;
	LastPhysicalRelLocation = FVector::ZeroVector;
	LastPhysicalRelRotation = FQuat::Identity;
	bHasPhysicalRelXform = false;
	SmoothedWorldPush = FVector::ZeroVector;
	bWasWorldBlocked = false;
	SyncHeldHandClampOffset(FVector::ZeroVector);
	LastHeldBlockActor.Reset();
	LastHeldBlockPushCm = 0.0f;
	LastHeldEnemyActor.Reset();
	LastHeldEnemyDragCm = 0.0f;
}

void ASaoWeaponActor::StartHitVibration(float AmplitudeCm, float DurationSec)
{
	HitVibrationAmplitude = FMath::Max(AmplitudeCm, 0.0f);
	HitVibrationDuration = FMath::Max(DurationSec, 0.01f);
	HitVibrationTime = HitVibrationDuration;
}

void ASaoWeaponActor::PlayHeldHaptic(float Scale)
{
	if (!bHeld || Scale <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	if (AActor* OwnerActor = GetOwner())
	{
		if (USaoSkillComponent* Skills = OwnerActor->FindComponentByClass<USaoSkillComponent>())
		{
			Skills->PlayHaptic(HeldHand, FMath::Clamp(Scale, 0.0f, 1.0f));
		}
	}
}

void ASaoWeaponActor::TriggerHitFeedback(float Strength01)
{
	const float S = FMath::Clamp(Strength01, 0.0f, 1.0f);
	++HitFeedbackCount;
	StartHitVibration(HitVibrationAmplitudeCm * FMath::Lerp(0.6f, 1.0f, S), HitVibrationDurationSec);
	PlayHeldHaptic(HitHapticScale * FMath::Lerp(0.5f, 1.0f, S));
}

float ASaoWeaponActor::GetHeldLagCm() const
{
	return static_cast<float>(HeldLagLocal.Size());
}

void ASaoWeaponActor::UpdateHeldWeight(float DeltaSeconds)
{
	if (!bHeld || !bHeldWeightEnabled || !HeldComponent.IsValid() || DeltaSeconds <= KINDA_SMALL_NUMBER)
	{
		HeldLagLocal = FVector::ZeroVector;
		HeldTiltLocal = FQuat::Identity;
		return;
	}

	const FTransform HandWorld = HeldComponent->GetComponentTransform();
	const FVector HandLoc = HandWorld.GetLocation();
	const FQuat HandRot = HandWorld.GetRotation();

	if (!bHasPrevHandXform || DeltaSeconds > 0.25f)
	{
		PrevHandWorldLocation = HandLoc;
		PrevHandWorldRotation = HandRot;
		PrevHandVelocity = FVector::ZeroVector;
		SmoothedHandVelocity = FVector::ZeroVector;
		SmoothedHandAccel = FVector::ZeroVector;
		bHasPrevHandXform = true;
		HeldLagLocal = FVector::ZeroVector;
		HeldTiltLocal = FQuat::Identity;
		return;
	}

	const float StepDist = static_cast<float>(FVector::Dist(HandLoc, PrevHandWorldLocation));
	if (StepDist > 120.0f)
	{
		// Телепорт руки (например, в тесте): сбрасываем историю, чтобы не рвать пружину.
		PrevHandWorldLocation = HandLoc;
		PrevHandWorldRotation = HandRot;
		PrevHandVelocity = FVector::ZeroVector;
		SmoothedHandVelocity = FVector::ZeroVector;
		SmoothedHandAccel = FVector::ZeroVector;
		HeldLagLocal = FVector::ZeroVector;
		HeldTiltLocal = FQuat::Identity;
		bHasPrevHeldBlade = false;
		bHasPrevDesiredBlade = false;
		return;
	}

	// Сглаживаем скорость и ускорение руки: без фильтра физиологический тремор (~9.5 Гц, 0.35 см)
	// при двойном дифференцировании даёт >1g ложного ускорения и раскачивает кончик клинка.
	const FVector RawHandVel = (HandLoc - PrevHandWorldLocation) / DeltaSeconds;
	const FVector PrevSmoothedVel = SmoothedHandVelocity;
	SmoothedHandVelocity = FMath::VInterpTo(SmoothedHandVelocity, RawHandVel, DeltaSeconds, 14.0f);
	const FVector RawAccel = ((SmoothedHandVelocity - PrevSmoothedVel) / DeltaSeconds).GetClampedToMaxSize(6000.0f);
	SmoothedHandAccel = FMath::VInterpTo(SmoothedHandAccel, RawAccel, DeltaSeconds, 14.0f);

	constexpr float AccelDeadzoneCmS2 = 200.0f;
	const float AccelMag = static_cast<float>(SmoothedHandAccel.Size());
	const FVector EffectiveAccel = (AccelMag > AccelDeadzoneCmS2)
		? SmoothedHandAccel.GetSafeNormal() * (AccelMag - AccelDeadzoneCmS2)
		: FVector::ZeroVector;

	// Линейное отставание от ускорения + постоянная просадка от веса 2 кг.
	const float LagScale = HeldMassKg * HeldLagCmPerKgPerG / 1000.0f;
	FVector TargetLagWorld = -EffectiveAccel * LagScale + FVector(0.0, 0.0, -HeldMassKg * HeldDroopCmPerKg);
	TargetLagWorld = TargetLagWorld.GetClampedToMaxSize(HeldMaxLagCm);
	const FVector TargetLagLocal = HandWorld.InverseTransformVectorNoScale(TargetLagWorld);
	HeldLagLocal = FMath::VInterpTo(HeldLagLocal, TargetLagLocal, DeltaSeconds, HeldFollowRate);

	// Угловая инерция вокруг рукояти: от вращения кисти и от бокового ускорения взмаха.
	FQuat DeltaRot = HandRot * PrevHandWorldRotation.Inverse();
	DeltaRot.EnforceShortestArcWith(FQuat::Identity);
	FVector AxisWorld = FVector::UpVector;
	float AngleRad = 0.0f;
	DeltaRot.ToAxisAndAngle(AxisWorld, AngleRad);
	const float RawAngSpeed = FMath::Min(AngleRad / DeltaSeconds, 25.0f);
	const float AngSpeed = (RawAngSpeed > 0.35f) ? (RawAngSpeed - 0.35f) : 0.0f;
	const float WristTiltDeg = FMath::Clamp(AngSpeed * HeldMassKg * HeldTiltDegPerKgPerRadPerSec, 0.0f, HeldMaxTiltDeg);
	const FVector AxisLocal = HandWorld.InverseTransformVectorNoScale(AxisWorld).GetSafeNormal();

	FQuat TargetTilt = (!AxisLocal.IsNearlyZero() && WristTiltDeg > 0.01f)
		? FQuat(AxisLocal, -FMath::DegreesToRadians(WristTiltDeg))
		: FQuat::Identity;

	FVector BladeVec = BladeTipResolved - BladeBaseResolved;
	if (BladeVec.IsNearlyZero())
	{
		BladeVec = BladeTipLocal - BladeBaseLocal;
	}
	const FVector BladeDirInHand = MeshBaseRelativeRotation.Quaternion().RotateVector(BladeVec.GetSafeNormal()).GetSafeNormal();
	if (!BladeDirInHand.IsNearlyZero())
	{
		const FVector AccelLocal = HandWorld.InverseTransformVectorNoScale(EffectiveAccel);
		const FVector LateralAccel = FVector::VectorPlaneProject(AccelLocal, BladeDirInHand);
		const float LateralG = static_cast<float>(LateralAccel.Size()) / 1000.0f;
		const float SwingTiltDeg = FMath::Clamp(LateralG * HeldMassKg * HeldSwingTiltDegPerKgPerG, 0.0f, HeldMaxTiltDeg);
		if (SwingTiltDeg > 0.05f && !LateralAccel.IsNearlyZero())
		{
			const FVector WhipDir = (BladeDirInHand - LateralAccel.GetSafeNormal() * FMath::Tan(FMath::DegreesToRadians(SwingTiltDeg))).GetSafeNormal();
			if (!WhipDir.IsNearlyZero())
			{
				TargetTilt = FQuat::FindBetweenNormals(BladeDirInHand, WhipDir) * TargetTilt;
			}
		}
	}

	TargetTilt.EnforceShortestArcWith(FQuat::Identity);
	FVector TiltAxis = FVector::UpVector;
	float TiltAngle = 0.0f;
	TargetTilt.ToAxisAndAngle(TiltAxis, TiltAngle);
	const float MaxTiltRad = FMath::DegreesToRadians(HeldMaxTiltDeg);
	if (TiltAngle > MaxTiltRad && !TiltAxis.IsNearlyZero())
	{
		TargetTilt = FQuat(TiltAxis, MaxTiltRad);
	}

	HeldTiltLocal = FMath::QInterpTo(HeldTiltLocal, TargetTilt, DeltaSeconds, HeldFollowRate);

	PrevHandWorldLocation = HandLoc;
	PrevHandWorldRotation = HandRot;
	PrevHandVelocity = RawHandVel;
}

void ASaoWeaponActor::ClampHeldBlade(const FTransform& HandWorld, FVector& InOutRelativeLocation, const FQuat& RelativeRotation, float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World || !WeaponMesh)
	{
		return;
	}

	const FTransform DesiredMeshWorld = FTransform(RelativeRotation, InOutRelativeLocation, WeaponMesh->GetRelativeScale3D()) * HandWorld;
	FVector ClampedWorldLoc = DesiredMeshWorld.GetLocation();
	const FQuat WorldMeshRot = DesiredMeshWorld.GetRotation();
	const FVector WorldScale = DesiredMeshWorld.GetScale3D();

	auto ComputeBladeSpan = [&](const FVector& MeshLoc, FVector& OutBase, FVector& OutTip, FVector& OutMid, FQuat& OutCapsuleQuat, float& OutHalfLen)
	{
		const FTransform Xform(WorldMeshRot, MeshLoc, WorldScale);
		OutBase = Xform.TransformPosition(BladeBaseResolved);
		OutTip = Xform.TransformPosition(BladeTipResolved);
		OutMid = (OutBase + OutTip) * 0.5;
		const FVector Dir = (OutTip - OutBase).GetSafeNormal();
		OutCapsuleQuat = Dir.IsNearlyZero() ? WorldMeshRot : FRotationMatrix::MakeFromZ(Dir).ToQuat();
		OutHalfLen = FMath::Max(static_cast<float>(FVector::Dist(OutBase, OutTip)) * 0.5f, HeldBladeRadiusCm + 1.0f);
	};

	FVector DesiredBase, DesiredTip, DesiredMid;
	FQuat BladeQuat;
	float HalfLen = 40.0f;
	ComputeBladeSpan(ClampedWorldLoc, DesiredBase, DesiredTip, DesiredMid, BladeQuat, HalfLen);

	if (!bHasPrevHeldBlade || FVector::Dist(PrevHeldBladeMid, DesiredMid) > 120.0)
	{
		PrevHeldBladeBase = DesiredBase;
		PrevHeldBladeTip = DesiredTip;
		PrevHeldBladeMid = DesiredMid;
		PrevHeldBladeQuat = BladeQuat;
		bHasPrevHeldBlade = true;
	}
	if (!bHasPrevDesiredBlade || FVector::Dist(PrevDesiredBladeTip, DesiredTip) > 120.0)
	{
		PrevDesiredBladeBase = DesiredBase;
		PrevDesiredBladeTip = DesiredTip;
		bHasPrevDesiredBlade = true;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(SaoHeldBladeCollision), false, this);
	if (AActor* OwnerActor = GetOwner())
	{
		Params.AddIgnoredActor(OwnerActor);
	}

	const FCollisionShape BladeCapsule = FCollisionShape::MakeCapsule(HeldBladeRadiusCm, HalfLen);

	// 1) Противники: 25% коллизия — клинок чувствует сопротивление тела, но проходит насквозь.
	LastHeldEnemyDragCm = 0.0f;
	if (EnemyCollisionFactor > KINDA_SMALL_NUMBER)
	{
		TArray<FOverlapResult> EnemyOverlaps;
		World->OverlapMultiByObjectType(EnemyOverlaps, DesiredMid, BladeQuat,
			FCollisionObjectQueryParams(ECC_Pawn), BladeCapsule, Params);

		FVector EnemyPush = FVector::ZeroVector;
		for (const FOverlapResult& Overlap : EnemyOverlaps)
		{
			UPrimitiveComponent* Comp = Overlap.GetComponent();
			AActor* Actor = Overlap.GetActor();
			if (!Comp || !IsLivingEnemyActor(Actor, this, GetOwner()))
			{
				continue;
			}
			FMTDResult MTD;
			if (Comp->ComputePenetration(MTD, BladeCapsule, DesiredMid, BladeQuat) && MTD.Distance > 0.01f)
			{
				EnemyPush += MTD.Direction * (MTD.Distance * EnemyCollisionFactor);
				LastHeldEnemyActor = Actor->GetName();
			}
		}

		if (EnemyOverlaps.Num() == 0 && FVector::DistSquared(PrevHeldBladeMid, DesiredMid) > 1.0)
		{
			TArray<FHitResult> EnemyHits;
			World->SweepMultiByObjectType(EnemyHits, PrevHeldBladeMid, DesiredMid, BladeQuat,
				FCollisionObjectQueryParams(ECC_Pawn), BladeCapsule, Params);
			for (const FHitResult& Hit : EnemyHits)
			{
				if (Hit.bBlockingHit && IsLivingEnemyActor(Hit.GetActor(), this, GetOwner()))
				{
					const float Depth = Hit.bStartPenetrating
						? Hit.PenetrationDepth
						: FMath::Max(0.0f, -static_cast<float>(FVector::DotProduct(DesiredMid - Hit.Location, Hit.Normal)));
					if (Depth > 0.01f)
					{
						EnemyPush += Hit.Normal * (Depth * EnemyCollisionFactor);
						LastHeldEnemyActor = Hit.GetActor()->GetName();
					}
					break;
				}
			}
		}

		EnemyPush = EnemyPush.GetClampedToMaxSize(25.0f);
		ClampedWorldLoc += EnemyPush;
		LastHeldEnemyDragCm = static_cast<float>(EnemyPush.Size());
	}

	// 2) Мир (лавки, столы, стены, пол): 100% коллизия — клинок не проходит насквозь.
	LastHeldBlockPushCm = 0.0f;
	if (HeldWorldCollisionFactor > KINDA_SMALL_NUMBER)
	{
		FCollisionObjectQueryParams WorldObjParams;
		WorldObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
		WorldObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
		WorldObjParams.AddObjectTypesToQuery(ECC_PhysicsBody);
		WorldObjParams.AddObjectTypesToQuery(ECC_Destructible);

		FVector TestBase, TestTip, TestMid;
		ComputeBladeSpan(ClampedWorldLoc, TestBase, TestTip, TestMid, BladeQuat, HalfLen);

		FVector TotalWorldPush = FVector::ZeroVector;
		USaoShieldGuardComponent* BlockedShield = nullptr;
		FVector BlockedShieldPoint = FVector::ZeroVector;
		float BlockedShieldSpeedMps = 0.0f;

		auto AccumulatePush = [&](const FVector& PushVec, const AActor* HitActor, UPrimitiveComponent* HitComp,
			const FVector& ImpactPoint, float ImpactSpeedMps)
		{
			if (USaoShieldGuardComponent* Guard = Cast<USaoShieldGuardComponent>(HitComp))
			{
				if (!BlockedShield || ImpactSpeedMps > BlockedShieldSpeedMps)
				{
					BlockedShield = Guard;
					BlockedShieldPoint = ImpactPoint;
					BlockedShieldSpeedMps = ImpactSpeedMps;
				}
			}

			const float PushLen = static_cast<float>(PushVec.Size());
			if (PushLen <= 0.01f)
			{
				return;
			}
			const FVector PushDir = PushVec / PushLen;
			const float AlreadyAlong = static_cast<float>(FVector::DotProduct(TotalWorldPush, PushDir));
			if (PushLen > AlreadyAlong)
			{
				TotalWorldPush += PushDir * (PushLen - AlreadyAlong);
				if (HitActor)
				{
					LastHeldBlockActor = HitActor->GetName();
				}
			}
		};

		// 2a) Свип 5 точек вдоль клинка от прошлого кадра к текущему: ловит тонкие доски лавок.
		static constexpr float SampleFractions[] = { 0.12f, 0.34f, 0.56f, 0.78f, 1.00f };
		const FCollisionShape ProbeSphere = FCollisionShape::MakeSphere(HeldBladeRadiusCm);
		// Скорость удара считаем по желаемому (незажатому) ходу клинка: иначе удержание у щита
		// на месте даёт Dist(DesiredTip, ClampedPrevTip)/dt > 100 м/с и ложный бесконечный отскок.
		const float HeldTipSpeedMps = (DeltaSeconds > KINDA_SMALL_NUMBER && bHasPrevDesiredBlade)
			? static_cast<float>(FVector::Dist(DesiredTip, PrevDesiredBladeTip) / DeltaSeconds / 100.0)
			: 0.0f;
		TArray<FHitResult> Hits;
		for (const float T : SampleFractions)
		{
			const FVector P0 = FMath::Lerp(PrevHeldBladeBase, PrevHeldBladeTip, T);
			const FVector P1 = FMath::Lerp(TestBase, TestTip, T);
			if (FVector::DistSquared(P0, P1) <= 0.01)
			{
				continue;
			}
			const FVector DesiredP0 = FMath::Lerp(PrevDesiredBladeBase, PrevDesiredBladeTip, T);
			const FVector DesiredP1 = FMath::Lerp(DesiredBase, DesiredTip, T);
			const float SampleSpeedMps = (DeltaSeconds > KINDA_SMALL_NUMBER && bHasPrevDesiredBlade)
				? static_cast<float>(FVector::Dist(DesiredP1, DesiredP0) / DeltaSeconds / 100.0)
				: HeldTipSpeedMps;
			Hits.Reset();
			World->SweepMultiByObjectType(Hits, P0, P1, FQuat::Identity, WorldObjParams, ProbeSphere, Params);
			for (const FHitResult& Hit : Hits)
			{
				if (!Hit.bBlockingHit || !IsWorldBlockerComponent(Hit.GetComponent(), this, GetOwner()))
				{
					continue;
				}
				const FVector HitPoint = (!Hit.bStartPenetrating && !Hit.ImpactPoint.IsNearlyZero())
					? FVector(Hit.ImpactPoint)
					: FMath::ClosestPointOnSegment(Hit.GetComponent()->GetComponentLocation(), TestBase, TestTip);
				if (!Hit.bStartPenetrating)
				{
					const float Depth = -static_cast<float>(FVector::DotProduct(P1 - Hit.Location, Hit.Normal));
					if (Depth > 0.0f)
					{
						AccumulatePush(Hit.Normal * (Depth + 0.15f), Hit.GetActor(), Hit.GetComponent(),
							HitPoint, FMath::Max(SampleSpeedMps, HeldTipSpeedMps));
					}
				}
				else if (Hit.PenetrationDepth > 0.0f)
				{
					AccumulatePush(Hit.Normal * (Hit.PenetrationDepth + 0.15f), Hit.GetActor(), Hit.GetComponent(),
						HitPoint, FMath::Max(SampleSpeedMps, HeldTipSpeedMps));
				}
				break;
			}
		}

		// 2b) Свип вдоль самого лезвия (от гарды к кончику): если кончик воткнулся в стол/лавку/стену,
		// выталкиваем по нормали передней грани, а не подбрасываем вверх через ComputePenetration.
		ComputeBladeSpan(ClampedWorldLoc + TotalWorldPush, TestBase, TestTip, TestMid, BladeQuat, HalfLen);
		if (FVector::DistSquared(TestBase, TestTip) > 1.0)
		{
			Hits.Reset();
			World->SweepMultiByObjectType(Hits, TestBase, TestTip, FQuat::Identity, WorldObjParams, ProbeSphere, Params);
			for (const FHitResult& Hit : Hits)
			{
				if (!Hit.bBlockingHit || !IsWorldBlockerComponent(Hit.GetComponent(), this, GetOwner()))
				{
					continue;
				}
				const FVector HitPoint = (!Hit.bStartPenetrating && !Hit.ImpactPoint.IsNearlyZero())
					? FVector(Hit.ImpactPoint)
					: FMath::ClosestPointOnSegment(Hit.GetComponent()->GetComponentLocation(), TestBase, TestTip);
				if (!Hit.bStartPenetrating)
				{
					const float TipPast = -static_cast<float>(FVector::DotProduct(TestTip - Hit.Location, Hit.Normal));
					if (TipPast > 0.0f)
					{
						// Защита от ложного вылета на кромках тонкого щита/коробки: если гарда сбоку
						// от щита, а лезвие слегка задело боковой торец, TipPast по нормали торца
						// даёт 50+ см при реальном входе < 1 см. Принимаем выталкивание по нормали грани,
						// только когда клинок действительно сместился внутрь этой грани с прошлого кадра
						// (иначе минимальное разделение даёт 2c ComputePenetration).
						bool bAllowAxialPush = false;
						if (bHasPrevHeldBlade)
						{
							const float BaseInward = -static_cast<float>(FVector::DotProduct(TestBase - PrevHeldBladeBase, Hit.Normal));
							const float TipInward = -static_cast<float>(FVector::DotProduct(TestTip - PrevHeldBladeTip, Hit.Normal));
							const float MaxInwardCm = FMath::Max(0.0f, FMath::Max(BaseInward, TipInward));
							bAllowAxialPush = (TipPast <= MaxInwardCm + HeldBladeRadiusCm);
						}
						if (bAllowAxialPush)
						{
							AccumulatePush(Hit.Normal * (TipPast + 0.15f), Hit.GetActor(), Hit.GetComponent(),
								HitPoint, HeldTipSpeedMps);
						}
					}
				}
				else if (Hit.PenetrationDepth > 0.0f)
				{
					AccumulatePush(Hit.Normal * (Hit.PenetrationDepth + 0.15f), Hit.GetActor(), Hit.GetComponent(),
						HitPoint, HeldTipSpeedMps);
				}
				break;
			}
		}

		// 2c) Проверка проникновения в текущей позе (ловит поворот кисти и боковое касание).
		ComputeBladeSpan(ClampedWorldLoc + TotalWorldPush, TestBase, TestTip, TestMid, BladeQuat, HalfLen);
		TArray<FOverlapResult> WorldOverlaps;
		World->OverlapMultiByObjectType(WorldOverlaps, TestMid, BladeQuat, WorldObjParams, BladeCapsule, Params);
		for (const FOverlapResult& Overlap : WorldOverlaps)
		{
			UPrimitiveComponent* Comp = Overlap.GetComponent();
			if (!IsWorldBlockerComponent(Comp, this, GetOwner()))
			{
				continue;
			}
			FMTDResult MTD;
			if (Comp->ComputePenetration(MTD, BladeCapsule, TestMid, BladeQuat) && MTD.Distance > 0.01f)
			{
				const FVector OverlapPoint = FMath::ClosestPointOnSegment(Comp->GetComponentLocation(), TestBase, TestTip);
				AccumulatePush(MTD.Direction * (MTD.Distance + 0.15f), Overlap.GetActor(), Comp,
					OverlapPoint, HeldTipSpeedMps);
			}
		}

		TotalWorldPush *= HeldWorldCollisionFactor;
		TotalWorldPush = TotalWorldPush.GetClampedToMaxSize(FMath::Max(BladeLength, 40.0f) + 25.0f);

		// Вход в препятствие останавливаем мгновенно (100%), а при сходе с края
		// возвращаем клинок плавно, чтобы не было телепорт-скачка скорости.
		const float RawPushLen = static_cast<float>(TotalWorldPush.Size());
		if (RawPushLen > 0.01f)
		{
			const FVector PushDir = TotalWorldPush / RawPushLen;
			const float CurAlong = static_cast<float>(FVector::DotProduct(SmoothedWorldPush, PushDir));
			const float NextAlong = (RawPushLen >= CurAlong)
				? RawPushLen
				: FMath::FInterpTo(CurAlong, RawPushLen, DeltaSeconds, 20.0f);
			const FVector Perp = SmoothedWorldPush - PushDir * CurAlong;
			const FVector DecayedPerp = FMath::VInterpTo(Perp, FVector::ZeroVector, DeltaSeconds, 20.0f);
			SmoothedWorldPush = PushDir * NextAlong + DecayedPerp;
		}
		else
		{
			SmoothedWorldPush = FMath::VInterpTo(SmoothedWorldPush, FVector::ZeroVector, DeltaSeconds, 20.0f);
		}

		ClampedWorldLoc += SmoothedWorldPush;
		LastHeldBlockPushCm = RawPushLen;

		if (BlockedShield && RawPushLen > 0.05f)
		{
			BlockedShield->HandleBlockedBladeImpact(this, BlockedShieldPoint, BlockedShieldSpeedMps);
		}

		if (LastHeldBlockPushCm > 0.2f && !bWasWorldBlocked)
		{
			PlayHeldHaptic(0.25f);

			// Клинок стукнул по столу/стене — тихий металлический стук в точке меша.
			if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
			{
				Audio->PlaySfxAt(ESaoSound::BladeTap,
					WeaponMesh ? WeaponMesh->GetComponentLocation() : GetActorLocation(),
					FMath::Clamp(LastHeldBlockPushCm / 3.0f, 0.25f, 0.7f));
			}
		}
		bWasWorldBlocked = (LastHeldBlockPushCm > 0.2f);
	}
	else
	{
		SmoothedWorldPush = FVector::ZeroVector;
	}

	// Сохраняем позу ДО вибрации, чтобы вибрация не раскачивала свип столкновений.
	ComputeBladeSpan(ClampedWorldLoc, PrevHeldBladeBase, PrevHeldBladeTip, PrevHeldBladeMid, PrevHeldBladeQuat, HalfLen);
	bHasPrevHeldBlade = true;
	PrevDesiredBladeBase = DesiredBase;
	PrevDesiredBladeTip = DesiredTip;
	bHasPrevDesiredBlade = true;
	LastHeldClampOffsetWorld = ClampedWorldLoc - DesiredMeshWorld.GetLocation();

	InOutRelativeLocation = HandWorld.InverseTransformPosition(ClampedWorldLoc);
}

void ASaoWeaponActor::RefreshMeshTransform(float DeltaSeconds)
{
	if (!WeaponMesh)
	{
		return;
	}

	// Свободный меч двигает физика: относительный трансформ трогать нельзя, иначе
	// каждый кадр возвращал бы тело в точку спавна — меч «зависал» в воздухе и никогда
	// не долетал до стола (проверено в игре: локация стояла, скорость росла).
	if (WeaponMesh->IsSimulatingPhysics())
	{
		return;
	}

	// 0) Отскок после парирования: гаснущее смещение из системы крепления.
	if (ClashRecoilTime > 0.0f)
	{
		ClashRecoilTime = FMath::Max(0.0f, ClashRecoilTime - DeltaSeconds);
		const float Alpha = (ClashRecoilDuration > KINDA_SMALL_NUMBER)
			? (ClashRecoilTime / ClashRecoilDuration) : 0.0f;
		ClashRecoilOffsetLocal = ClashRecoilDirLocal * (ClashRecoilStrengthCm * Alpha * Alpha);
	}
	else
	{
		ClashRecoilOffsetLocal = FVector::ZeroVector;
	}

	// 1) Вибрация клинка при попадании по противнику.
	if (HitVibrationTime > 0.0f)
	{
		HitVibrationTime = FMath::Max(0.0f, HitVibrationTime - DeltaSeconds);
		HitVibrationPhase += DeltaSeconds;
		const float Decay = (HitVibrationDuration > KINDA_SMALL_NUMBER) ? (HitVibrationTime / HitVibrationDuration) : 0.0f;
		const float Amp = HitVibrationAmplitude * Decay;
		const float Omega = 2.0f * PI * HitVibrationFrequencyHz;
		HitVibrationOffsetLocal = FVector(
			FMath::Sin(HitVibrationPhase * Omega * 0.71f) * Amp * 0.4f,
			FMath::Sin(HitVibrationPhase * Omega) * Amp,
			FMath::Cos(HitVibrationPhase * Omega * 1.23f) * Amp * 0.8f);
	}
	else
	{
		HitVibrationOffsetLocal = FVector::ZeroVector;
	}

	// 2) Дрожь заряда скилла.
	const float ChargeAmount = ChargeShakeAmplitude * FMath::Clamp(Ignition, 0.0f, 1.0f);
	if (ChargeAmount > KINDA_SMALL_NUMBER)
	{
		ShakeTime += DeltaSeconds;
		const float Omega = 2.0f * PI * ChargeShakeFrequency;
		ChargeShakeOffsetLocal = FVector(
			FMath::Sin(ShakeTime * Omega) * ChargeAmount,
			FMath::Sin(ShakeTime * Omega * 1.37f + 1.1f) * ChargeAmount * 0.8f,
			FMath::Sin(ShakeTime * Omega * 0.73f + 2.3f) * ChargeAmount * 0.6f);
	}
	else
	{
		ChargeShakeOffsetLocal = FVector::ZeroVector;
	}

	if (bHeld && HeldComponent.IsValid())
	{
		UpdateHeldWeight(DeltaSeconds);

		const FQuat BaseRot = MeshBaseRelativeRotation.Quaternion();
		const FQuat TiltedRot = bHeldWeightEnabled ? (HeldTiltLocal * BaseRot) : BaseRot;
		const FVector ScaledGrip = GripPointLocal * WeaponMesh->GetRelativeScale3D();
		const FVector GripPivotOffset = BaseRot.RotateVector(ScaledGrip) - TiltedRot.RotateVector(ScaledGrip);
		FVector TargetRelLoc = MeshBaseRelativeLocation + GripPivotOffset + (bHeldWeightEnabled ? HeldLagLocal : FVector::ZeroVector);

		ClampHeldBlade(HeldComponent->GetComponentTransform(), TargetRelLoc, TiltedRot, DeltaSeconds);

		const FVector RecoilWorld = ClashRecoilOffsetLocal.IsNearlyZero()
			? FVector::ZeroVector
			: HeldComponent->GetComponentTransform().TransformVector(ClashRecoilOffsetLocal);
		SyncHeldHandClampOffset(LastHeldClampOffsetWorld + RecoilWorld);

		LastPhysicalRelLocation = TargetRelLoc;
		LastPhysicalRelRotation = TiltedRot;
		bHasPhysicalRelXform = true;

		TargetRelLoc += ChargeShakeOffsetLocal + HitVibrationOffsetLocal + ClashRecoilOffsetLocal;
		WeaponMesh->SetRelativeLocationAndRotation(TargetRelLoc, TiltedRot.Rotator());
		return;
	}

	const FVector TargetLoc = MeshBaseRelativeLocation + ChargeShakeOffsetLocal + HitVibrationOffsetLocal
		+ ClashRecoilOffsetLocal;
	if (!WeaponMesh->GetRelativeLocation().Equals(TargetLoc, 0.01))
	{
		WeaponMesh->SetRelativeLocation(TargetLoc);
	}
}

// ----------------------------------------------------------------------- хитбокс

void ASaoWeaponActor::SetHitboxWidthScale(float Scale)
{
	HitboxWidthScale = FMath::Max(Scale, 0.01f);
	ApplyHitboxShape();
}

float ASaoWeaponActor::GetCurrentHitboxHalfWidth() const
{
	return HitboxHalfWidth * HitboxWidthScale;
}

void ASaoWeaponActor::ForceDamageEnabled(bool bEnabled)
{
	bDamageForced = bEnabled;
}

void ASaoWeaponActor::ApplyGripTransform(const FVector& Location, const FRotator& Rotation)
{
	if (!WeaponMesh)
	{
		return;
	}

	MeshBaseRelativeLocation = Location;
	MeshBaseRelativeRotation = Rotation;
	WeaponMesh->SetRelativeLocation(Location);
	WeaponMesh->SetRelativeRotation(Rotation);
}

FQuat ASaoWeaponActor::GetGripAlignmentQuat() const
{
	// Клинок в локальных координатах меша: от гарды к кончику. Меши приходят с наклоном
	// и пивотом где попало (у Kirito sword 2 клинок в локальной системе завален на ~20°),
	// поэтому ориентацию не задаём углами в ini, а считаем из самих точек лезвия.
	FVector BladeVec = bUseExplicitBladePoints
		? (BladeTipLocal - BladeBaseLocal)
		: (BladeTipResolved - BladeBaseResolved);
	if (BladeVec.IsNearlyZero())
	{
		BladeVec = BladeTipLocal - BladeBaseLocal;
	}
	const FVector BladeDir = BladeVec.GetSafeNormal();
	if (BladeDir.IsNearlyZero())
	{
		return FQuat::Identity;
	}

	// Ширина клинка (в локальной системе меча — ось X) и нормаль плоскости клинка.
	FVector MeshWidthAxis = FVector::CrossProduct(BladeDir, FVector::UpVector).GetSafeNormal();
	if (MeshWidthAxis.IsNearlyZero())
	{
		// Вертикальные мечи (AnnealBlade, Elucidator и др. из assetgen): клинок вдоль +Z,
		// поэтому Cross(BladeDir, UpVector) == 0. Берём более широкую поперечную ось bbox
		// (у всех мечей assetgen гарда по X, толщина клинка по Y).
		FVector Candidate = FVector::ForwardVector;
		if (WeaponMesh)
		{
			if (const UStaticMesh* Mesh = WeaponMesh->GetStaticMesh())
			{
				const FVector Extent = Mesh->GetBoundingBox().GetExtent();
				if (Extent.Y > Extent.X)
				{
					Candidate = FVector::RightVector;
				}
			}
		}
		MeshWidthAxis = FVector::VectorPlaneProject(Candidate, BladeDir).GetSafeNormal();
		if (MeshWidthAxis.IsNearlyZero())
		{
			MeshWidthAxis = FVector::ForwardVector;
		}
	}

	const FVector FlatNormal = FVector::CrossProduct(BladeDir, MeshWidthAxis).GetSafeNormal();

	// Поворот «меш -> кадр оружия»: клинок в +X, плоскость клинка горизонтально (+Z).
	// Без фиксированной плоскости клинок вставал бы на ребро, и на стол ложился бы ребром.
	return FRotationMatrix::MakeFromZX(FlatNormal, BladeDir).ToQuat().Inverse();
}

FTransform ASaoWeaponActor::MakeActorTransformForFrame(const FTransform& Frame) const
{
	if (!WeaponMesh)
	{
		return Frame;
	}

	const FQuat Align = GetGripAlignmentQuat();
	const FQuat ActorRot = Frame.GetRotation() * Align;

	// Рукоять (GripPointLocal) должна попасть ровно в точку кадра: тогда меч вращается
	// в руке вокруг рукояти, а не вокруг пивота, который в чужом FBX где попало.
	const FVector ScaledGrip = GripPointLocal * WeaponMesh->GetRelativeScale3D();
	const FVector ActorLoc = Frame.GetLocation() - ActorRot.RotateVector(ScaledGrip);

	return FTransform(ActorRot, ActorLoc, WeaponMesh->GetRelativeScale3D());
}

FTransform ASaoWeaponActor::GetWeaponFrameWorld() const
{
	const FQuat Align = GetGripAlignmentQuat();
	const FQuat FrameRot = GetActorQuat() * Align.Inverse();
	return FTransform(FrameRot, GetGripPointWorld());
}

float ASaoWeaponActor::GetGripToBladeBaseDistanceCm() const
{
	const float Dist = static_cast<float>(FVector::Dist(GetGripPointWorld(), GetBladeBaseWorld()));
	return (Dist > 1.0f) ? Dist : 17.5f;
}

void ASaoWeaponActor::HandleWeaponMeshHit(UPrimitiveComponent* HitComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	if (bHeld || !WeaponMesh || !WeaponMesh->IsSimulatingPhysics())
	{
		return;
	}

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const float Speed = static_cast<float>(WeaponMesh->GetPhysicsLinearVelocity().Size());
	if (Speed < 120.0f || Now < NextWeaponClatterTime)
	{
		return;
	}
	NextWeaponClatterTime = Now + 0.18;

	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfxAt(ESaoSound::WeaponDrop, Hit.ImpactPoint,
			FMath::Clamp(Speed / 900.0f, 0.35f, 1.0f));
	}
}

void ASaoWeaponActor::SetFreePhysics(bool bEnable)
{
	if (!WeaponMesh || bHeld)
	{
		return;
	}

	if (bEnable && InventoryItem && InventoryItem->IsInInventory())
	{
		// Предмет в инвентаре не должен снова стать физическим телом в мире.
		return;
	}

	if (bEnable)
	{
		// PhysicsActor = BlockAll + симуляция: меч падает, лежит на столе, его можно толкнуть.
		WeaponMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		WeaponMesh->SetCollisionProfileName(TEXT("PhysicsActor"));
		WeaponMesh->SetSimulatePhysics(true);
		WeaponMesh->SetEnableGravity(true);
		WeaponMesh->SetMassOverrideInKg(NAME_None, ReadIniFloat(TEXT("WeaponMassKg"), 2.0f), true);
		WeaponMesh->SetLinearDamping(ReadIniFloat(TEXT("FreeLinearDamping"), 0.4f));
		WeaponMesh->SetAngularDamping(ReadIniFloat(TEXT("FreeAngularDamping"), 2.0f));
		WeaponMesh->SetNotifyRigidBodyCollision(true);
		WeaponMesh->OnComponentHit.AddUniqueDynamic(this, &ASaoWeaponActor::HandleWeaponMeshHit);

		UE_LOG(LogSaoWeapon, Log, TEXT("Меч свободен: физика включена (масса %.1f кг)"),
			ReadIniFloat(TEXT("WeaponMassKg"), 2.0f));
	}
	else
	{
		// В руке физика выключена полностью: иначе привязка к контроллеру дерётся с
		// симуляцией, а коробка хитбокса толкает цели вместо нанесения урона.
		WeaponMesh->SetSimulatePhysics(false);
		WeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

		UE_LOG(LogSaoWeapon, Log, TEXT("Меч в руке: физика выключена"));
	}
}

bool ASaoWeaponActor::IsFreePhysics() const
{
	return WeaponMesh && WeaponMesh->IsSimulatingPhysics();
}

bool ASaoWeaponActor::TryGrabWith(USceneComponent* HandComponent, EControllerHand Hand)
{
	if (!HandComponent || bHeld)
	{
		return false;
	}

	// Припаркованный в инвентаре меч нельзя взять: иначе скрытый актор снова окажется в руке.
	if ((InventoryItem && InventoryItem->IsInInventory()) || IsHidden())
	{
		return false;
	}

	// Сначала гасим физику: привязать симулирующий компонент к контроллеру нельзя.
	WeaponMesh->SetSimulatePhysics(false);
	WeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	if (bTwoHanded)
	{
		const FTransform CurMeshWorld = WeaponMesh ? WeaponMesh->GetComponentTransform() : GetActorTransform();
		const FVector StartWorld = CurMeshWorld.TransformPosition(HandleStartLocal);
		const FVector EndWorld = CurMeshWorld.TransformPosition(HandleEndLocal);
		const FVector HandWorldLoc = HandComponent->GetComponentLocation();
		const FVector ClosestWorld = FMath::ClosestPointOnSegment(HandWorldLoc, StartWorld, EndWorld);
		if (FVector::Dist(HandWorldLoc, ClosestWorld) <= 45.0f)
		{
			const FVector ClosestLocal = CurMeshWorld.InverseTransformPosition(ClosestWorld);
			GripPointLocal = ClampPointToHandleLocal(ClosestLocal, 3.0f);
		}
		else
		{
			GripPointLocal = DefaultGripPointLocal;
		}
	}
	else
	{
		GripPointLocal = DefaultGripPointLocal;
	}

	bHeld = true;
	HeldHand = Hand;
	HeldComponent = HandComponent;

	if (ReadIniBool(TEXT("SnapGripOnGrab"), true))
	{
		// «Нормальный хват»: меч встаёт в кулак — рукоять в пальцах, клинок смотрит
		// из руки вперёд. Офсеты из ini заданы под правую руку и зеркалятся для левой;
		// MakeActorTransformForFrame добавляет выравнивание меша и точку рукояти.
		AttachToComponent(HandComponent, FAttachmentTransformRules::SnapToTargetNotIncludingScale);

		const FTransform RelativeXform = MakeActorTransformForFrame(ReadHeldSnapFrame(Hand));
		SetActorRelativeLocation(RelativeXform.GetLocation());
		SetActorRelativeRotation(RelativeXform.GetRotation());
	}
	else
	{
		// KeepWorldTransform: меч не прыгает в руку, а остаётся там, где его взяли,
		// и дальше едет вместе с контроллером. Так хват читается как настоящий.
		AttachToComponent(HandComponent, FAttachmentTransformRules::KeepWorldTransform);
	}

	// После динамического attach относительный трансформ изменился — кэш базы надо обновить,
	// иначе и дрожь, и замеры продолжат жить по старому офсету (шлейф уезжает от клинка).
	SyncMeshBaseFromComponent();
	ResetHeldMotionState();

	UE_LOG(LogSaoWeapon, Log, TEXT("Меч взят: рука %s (вес %.1f кг)"),
		Hand == EControllerHand::Left ? TEXT("левая") : TEXT("правая"), HeldMassKg);
	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfx(ESaoSound::GrabWeapon, 0.9f);
	}
	return true;
}

void ASaoWeaponActor::ReleaseGrab()
{
	if (!bHeld)
	{
		return;
	}

	const FVector ThrowVelocity = bHasPrevHandXform ? PrevHandVelocity : FVector::ZeroVector;

	ReleaseSecondaryGrab();
	GripPointLocal = DefaultGripPointLocal;
	SyncHeldHandClampOffset(FVector::ZeroVector);

	bHeld = false;
	HeldComponent = nullptr;
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	SyncMeshBaseFromComponent();
	ResetHeldMotionState();

	UE_LOG(LogSaoWeapon, Log, TEXT("Меч выпущен: снова свободный объект"));

	// Отпускание — тоже событие: кожа рукавицы/рукоять, но тише хвата.
	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfx(ESaoSound::GrabWeapon, 0.55f);
	}

	// Выпущенный меч падает и лежит — это и есть «с физикой».
	if (ReadIniBool(TEXT("PhysicsWhenFree"), true))
	{
		SetFreePhysics(true);
		const float Speed = static_cast<float>(ThrowVelocity.Size());
		if (WeaponMesh && WeaponMesh->IsSimulatingPhysics() && Speed > 20.0f && Speed < 2000.0f)
		{
			WeaponMesh->SetPhysicsLinearVelocity(ThrowVelocity);
		}
	}
}


FVector ASaoWeaponActor::GetGripPointWorld() const
{
	// Точка хвата — по фактическому мешу: игрок тянется туда, где видит рукоять.
	return (WeaponMesh ? WeaponMesh->GetComponentTransform() : GetActorTransform()).TransformPosition(GripPointLocal);
}

FTransform ASaoWeaponActor::GetSteadyMeshTransformInHand() const
{
	const FVector Scale = WeaponMesh ? WeaponMesh->GetRelativeScale3D() : FVector::OneVector;
	const float DroopZ = (bHeld && bHeldWeightEnabled) ? (-HeldMassKg * HeldDroopCmPerKg) : 0.0f;
	return FTransform(MeshBaseRelativeRotation, MeshBaseRelativeLocation + FVector(0.0, 0.0, DroopZ), Scale);
}

float ASaoWeaponActor::GetHandleRadiusWorldCm() const
{
	const FVector Scale = WeaponMesh ? WeaponMesh->GetRelativeScale3D() : FVector::OneVector;
	const float AvgScale = FMath::Max(static_cast<float>((FMath::Abs(Scale.X) + FMath::Abs(Scale.Y)) * 0.5), 0.01f);
	return FMath::Clamp(HandleRadiusCm * AvgScale, 0.8f, 4.5f);
}

bool ASaoWeaponActor::GetHandleSegmentInHand(FVector& OutStartHand, FVector& OutEndHand, float& OutRadiusWorldCm) const
{
	if (!WeaponMesh)
	{
		return false;
	}

	const FTransform SteadyHand = GetSteadyMeshTransformInHand();
	OutStartHand = SteadyHand.TransformPosition(HandleStartLocal);
	OutEndHand = SteadyHand.TransformPosition(HandleEndLocal);
	OutRadiusWorldCm = GetHandleRadiusWorldCm();
	return true;
}

FVector ASaoWeaponActor::ClampPointToHandleLocal(const FVector& LocalPoint, float EndClearanceCm) const
{
	const FVector Axis = HandleEndLocal - HandleStartLocal;
	const float Len = static_cast<float>(Axis.Size());
	if (Len <= KINDA_SMALL_NUMBER)
	{
		return DefaultGripPointLocal;
	}

	const FVector Dir = Axis / Len;
	const float Proj = static_cast<float>(FVector::DotProduct(LocalPoint - HandleStartLocal, Dir));
	const float Scale = WeaponMesh ? static_cast<float>((Dir * WeaponMesh->GetRelativeScale3D()).Size()) : 1.0f;
	const float MarginLocal = EndClearanceCm / FMath::Max(Scale, 0.01f);
	const float SafeMargin = FMath::Min(MarginLocal, Len * 0.45f);
	const float Clamped = FMath::Clamp(Proj, SafeMargin, Len - SafeMargin);
	return HandleStartLocal + Dir * Clamped;
}

FVector ASaoWeaponActor::GetClosestPointOnHandleWorld(const FVector& WorldPoint, float EndClearanceCm) const
{
	const FTransform MeshWorld = WeaponMesh ? WeaponMesh->GetComponentTransform() : GetActorTransform();
	const FVector LocalPt = MeshWorld.InverseTransformPosition(WorldPoint);
	return MeshWorld.TransformPosition(ClampPointToHandleLocal(LocalPt, EndClearanceCm));
}

bool ASaoWeaponActor::TrySecondaryGrabWith(USceneComponent* HandComponent, EControllerHand Hand)
{
	if (!bHeld || !bTwoHanded || !HandComponent || Hand == HeldHand || bSecondaryHeld)
	{
		return false;
	}

	const FTransform MeshWorld = WeaponMesh ? WeaponMesh->GetComponentTransform() : GetActorTransform();
	const FVector ClosestLocal = ClampPointToHandleLocal(
		MeshWorld.InverseTransformPosition(HandComponent->GetComponentLocation()), 2.5f);

	// Разносим две руки вдоль оси рукояти, чтобы кисти не наезжали друг на друга.
	const FVector Axis = HandleEndLocal - HandleStartLocal;
	const float Len = static_cast<float>(Axis.Size());
	if (Len <= 12.0f)
	{
		return false;
	}

	const FVector Dir = Axis / Len;
	const float PrimaryProj = static_cast<float>(FVector::DotProduct(GripPointLocal - HandleStartLocal, Dir));
	float SecondaryProj = static_cast<float>(FVector::DotProduct(ClosestLocal - HandleStartLocal, Dir));
	constexpr float MinHandSpacingCm = 11.0f;
	if (FMath::Abs(SecondaryProj - PrimaryProj) < MinHandSpacingCm)
	{
		const float DownTarget = PrimaryProj - MinHandSpacingCm;
		const float UpTarget = PrimaryProj + MinHandSpacingCm;
		SecondaryProj = (DownTarget >= 2.5f) ? DownTarget : FMath::Min(UpTarget, Len - 2.5f);
	}

	SecondaryGripPointLocal = HandleStartLocal + Dir * FMath::Clamp(SecondaryProj, 2.5f, Len - 2.5f);
	SecondaryHand = Hand;
	SecondaryHandComponent = HandComponent;
	bSecondaryHeld = true;
	return true;
}

void ASaoWeaponActor::ReleaseSecondaryGrab()
{
	bSecondaryHeld = false;
	SecondaryHandComponent.Reset();
	SecondaryGripPointLocal = FVector::ZeroVector;
}

FVector ASaoWeaponActor::GetSecondaryGripPointWorld() const
{
	if (!bSecondaryHeld)
	{
		return GetGripPointWorld();
	}
	return (WeaponMesh ? WeaponMesh->GetComponentTransform() : GetActorTransform()).TransformPosition(SecondaryGripPointLocal);
}

void ASaoWeaponActor::PlaceAtRest(const FTransform& WorldTransform)
{
	if (bHeld)
	{
		return;
	}

	// Телепорт симулирующего тела: гасим симуляцию на время переноса, иначе физика
	// вернёт меч на прежнее место (или швырнёт его из старой точки с накопленной скоростью).
	const bool bWasSimulating = WeaponMesh && WeaponMesh->IsSimulatingPhysics();
	if (bWasSimulating)
	{
		WeaponMesh->SetSimulatePhysics(false);
	}

	// ВАЖНО: трансформ актора считается через MakeActorTransformForFrame — там сидит
	// выравнивание хвата (рукоять в кадр, клинок в +X) и смещение до рукояти.
	// Корнем служит сам меш, поэтому задаём Location+Rotation, не трогая масштаб.
	const FTransform ActorXform = MakeActorTransformForFrame(WorldTransform);
	SetActorLocationAndRotation(ActorXform.GetLocation(), ActorXform.GetRotation(),
		/*bSweep=*/false, nullptr, ETeleportType::TeleportPhysics);
	SyncMeshBaseFromComponent();
	ResetHeldMotionState();

	if (bWasSimulating)
	{
		WeaponMesh->SetSimulatePhysics(true);
	}
}

void ASaoWeaponActor::SetWeaponMesh(UStaticMesh* NewMesh)
{
	if (!NewMesh || !WeaponMesh)
	{
		return;
	}

	// Оверлей свечения строился по старому мешу — пересоздадим его при следующем SetIgnition.
	if (IgnitionMesh)
	{
		IgnitionMesh->SetStaticMesh(nullptr);
		IgnitionDynamic = nullptr;
	}

	WeaponMesh->SetStaticMesh(NewMesh);

	// У новых мечей пивот обычно на рукояти: геометрию лезвия честнее взять из bbox,
	// чем тащить координаты старого меча (они были под Kirito-меч с пивотом посередине).
	bUseExplicitBladePoints = false;
	bUseExplicitHandleGeometry = false;
	RebuildBladeGeometry();
	ApplyHitboxShape();
	if (bHeld && ReadIniBool(TEXT("SnapGripOnGrab"), true))
	{
		GripPointLocal = DefaultGripPointLocal;
		const FTransform RelativeXform = MakeActorTransformForFrame(ReadHeldSnapFrame(HeldHand));
		SetActorRelativeLocation(RelativeXform.GetLocation());
		SetActorRelativeRotation(RelativeXform.GetRotation());
		SyncMeshBaseFromComponent();
		ResetHeldMotionState();
	}
	else
	{
		bHasPrevHeldBlade = false;
	}
}

void ASaoWeaponActor::SetMeshBaseRelativeLocation(const FVector& InLocation)
{
	MeshBaseRelativeLocation = InLocation;
	HeldLagLocal = FVector::ZeroVector;
	HeldTiltLocal = FQuat::Identity;
	bHasPrevHeldBlade = false;
	if (WeaponMesh)
	{
		WeaponMesh->SetRelativeLocation(InLocation);
	}
}

void ASaoWeaponActor::SetDamageThresholds(float InSwingTipSpeed)
{
	SwingTipSpeedThreshold = FMath::Max(InSwingTipSpeed, 1.0f);
}

void ASaoWeaponActor::HandleBladeBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	// Попадание хитбокса меча на живого противника сразу даёт вибрацию клинка и отклик в руку
	// (требование quizy 2026-11-23), независимо от того, включён ли старый контактный урон.
	if ((bHeld || bDamageForced) && IsLivingEnemyActor(OtherActor, this, GetOwner()))
	{
		TriggerHitFeedback(0.75f);
		LastContactBuzzTime = Now;
	}

	// Старый контактный путь выключен по умолчанию: урон считает свип-компонент.
	if (!bUseLegacyContactDamage)
	{
		return;
	}

	const bool bDamageActive = bDamageForced || (Now - LastSwingTime) <= SwingDamageWindow;
	if (bDamageActive)
	{
		ApplyBladeHit(OtherActor);
	}
}

void ASaoWeaponActor::ApplyBladeHit(AActor* OtherActor)
{
	if (!bUseLegacyContactDamage)
	{
		return;
	}

	if (!OtherActor || OtherActor == this || OtherActor == GetOwner())
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const double Now = World->GetTimeSeconds();

	const TWeakObjectPtr<AActor> TargetKey(OtherActor);

	// Одна цель — одно попадание за DamageCooldownPerTarget: иначе широкий хитбокс на
	// выпаде выедал бы HP каждый кадр.
	if (const double* LastTime = LastDamageTimePerTarget.Find(TargetKey))
	{
		if ((Now - *LastTime) < DamageCooldownPerTarget)
		{
			return;
		}
	}

	UHealthComponent* Health = OtherActor->FindComponentByClass<UHealthComponent>();
	if (!Health)
	{
		return;
	}

	LastDamageTimePerTarget.Add(TargetKey, Now);

	const float Applied = SaoDamage::ApplyToComponent(Health, DamagePerHit, this, GetInstigatorController());
	UE_LOG(LogSaoWeapon, Log, TEXT("Blade hit %s: %.1f damage (tip speed %.0f cm/s, hitbox half width %.1f)"),
		*GetNameSafe(OtherActor), Applied, TipSpeed, GetCurrentHitboxHalfWidth());
}
