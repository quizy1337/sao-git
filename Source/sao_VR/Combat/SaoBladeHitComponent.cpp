// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/SaoBladeHitComponent.h"

#include "Combat/SaoDamage.h"
#include "Combat/SaoDamageModel.h"
#include "Combat/SaoParrySubsystem.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Health/HealthComponent.h"
#include "Hostility/SaoHostilityCharacter.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoWeaponActor.h"
#include "Targets/SaoShieldGuardComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoBladeHit, Log, All);

USaoBladeHitComponent::USaoBladeHitComponent()
{
	// Трансформ меча в этом кадре уже окончательный: считаем в PostPhysics, как сенсор слотов.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void USaoBladeHitComponent::BeginPlay()
{
	Super::BeginPlay();
	ResetState();
}

void USaoBladeHitComponent::ResetState()
{
	TrackedTargets.Reset();
	LastHitTimePerTarget.Reset();
	LastContactPath.Reset();
	LastBreakdown = FSaoDamageBreakdown();
	bHasLastBreakdown = false;
	bHasPrevFrame = false;
	CurrentSpeedMps = 0.0f;
}

void USaoBladeHitComponent::CancelSwing()
{
	TrackedTargets.Reset();
	LastContactPath.Reset();
	bHasPrevFrame = false;
	UE_LOG(LogSaoBladeHit, Log, TEXT("swing cancelled (parry/clash)"));
}

void USaoBladeHitComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	ASaoWeaponActor* Weapon = Cast<ASaoWeaponActor>(GetOwner());
	UWorld* World = GetWorld();
	if (!Weapon || !World)
	{
		return;
	}

	FVector BladeBase = FVector::ZeroVector;
	FVector BladeTip = FVector::ZeroVector;
	Weapon->GetCombatBladeSpanWorld(BladeBase, BladeTip);
	const double Now = World->GetTimeSeconds();

	// Скорость считаем сами, а не берём TipSpeed оружия: порядок тиков компонента
	// и актора не гарантирован, а свип обязан видеть этот же кадр.
	CurrentSpeedMps = 0.0f;
	if (bHasPrevFrame && DeltaTime > KINDA_SMALL_NUMBER)
	{
		CurrentSpeedMps = static_cast<float>(FVector::Dist(BladeTip, PrevTip) / DeltaTime / 100.0);
	}

	const bool bForced = Weapon->IsDamageForced();

	// Свободно лежащий/брошенный меч не должен наносить урон: бьёт только оружие в руке.
	if (!bForced && !Weapon->IsHeld())
	{
		TrackedTargets.Reset();
		PrevTip = BladeTip;
		PrevBase = BladeBase;
		bHasPrevFrame = true;
		return;
	}

	const bool bSwingActive = bForced || CurrentSpeedMps >= SwingResetSpeedMps;

	if (bSwingActive)
	{
		// Широкая фаза: сфера вокруг середины клинка покрывает весь клинок и капсулу цели.
		const FVector Mid = (BladeBase + BladeTip) * 0.5f;
		const float HalfLength = static_cast<float>(FVector::Dist(BladeBase, BladeTip)) * 0.5f;
		const float QueryRadius = HalfLength + BladeRadiusCm + 180.0f;

		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(SaoBladeSweep), false, Weapon);
		Params.AddIgnoredActor(Weapon->GetOwner());

		const FCollisionShape Sphere = FCollisionShape::MakeSphere(QueryRadius);
		World->OverlapMultiByChannel(Overlaps, Mid, FQuat::Identity, ECC_Pawn, Sphere, Params);

		for (const FOverlapResult& Overlap : Overlaps)
		{
			AActor* Target = Overlap.GetActor();
			if (!Target || Target == Weapon)
			{
				continue;
			}
			SampleTarget(Target, BladeBase, BladeTip, CurrentSpeedMps, Now);
		}
	}

	// Финализация: цель ушла из-под клинка или взмах кончился — наносим один урон.
	for (auto It = TrackedTargets.CreateIterator(); It; ++It)
	{
		FTrackedTarget& Tracked = It.Value();
		const bool bLostContact = (Now - Tracked.LastSampleTime) > FinalizeGraceSeconds;
		const bool bTooLong = (Now - Tracked.FirstTime) > MaxTrackingSeconds;
		if (bLostContact || bTooLong)
		{
			FinalizeTarget(Tracked, Now);
			It.RemoveCurrent();
		}
	}

	PruneCooldowns(Now);

	if (bDrawDebugContacts)
	{
		for (const TPair<TWeakObjectPtr<AActor>, FTrackedTarget>& Pair : TrackedTargets)
		{
			for (const FVector& Point : Pair.Value.ContactPath)
			{
				DrawDebugSphere(World, Point, 2.0f, 6, FColor::Red, false, 0.5f);
			}
		}
	}

	PrevBase = BladeBase;
	PrevTip = BladeTip;
	bHasPrevFrame = true;
}

