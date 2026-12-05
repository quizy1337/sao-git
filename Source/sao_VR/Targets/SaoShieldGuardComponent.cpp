// Copyright Epic Games, Inc. All Rights Reserved.

#include "Targets/SaoShieldGuardComponent.h"

#include "Combat/SaoBladeHitComponent.h"
#include "Combat/SaoParrySubsystem.h"
#include "Audio/SaoAudioSubsystem.h"
#include "Combat/SaoSparkBurst.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoWeaponActor.h"
#include "Sound/SoundBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoShield, Log, All);

namespace
{
	const TCHAR* GShieldClangPath = TEXT("/Game/SaoAssets/Combat/Sounds/S_SteelClash_02.S_SteelClash_02");
	const TCHAR* GBladeBlockerTag = TEXT("SaoBladeBlocker");
}

USaoShieldGuardComponent::USaoShieldGuardComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// После TG_PostPhysics: клинки уже обновили позы и зажались о стену, так что
	// щит всегда видит актуальный контакт и скорость удара в этом же кадре.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;

	// Твёрдость: блокируем ровно те каналы, которыми пользуется клинок и игрок.
	SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	SetCollisionObjectType(ECC_WorldDynamic);
	SetCollisionResponseToAllChannels(ECR_Ignore);
	SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	SetGenerateOverlapEvents(false);
	SetCanEverAffectNavigation(false);
	SetCastShadow(false);

	// По этому тегу ASaoWeaponActor::ClampHeldBlade считает щит «стеной»
	// (у актора есть здоровье, и без тега он отбрасывался бы как «живой»).
	ComponentTags.Add(FName(GBladeBlockerTag));

	// В конструкторе именно InitBoxExtent: SetBoxExtent пересобирает BodySetup
	// через NewObject и на CDO валит редактор (проверено крашем 2026-12-01).
	// Полутолщина 5.5 см перекрывает выступающий умбон SM_Shield (~5.9 см вперёд).
	InitBoxExtent(FVector(35.0f, 5.5f, 35.0f));
}

void USaoShieldGuardComponent::BeginPlay()
{
	Super::BeginPlay();

	SetBoxExtent(FVector(ShieldRadiusCm, 5.5f, ShieldRadiusCm), false);

	if (!BlockSound)
	{
		BlockSound = LoadObject<USoundBase>(nullptr, GShieldClangPath);
	}
}

void USaoShieldGuardComponent::FitToShieldSize(float DiameterCm, float ThicknessCm)
{
	ShieldRadiusCm = FMath::Max(5.0f, DiameterCm * 0.5f);
	SetBoxExtent(FVector(ShieldRadiusCm, FMath::Max(5.5f, ThicknessCm * 0.5f), ShieldRadiusCm), false);
}

FVector USaoShieldGuardComponent::GetShieldCenterWorld() const
{
	return GetComponentLocation();
}

FVector USaoShieldGuardComponent::GetShieldNormalWorld() const
{
	// У Props/SM_Shield лицевая сторона (выпуклый умбон) смотрит в локальный +Y.
	return GetRightVector().GetSafeNormal();
}

bool USaoShieldGuardComponent::IsLocalPointInShieldFootprint(const FVector& LocalPoint, float MarginCm) const
{
	const float Radial = FMath::Sqrt(LocalPoint.X * LocalPoint.X + LocalPoint.Z * LocalPoint.Z);
	if (Radial <= (ShieldRadiusCm + MarginCm))
	{
		return true;
	}
	// Физический коллайдер — UBoxComponent; покрываем также его углы, чтобы ClampHeldBlade
	// и гашение урона не расходились по краям щита.
	const FVector Extent = GetUnscaledBoxExtent();
	const float BoxMargin = FMath::Max(2.0f, MarginCm - 2.0f);
	return FMath::Abs(LocalPoint.X) <= (Extent.X + BoxMargin)
		&& FMath::Abs(LocalPoint.Z) <= (Extent.Z + BoxMargin);
}

bool USaoShieldGuardComponent::BlocksPoint(const FVector& WorldPoint) const
{
	const FVector Local = GetComponentTransform().InverseTransformPosition(WorldPoint);
	// Впереди щита локальная Y положительная; позади (сторона ручки) — отрицательная.
	if (Local.Y < -8.0f || Local.Y > (GuardDepthCm + ShieldRadiusCm))
	{
		return false;
	}
	return IsLocalPointInShieldFootprint(Local, 6.0f);
}

