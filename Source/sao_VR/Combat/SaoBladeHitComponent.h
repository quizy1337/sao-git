// Copyright Epic Games, Inc. All Rights Reserved.
//
// Свип-детектор попаданий клинка (требование quizy 2026-11-18).
//
// Почему не BeginOverlap, как было раньше: коробка вдоль лезвия даёт событие
// «цель внутри коробки», но не отвечает на вопросы ТЗ — с какой скоростью шёл
// клинок, прошёл ли он по хитбоксу от края до края и в какую зону тела попал.
// Поэтому компонент каждый кадр сам считает ближайшую точку отрезка «пятка-кончик»
// к центру цели, копит путь контакта за взмах и в конце взмаха один раз наносит
// урон по формуле USaoDamageModel.
//
// Живёт на ASaoWeaponActor. Контактный урон старого образца отключается флагом
// bUseLegacyContactDamage на оружии.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Combat/SaoDamageModel.h"

#include "SaoBladeHitComponent.generated.h"

class AActor;

/** Один контакт клинка с целью: точка на клинке + скорость в этот момент. */
struct FSaoBladeContactSample
{
	FVector Point = FVector::ZeroVector;
	float SpeedMps = 0.0f;
};

/** Случилось попадание: цель, разбор урона и реальный путь клинка по телу. */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnSaoBladeHit, AActor* /*Target*/, const FSaoDamageBreakdown& /*Breakdown*/, const TArray<FVector>& /*ContactPath*/);

/**
 * Считает попадания клинка по свипу и наносит урон по модели:
 * база * скорость (до 15 м/с) * покрытие хитбокса * зона тела.
 */
UCLASS(ClassGroup = (SaoVR), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoBladeHitComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoBladeHitComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Последний разбор урона (для exec-команд и тестов). */
	const FSaoDamageBreakdown& GetLastBreakdown() const { return LastBreakdown; }
	bool HasLastBreakdown() const { return bHasLastBreakdown; }

	/** Последний путь контакта в мире — по нему рисуется полоса попадания. */
	const TArray<FVector>& GetLastContactPath() const { return LastContactPath; }

	/** Сбросить накопленное состояние (тесты). */
	void ResetState();

	/**
	 * Парирование/столкновение клинков: забыть накопленные контакты, чтобы
	 * «доехавший» после отскока клинок не нанёс урон случайным касанием.
	 */
	void CancelSwing();

	/** Слушатель попаданий: VFX, звук, числа урона. */
	FOnSaoBladeHit OnBladeHit;

	// --------------------------------------------------------------- настройки
	/** Радиус клинка: насколько близко к капсуле считается контакт. */
	UPROPERTY(EditAnywhere, Category = "Sao|Combat")
	float BladeRadiusCm = 7.0f;

	/** Ниже этой скорости взмах считается законченным (м/с). */
	UPROPERTY(EditAnywhere, Category = "Sao|Combat")
	float SwingResetSpeedMps = 1.5f;

	/** Сколько ждать без контакта, прежде чем финализировать попадание. */
	UPROPERTY(EditAnywhere, Category = "Sao|Combat")
	float FinalizeGraceSeconds = 0.06f;

	/** Максимальное время ведения одной цели за взмах. */
	UPROPERTY(EditAnywhere, Category = "Sao|Combat")
	float MaxTrackingSeconds = 0.80f;

	/** Пауза между попаданиями по одной цели (чтобы один взмах не выедал HP). */
	UPROPERTY(EditAnywhere, Category = "Sao|Combat")
	float PerTargetCooldownSeconds = 0.35f;

	/** Рисовать отладочный путь контакта (только для отладки). */
	UPROPERTY(EditAnywhere, Category = "Sao|Combat")
	bool bDrawDebugContacts = false;

private:
	struct FTrackedTarget
	{
		TWeakObjectPtr<AActor> Target;
		FVector FirstPoint = FVector::ZeroVector;
		FVector DeepestPoint = FVector::ZeroVector;
		float MinDistanceToAxis = TNumericLimits<float>::Max();
		double FirstTime = 0.0;
		double LastSampleTime = 0.0;
		float PeakSpeedMps = 0.0f;
		TArray<FVector> ContactPath;
	};

	void SampleTarget(AActor* Target, const FVector& BladeBase, const FVector& BladeTip, float SpeedMps, double Now);
	void FinalizeTarget(FTrackedTarget& Tracked, double Now);
	void PruneCooldowns(double Now);

	TMap<TWeakObjectPtr<AActor>, FTrackedTarget> TrackedTargets;
	TMap<TWeakObjectPtr<AActor>, double> LastHitTimePerTarget;

	FVector PrevBase = FVector::ZeroVector;
	FVector PrevTip = FVector::ZeroVector;
	bool bHasPrevFrame = false;

	float CurrentSpeedMps = 0.0f;

	FSaoDamageBreakdown LastBreakdown;
	TArray<FVector> LastContactPath;
	bool bHasLastBreakdown = false;
};