void USaoBladeHitComponent::SampleTarget(AActor* Target, const FVector& BladeBase, const FVector& BladeTip, float SpeedMps, double Now)
{
	UHealthComponent* Health = Target->FindComponentByClass<UHealthComponent>();
	if (!Health || Health->IsDead())
	{
		return;
	}

	// Парирование: не копим контакт в окне 1 с неуязвимости, иначе касание на 0.9 с
	// могло бы финализироваться после окончания окна на 1.05 с.
	if (const ASaoWeaponActor* Weapon = Cast<ASaoWeaponActor>(GetOwner()))
	{
		if (USaoParrySubsystem* Parry = USaoParrySubsystem::Get(Target))
		{
			if (Parry->IsImmune(Weapon->GetOwner(), Target))
			{
				return;
			}
		}
	}

	// Одна цель — одно попадание за PerTargetCooldownSeconds: иначе широкий клинок
	// на выпаде выедал бы HP каждый кадр.
	if (const double* LastTime = LastHitTimePerTarget.Find(Target))
	{
		if ((Now - *LastTime) < PerTargetCooldownSeconds)
		{
			return;
		}
	}

	const float Radius = Target->GetSimpleCollisionRadius();
	const float HalfHeight = Target->GetSimpleCollisionHalfHeight();
	if (Radius <= 0.0f || HalfHeight <= 0.0f)
	{
		return;
	}

	const FVector Center = Target->GetActorLocation();

	// Близость считаем к ОСИ капсулы, а не к её центру: у высокого тела удар по
	// голове или ногам далеко от центра, и «расстояние до центра» ошибочно
	// отбрасывало такие попадания (проверено тестом: голова/ноги не попадали).
	const float CapsuleHalf = FMath::Max(HalfHeight - Radius, 0.0f);
	const FVector AxisStart = Center - FVector::UpVector * CapsuleHalf;
	const FVector AxisEnd = Center + FVector::UpVector * CapsuleHalf;
	FVector BladePoint = FVector::ZeroVector;
	FVector AxisPoint = FVector::ZeroVector;
	FMath::SegmentDistToSegmentSafe(BladeBase, BladeTip, AxisStart, AxisEnd, BladePoint, AxisPoint);
	const float DistanceToAxis = static_cast<float>(FVector::Dist(BladePoint, AxisPoint));
	const float Reach = Radius + BladeRadiusCm;
	if (DistanceToAxis > Reach)
	{
		return;
	}

	const FVector Closest = BladePoint;

	// Точки контакта в передней полусфере щита, пересечения самой плоскости щита и
	// только что отбитые щитом клинки отбрасываем уже на сэмплировании, чтобы
	// скользящий по щиту взмах не копил траекторию урона по телу за щитом.
	if (const USaoShieldGuardComponent* Shield = Target->FindComponentByClass<USaoShieldGuardComponent>())
	{
		if (Shield->BlocksPoint(Closest)
			|| Shield->BlocksBladeSegment(BladeBase, BladeTip)
			|| Shield->IsWeaponBlockedRecently(Cast<ASaoWeaponActor>(GetOwner()), Now))
		{
			return;
		}
	}

	const TWeakObjectPtr<AActor> Key(Target);
	FTrackedTarget& Tracked = TrackedTargets.FindOrAdd(Key);
	if (Tracked.ContactPath.Num() == 0)
	{
		Tracked.Target = Target;
		Tracked.FirstPoint = Closest;
		Tracked.FirstTime = Now;
		Tracked.MinDistanceToAxis = TNumericLimits<float>::Max();
	}

	if (DistanceToAxis < Tracked.MinDistanceToAxis)
	{
		Tracked.MinDistanceToAxis = DistanceToAxis;
		Tracked.DeepestPoint = Closest;
	}

	Tracked.LastSampleTime = Now;
	Tracked.PeakSpeedMps = FMath::Max(Tracked.PeakSpeedMps, SpeedMps);

	// Путь контакта — для покрытия и для полосы попадания. 64 точек хватает
	// на 0.8 с при 90 fps с запасом.
	if (Tracked.ContactPath.Num() < 64)
	{
		Tracked.ContactPath.Add(Closest);
	}
}