bool USaoShieldGuardComponent::BlocksBladeSegment(const FVector& SegmentStart, const FVector& SegmentEnd,
	FVector* OutContactWorld) const
{
	if (!GetVisibleFlag() || GetCollisionEnabled() == ECollisionEnabled::NoCollision)
	{
		return false;
	}
	if (FVector::DistSquared(SegmentStart, SegmentEnd) < 1.0f)
	{
		return false;
	}

	const FTransform& Transform = GetComponentTransform();
	// Ограничиваемся тонким слоем вокруг самого щита: взмах за щитом сзади или в обход сбоку не гасится.
	const float FrontLimit = FMath::Max(GuardDepthCm, static_cast<float>(GetUnscaledBoxExtent().Y) + 10.0f);
	const float BackLimit = 6.0f;

	for (int32 Step = 0; Step <= 4; ++Step)
	{
		const float Alpha = Step / 4.0f;
		const FVector WorldPoint = FMath::Lerp(SegmentStart, SegmentEnd, Alpha);
		const FVector Local = Transform.InverseTransformPosition(WorldPoint);

		if (Local.Y > FrontLimit || Local.Y < -BackLimit)
		{
			continue;
		}
		if (!IsLocalPointInShieldFootprint(Local, 6.0f))
		{
			continue;
		}

		if (OutContactWorld)
		{
			*OutContactWorld = WorldPoint;
		}
		return true;
	}
	return false;
}

bool USaoShieldGuardComponent::IsWeaponBlockedRecently(const ASaoWeaponActor* Weapon, double NowSeconds) const
{
	if (!Weapon)
	{
		return false;
	}
	if (const double* BlockedAt = RecentlyBlockedWeapons.Find(Weapon))
	{
		// Перекрываем BlockCooldownSeconds с запасом на отскок клинка.
		const double GraceSeconds = FMath::Max(static_cast<double>(BlockCooldownSeconds) + 0.14, 0.38);
		return (NowSeconds - *BlockedAt) <= GraceSeconds;
	}
	return false;
}

void USaoShieldGuardComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	TryBlockBlades();
}

void USaoShieldGuardComponent::TryBlockBlades()
{
	// UShapeComponent по умолчанию bHiddenInGame=true, поэтому проверяем VisibleFlag (SetVisibility), а не IsVisible().
	if (!GetVisibleFlag() || GetCollisionEnabled() == ECollisionEnabled::NoCollision)
	{
		return;
	}

	USaoParrySubsystem* Parry = USaoParrySubsystem::Get(this);
	UWorld* World = GetWorld();
	if (!Parry || !World)
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	if (Now - LastBlockTimeSeconds < BlockCooldownSeconds)
	{
		return;
	}

	for (const TWeakObjectPtr<ASaoWeaponActor>& Entry : Parry->GetWeapons())
	{
		ASaoWeaponActor* Weapon = Entry.Get();
		if (!IsValid(Weapon))
		{
			continue;
		}
		if (!Weapon->IsHeld() && !Weapon->IsDamageForced())
		{
			continue;
		}
		if (Weapon->GetOwner() == GetOwner())
		{
			continue;
		}

		FVector Point = FVector::ZeroVector;
		if (!IsBladeTouching(Weapon, Point))
		{
			continue;
		}

		const float TipSpeedMps = Weapon->GetTipSpeed() / 100.0f;
		if (TriggerBlockEffects(Weapon, Point, TipSpeedMps))
		{
			return;
		}
	}
}

