// Copyright Epic Games, Inc. All Rights Reserved.
//
// Щит как твёрдая преграда для клинка (требование quizy 2026-12-01):
// «щит должен отражать меч полностью, как по стене бить, коллизия 100%».
//
// Работает в два слоя:
//   1) ФИЗИКА. Это UBoxComponent с тегом SaoBladeBlocker и блокирующими ответами:
//      ASaoWeaponActor::ClampHeldBlade уже умеет выталкивать клинок из
//      «мировых» коллайдеров, поэтому меч останавливается о щит так же, как о
//      стену (100%, без «прохождения насквозь»).
//   2) СОБЫТИЯ. Компонент тикает и ловит момент, когда лезвие входит в диск
//      щита: искры в точке контакта, звук стали, тактильный отклик. Искры
//      нужны именно на щите, а не на теле, поэтому событие живёт здесь.
//
// Урон при этом не проходит: клинок физически не доходит до капсулы, а
// USaoBladeHitComponent дополнительно спрашивает BlocksPoint() у цели — на
// случай скользящего контакта по кромке.

#pragma once

#include "CoreMinimal.h"
#include "Components/BoxComponent.h"

#include "SaoShieldGuardComponent.generated.h"

class ASaoWeaponActor;
class USoundBase;

DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnSaoShieldBlock, USaoShieldGuardComponent* /*Shield*/,
	const FVector& /*Point*/, float /*ImpactSpeedMps*/);

/**
 * Диск щита: тонкая коробка вдоль плоскости щита + логика «клинок коснулся».
 * Крепится к мешу щита, поэтому наследует и позу кости, и поворот.
 */
UCLASS(ClassGroup = (SaoVR), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoShieldGuardComponent : public UBoxComponent
{
	GENERATED_BODY()

public:
	USaoShieldGuardComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	/** Радиус диска щита, см (Ø70 -> 35). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Shield", meta = (ClampMin = "5.0"))
	float ShieldRadiusCm = 35.0f;

	/** Толщина «зоны контакта» впереди плоскости, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Shield", meta = (ClampMin = "1.0"))
	float GuardDepthCm = 14.0f;

	/** Минимальная скорость клинка для искр и звука, м/с. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Shield", meta = (ClampMin = "0.0"))
	float MinBlockSpeedMps = 1.5f;

	/** Пауза между искрами, с. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Shield", meta = (ClampMin = "0.02"))
	float BlockCooldownSeconds = 0.22f;

	/** Точка в мире закрыта щитом? (используется гашением урона) */
	UFUNCTION(BlueprintPure, Category = "Sao|Shield")
	bool BlocksPoint(const FVector& WorldPoint) const;

	/** Пересекает ли отрезок клинка физическую плоскость щита спереди? */
	bool BlocksBladeSegment(const FVector& SegmentStart, const FVector& SegmentEnd,
		FVector* OutContactWorld = nullptr) const;

	/** Был ли этот клинок только что отбит щитом (перекрывает паузу между искрами). */
	bool IsWeaponBlockedRecently(const ASaoWeaponActor* Weapon, double NowSeconds) const;

	/** Центр щита в мире. */
	UFUNCTION(BlueprintPure, Category = "Sao|Shield")
	FVector GetShieldCenterWorld() const;

	/** Нормаль лицевой стороны щита в мире. */
	UFUNCTION(BlueprintPure, Category = "Sao|Shield")
	FVector GetShieldNormalWorld() const;

	int32 GetBlockCount() const { return BlockCount; }
	float GetLastBlockTime() const { return LastBlockTimeSeconds; }
	FVector GetLastBlockPoint() const { return LastBlockPoint; }

	/** Подобрать размер коллайдера под меш щита (после загрузки ассета). */
	void FitToShieldSize(float DiameterCm, float ThicknessCm);

	/** Обработать столкновение клинка со щитом из ClampHeldBlade (до обнуления скорости стеной). */
	bool HandleBlockedBladeImpact(ASaoWeaponActor* Weapon, const FVector& ImpactPoint, float ImpactSpeedMps);

	FOnSaoShieldBlock OnShieldBlocked;

private:
	void TryBlockBlades();
	bool TriggerBlockEffects(ASaoWeaponActor* Weapon, const FVector& Point, float TipSpeedMps);
	bool IsBladeTouching(const ASaoWeaponActor* Weapon, FVector& OutPoint) const;
	bool IsLocalPointInShieldFootprint(const FVector& LocalPoint, float MarginCm) const;

	UPROPERTY()
	TObjectPtr<USoundBase> BlockSound = nullptr;

	TMap<TWeakObjectPtr<const ASaoWeaponActor>, double> RecentlyBlockedWeapons;
	double LastBlockTimeSeconds = -1000.0;
	FVector LastBlockPoint = FVector::ZeroVector;
	int32 BlockCount = 0;
};