void USaoBladeHitComponent::FinalizeTarget(FTrackedTarget& Tracked, double Now)
{
	ASaoWeaponActor* Weapon = Cast<ASaoWeaponActor>(GetOwner());
	AActor* Target = Tracked.Target.Get();
	if (!Weapon || !Target || Tracked.ContactPath.Num() == 0)
	{
		return;
	}

	UHealthComponent* Health = Target->FindComponentByClass<UHealthComponent>();
	if (!Health || Health->IsDead())
	{
		return;
	}

	const float Radius = Target->GetSimpleCollisionRadius();
	const float HalfHeight = Target->GetSimpleCollisionHalfHeight();
	const float Diameter = FMath::Max(Radius * 2.0f, 1.0f);

	// Покрытие = максимальное расстояние между точками контакта. Прошёл от края
	// до края — это диаметр капсулы, значит множитель 1.0.
	float MaxCoverageCm = 0.0f;
	for (int32 Index = 0; Index < Tracked.ContactPath.Num(); ++Index)
	{
		const FVector& A = Tracked.ContactPath[Index];
		for (int32 Other = Index + 1; Other < Tracked.ContactPath.Num(); ++Other)
		{
			const float Distance = static_cast<float>(FVector::Dist(A, Tracked.ContactPath[Other]));
			if (Distance > MaxCoverageCm)
			{
				MaxCoverageCm = Distance;
			}
		}
	}

	// Зона попадания берётся по самой глубокой точке контакта (ближайшей к оси капсулы),
	// а не по точке выхода из покрытия: иначе результат зависел от направления взмаха.
	const float FeetZ = Target->GetActorLocation().Z - HalfHeight;
	const float HeightFraction = FMath::Clamp((Tracked.DeepestPoint.Z - FeetZ) / FMath::Max(HalfHeight * 2.0f, 1.0f), 0.0f, 1.0f);

	// 1) Парирование: в течение секунды после столкновения клинков урон между парой
	//    не идёт вовсе — ни игроку, ни мобу (требование quizy 2026-12-01).
	if (USaoParrySubsystem* Parry = USaoParrySubsystem::Get(Target))
	{
		if (Parry->IsImmune(Weapon->GetOwner(), Target))
		{
			UE_LOG(LogSaoBladeHit, Log, TEXT("BLADE HIT %s -> %s погашен парированием (неуязвимость)"),
				*GetNameSafe(Weapon->GetOwner()), *GetNameSafe(Target));
			return;
		}
	}

	// 2) Щит: точка контакта закрыта диском либо клинок только что отбит щитом —
	//    урона нет вообще, даже если лезвие скользнуло по кромке на отскоке.
	if (const USaoShieldGuardComponent* Shield = Target->FindComponentByClass<USaoShieldGuardComponent>())
	{
		if (Shield->BlocksPoint(Tracked.DeepestPoint) || Shield->IsWeaponBlockedRecently(Weapon, Now))
		{
			UE_LOG(LogSaoBladeHit, Log, TEXT("BLADE HIT %s -> %s отражён щитом в (%.1f %.1f %.1f)"),
				*GetNameSafe(Weapon->GetOwner()), *GetNameSafe(Target),
				Tracked.DeepestPoint.X, Tracked.DeepestPoint.Y, Tracked.DeepestPoint.Z);
			return;
		}
	}

	const FSaoCombatSettings& Settings = USaoDamageModel::GetSettings();
	float LegsMaxFraction = Settings.LegsTopFraction;
	float HeadMinFraction = Settings.BodyTopFraction;
	if (const ASaoHostilityCharacter* HostilityTarget = Cast<ASaoHostilityCharacter>(Target))
	{
		LegsMaxFraction = HostilityTarget->ZoneLegsMaxFraction;
		HeadMinFraction = HostilityTarget->ZoneHeadMinFraction;
	}

	const FSaoDamageBreakdown Breakdown = USaoDamageModel::EvaluateWithProfile(
		Weapon->GetDamagePerHit(),
		Tracked.PeakSpeedMps,
		MaxCoverageCm,
		Diameter,
		HeightFraction,
		LegsMaxFraction,
		HeadMinFraction);

	// Урон через штатный TakeDamage, а не напрямую в HealthComponent: иначе
	// ASaoBoarCharacter::NotifyDamagedBy/агро не срабатывают (нашёл ревьюер, HIGH).
	// TakeDamage базового класса сам вызывает UHealthComponent::ApplyDamage.
	const float Applied = SaoDamage::Apply(
		Target, Breakdown.FinalDamage, Weapon->GetInstigatorController(), Weapon);

	// Тактильный отклик на обычный удар: критик комфорта отметил, что попадание
	// сейчас читается только полосой, а рука не чувствует ничего.
	if (Applied > 0.0f)
	{
		if (APawn* OwnerPawn = Cast<APawn>(Weapon->GetAttachParentActor()))
		{
			if (USaoSkillComponent* Skills = OwnerPawn->FindComponentByClass<USaoSkillComponent>())
			{
				Skills->PlayHaptic(Weapon->GetHeldHand(), 0.35f);
			}
		}
	}

	LastBreakdown = Breakdown;
	LastContactPath = Tracked.ContactPath;
	bHasLastBreakdown = true;
	LastHitTimePerTarget.Add(Tracked.Target, Now);

	UE_LOG(LogSaoBladeHit, Log, TEXT("BLADE HIT %s: %s (applied %.2f, coverage %.1f cm of %.1f)"),
		*GetNameSafe(Target), *Breakdown.ToString(), Applied, MaxCoverageCm, Diameter);

	OnBladeHit.Broadcast(Target, Breakdown, LastContactPath);
}

void USaoBladeHitComponent::PruneCooldowns(double Now)
{
	if (LastHitTimePerTarget.Num() < 32)
	{
		return;
	}

	for (auto It = LastHitTimePerTarget.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || (Now - It.Value()) > 5.0)
		{
			It.RemoveCurrent();
		}
	}
}