bool USaoShieldGuardComponent::HandleBlockedBladeImpact(ASaoWeaponActor* Weapon, const FVector& ImpactPoint, float ImpactSpeedMps)
{
	// UShapeComponent по умолчанию bHiddenInGame=true; активность щита определяется VisibleFlag и коллизией.
	if (!GetVisibleFlag() || GetCollisionEnabled() == ECollisionEnabled::NoCollision || !IsValid(Weapon))
	{
		return false;
	}
	if (Weapon->GetOwner() == GetOwner())
	{
		return false;
	}

	const FTransform& ShieldXform = GetComponentTransform();
	FVector Base = FVector::ZeroVector;
	FVector Tip = FVector::ZeroVector;
	Weapon->GetCombatBladeSpanWorld(Base, Tip);
	const FVector LocalBase = ShieldXform.InverseTransformPosition(Base);
	const FVector LocalTip = ShieldXform.InverseTransformPosition(Tip);
	if (LocalBase.Y < -6.0f && LocalTip.Y < -6.0f)
	{
		return false;
	}

	// Приводим точку искр на переднюю плоскость диска щита (актуально при Overlap/bStartPenetrating).
	FVector LocalHit = ShieldXform.InverseTransformPosition(ImpactPoint);
	const float EdgeR = FMath::Sqrt(LocalHit.X * LocalHit.X + LocalHit.Z * LocalHit.Z);
	if (EdgeR > ShieldRadiusCm && EdgeR > KINDA_SMALL_NUMBER)
	{
		const float Scale = ShieldRadiusCm / EdgeR;
		LocalHit.X *= Scale;
		LocalHit.Z *= Scale;
	}
	LocalHit.Y = FMath::Max(static_cast<float>(LocalHit.Y), static_cast<float>(GetUnscaledBoxExtent().Y));
	const FVector SparkPointWorld = ShieldXform.TransformPosition(LocalHit);

	return TriggerBlockEffects(Weapon, SparkPointWorld, ImpactSpeedMps);
}

bool USaoShieldGuardComponent::TriggerBlockEffects(ASaoWeaponActor* Weapon, const FVector& Point, float TipSpeedMps)
{
	UWorld* World = GetWorld();
	if (!World || !IsValid(Weapon) || TipSpeedMps < MinBlockSpeedMps)
	{
		return false;
	}

	const double Now = World->GetTimeSeconds();
	if (Now - LastBlockTimeSeconds < BlockCooldownSeconds)
	{
		return false;
	}

	LastBlockTimeSeconds = Now;
	LastBlockPoint = Point;
	++BlockCount;
	RecentlyBlockedWeapons.Add(Weapon, Now);
	// Чистим протухшие ссылки на старое оружие, чтобы карта не росла в долгой сессии.
	for (auto It = RecentlyBlockedWeapons.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || (Now - It.Value()) > 2.0)
		{
			It.RemoveCurrent();
		}
	}

	const FVector ShieldNormal = GetShieldNormalWorld();
	ASaoSparkBurst::SpawnBurst(World, Point, ShieldNormal, 20, 620.0f, 0.42f);

	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		// Свой набор ударов щита (дерево + железо), а не тонкий звон меча: раньше
		// здесь играл S_SteelClash_02 и щит звучал как клинок о клинок.
		Audio->PlaySfxAt(ESaoSound::ShieldBlock, Point,
			FMath::Clamp(TipSpeedMps / 8.0f, 0.5f, 1.0f), 0.10f);
	}
	else if (BlockSound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, BlockSound, Point, FRotator::ZeroRotator,
			1.0f, FMath::FRandRange(0.92f, 1.08f));
	}

	// Физический отскок клинка от щита и сброс текущего свипа (без 1 с иммунитета).
	Weapon->StartClashRecoil(ShieldNormal, 9.0f, 0.14f);
	if (USaoBladeHitComponent* BladeHit = Weapon->GetBladeHit())
	{
		BladeHit->CancelSwing();
	}

	// Тактильный отклик: удар по щиту должен «щёлкать» в руке игрока.
	APawn* Pawn = Cast<APawn>(Weapon->GetOwner());
	if (!Pawn)
	{
		Pawn = Cast<APawn>(Weapon->GetAttachParentActor());
	}
	if (Pawn)
	{
		if (USaoSkillComponent* Skills = Pawn->FindComponentByClass<USaoSkillComponent>())
		{
			Skills->PlayHaptic(Weapon->GetHeldHand(), 0.65f);
		}
	}

	UE_LOG(LogSaoShield, Log,
		TEXT("[playtest] SHIELD BLOCK #%d by %s at (%.1f %.1f %.1f) speed=%.1f m/s"),
		BlockCount, *GetNameSafe(Weapon->GetOwner()), Point.X, Point.Y, Point.Z, TipSpeedMps);

	OnShieldBlocked.Broadcast(this, Point, TipSpeedMps);
	return true;
}

bool USaoShieldGuardComponent::IsBladeTouching(const ASaoWeaponActor* Weapon, FVector& OutPoint) const
{
	if (!Weapon)
	{
		return false;
	}

	FVector Base = FVector::ZeroVector;
	FVector Tip = FVector::ZeroVector;
	Weapon->GetCombatBladeSpanWorld(Base, Tip);
	return BlocksBladeSegment(Base, Tip, &OutPoint);
}
