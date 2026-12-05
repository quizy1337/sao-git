// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"

#include "SaoWeaponActor.generated.h"

class UStaticMeshComponent;
class UStaticMesh;
class UBoxComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class USaoBladeTrailComponent;
class USaoBladeHitComponent;
class USaoInventoryItemComponent;
struct FSaoDamageBreakdown;
class UHealthComponent;
class UPrimitiveComponent;
class USoundBase;

/**
 * Оружие в руке: меч, вилка — что угодно с мешем. Скиллы не знают, что именно это,
 * им нужны только концы лезвия, скорость кончика и возможность «зажечь» лезвие.
 *
 * Что внутри:
 *  - WeaponMesh        — сам меш, ставится на контроллер (кто цепляет — решает пешка);
 *  - Ignition MID      — материал свечения, параметры Ignition/GlowColor;
 *  - BladeHitBox       — коробка вдоль лезвия; её ШИРИНА расширяется на выпаде;
 *  - USaoBladeTrailComponent — лента шлейфа, цвет берётся из свечения.
 *
 * Геометрия лезвия (пятка/кончик) задаётся в локальной системе меша. По умолчанию
 * выводится из bounding box'а меша (ось = самая длинная), но её можно задать руками
 * через BladeBaseLocal/BladeTipLocal — это нужно, если у меша пивот не на рукояти.
 */
UCLASS(Blueprintable)
class SAO_VR_API ASaoWeaponActor : public AActor
{
	GENERATED_BODY()

public:
	ASaoWeaponActor();

	virtual void Tick(float DeltaSeconds) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ------------------------------------------------------------------ части
	UFUNCTION(BlueprintCallable, Category = "Sao|Weapon")
	UStaticMeshComponent* GetWeaponMesh() const { return WeaponMesh; }

	UFUNCTION(BlueprintCallable, Category = "Sao|Weapon")
	USaoBladeTrailComponent* GetTrail() const { return Trail; }

	/** Маркер предмета инвентаря: через него меню узнаёт предмет и блокирует повторный хват. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Inventory")
	USaoInventoryItemComponent* GetInventoryItem() const { return InventoryItem; }

	// ------------------------------------------------------- геометрия лезвия
	/** Пятка лезвия (у гарды) в мире. */
	FVector GetBladeBaseWorld() const;
	/** Кончик лезвия в мире. */
	FVector GetBladeTipWorld() const;
	/** Середина лезвия в мире. */
	FVector GetBladeMidWorld() const;
	/** Концы лезвия в мире с учётом веса и коллизий, но БЕЗ визуальной вибрации/дрожи (для свипа урона). */
	void GetCombatBladeSpanWorld(FVector& OutBase, FVector& OutTip) const;
	/** Точка, которой оружие проверяется на попадание в motion-слот. */
	FVector GetSlotAnchorWorld(uint8 AnchorMode) const;

	/**
	 * Мировой трансформ меша БЕЗ визуальной дрожи заряда.
	 *
	 * Нужен только сенсору слотов: дрожь шевелит меш каждый кадр, и замер скорости
	 * по ней врёт (на 265 fps ±1 см = сотни см/с, «медленный выход» становится взмахом).
	 * Всё визуальное — концы лезвия, шлейф, хитбокс — считается по ФАКТИЧЕСКОМУ
	 * трансформу меча, иначе шлейф отрывается от клинка.
	 */
	FTransform GetSamplingTransform() const;

	/** Мировая позиция меша без дрожи (то, что нужно для замеров скорости). */
	FVector GetSamplingLocation() const { return GetSamplingTransform().GetLocation(); }

	/**
	 * Пересчитать «базу» меша из фактического относительного трансформа.
	 * Обязательно после Attach/Detach (KeepWorldTransform), иначе кэш базы устаревает
	 * и дрожь/замеры начинают жить по старому офсету — шлейф уезжает от клинка.
	 */
	void SyncMeshBaseFromComponent();

	// ------------------------------------------------------------- хват в руке
	/** Взят ли меч в руку. Пока не взят — он лежит отдельным объектом и скиллы не работают. */
	bool IsHeld() const { return bHeld; }

	EControllerHand GetHeldHand() const { return HeldHand; }

	/** Взять меч этой рукой: цепляемся к контроллеру с сохранением мировой позы. */
	bool TryGrabWith(USceneComponent* HandComponent, EControllerHand Hand);

	/** Выпустить меч: остаётся в мире там, где сейчас, и больше не следует за рукой. */
	void ReleaseGrab();

	/** Точка хвата в мире (рукоять) — по ней меряется «дотянулся ли». */
	FVector GetGripPointWorld() const;

	/**
	 * Стабильный трансформ меша в координатах руки для подгонки ладони/пальцев:
	 * база хвата + номинальная статическая просадка без дрожи заряда и вибрации удара.
	 */
	FTransform GetSteadyMeshTransformInHand() const;

	/** Задать геометрию рукояти явно (локальные координаты меша, радиус в см). */
	void ConfigureHandleGeometry(const FVector& InStartLocal, const FVector& InEndLocal, float InRadiusCm, bool bInTwoHanded);

	/** Вывести или перечитать геометрию рукояти из [SaoVR.WeaponHandles] / bounding box меша. */
	void RebuildHandleGeometryFromMesh(const UStaticMesh* Mesh);

	/** Получить ось рукояти и её мировой радиус в системе руки-держателя. */
	bool GetHandleSegmentInHand(FVector& OutStartHand, FVector& OutEndHand, float& OutRadiusWorldCm) const;

	float GetHandleRadiusWorldCm() const;
	bool IsTwoHanded() const { return bTwoHanded; }

	/** Ограничить локальную точку отрезком рукояти с отступами от навершия и гарды. */
	FVector ClampPointToHandleLocal(const FVector& LocalPoint, float EndClearanceCm = 2.5f) const;

	/** Ближайшая точка на отрезке рукояти в мире (для подбора длинной рукояти и будущего 2H-хвата). */
	FVector GetClosestPointOnHandleWorld(const FVector& WorldPoint, float EndClearanceCm = 2.5f) const;

	// -------------------- задел под двуручный хват (без подключения ввода игрока)
	/** Захватить свободную часть рукояти второй рукой (будущий 2H-хват двуручника). */
	bool TrySecondaryGrabWith(USceneComponent* HandComponent, EControllerHand Hand);
	void ReleaseSecondaryGrab();
	bool IsSecondaryHeld() const { return bSecondaryHeld; }
	EControllerHand GetSecondaryHand() const { return SecondaryHand; }
	FVector GetSecondaryGripPointWorld() const;

	/** Поставить свободный меч в мировую позу (стартовая позиция / возврат на место). */
	void PlaceAtRest(const FTransform& WorldTransform);

	/** Скорость кончика лезвия в мире, см/с (по смещению за последний кадр). */
	float GetTipSpeed() const { return TipSpeed; }

	/** Длина лезвия в мире, см. */
	float GetBladeLength() const { return BladeLength; }

	// ----------------------------------------------------------------- свечение
	/** 0 — обычный меч, 1 — раскалённое лезвие (прозрачность 10 %, яркое свечение). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Weapon")
	void SetIgnition(float Alpha);

	float GetIgnition() const { return Ignition; }

	UFUNCTION(BlueprintCallable, Category = "Sao|Weapon")
	void SetIgnitionColor(const FLinearColor& InColor);

	const FLinearColor& GetIgnitionColor() const { return IgnitionColor; }

	/** Плавно погасить лезвие за Duration секунд (отмена/конец скилла). */
	/** Погасить свечение с задержкой (таймер живёт на мече, а не на способности). */
	void FadeIgnitionOutDelayed(float DelaySeconds, float DurationSeconds);

	void FadeIgnitionOut(float Duration);

	/** Дрожь меша при заряде: амплитуда на полном заряде (см) и частота (Гц). */
	void SetChargeShake(float InAmplitudeCm, float InFrequencyHz);

	// ------------------------------------------------------------------ хитбокс
	/** Во сколько раз расширить хитбокс по ширине (1 — обычный). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Weapon")
	void SetHitboxWidthScale(float Scale);

	float GetHitboxWidthScale() const { return HitboxWidthScale; }

	/** Принудительно разрешить урон (на выпаде) или вернуть обычные правила (по скорости). */
	void ForceDamageEnabled(bool bEnabled);

	/** Полуширина хитбокса при текущем масштабе, см (для самотеста). */
	float GetCurrentHitboxHalfWidth() const;

	// ------------------------------------------------------------------- урон
	/** Базовый урон меча: конечный = база * скорость * покрытие * зона. */
	float GetDamagePerHit() const { return DamagePerHit; }
	void SetDamagePerHit(float InDamage) { DamagePerHit = FMath::Max(InDamage, 0.0f); }

	/** Сменить меш меча на другой (новые мечи из ассетов). Геометрия лезвия — из bbox. */
	void SetWeaponMesh(UStaticMesh* NewMesh);

	/** Идёт ли принудительное окно урона (выпад скилла). */
	bool IsDamageForced() const { return bDamageForced; }

	/** Новый свип-детектор попаданий (скорость/покрытие/зона). */
	USaoBladeHitComponent* GetBladeHit() const { return BladeHit; }

	// ------------------------------------------------------------- настройки
	/** Материал свечения лезвия (M_SaoBladeIgnition). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	TObjectPtr<UMaterialInterface> IgnitionMaterial;

	/** Какой слот материала меша заменяется свечением (-1 — не заменять). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	int32 IgnitionMaterialSlot = 1;

	/** (Пере)создать MID свечения и навесить его на IgnitionMaterialSlot. */
	void RefreshIgnitionMaterial();

	/** Материал шлейфа (M_SaoTrail). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	TObjectPtr<UMaterialInterface> TrailMaterial;

	/** Пятка лезвия в локальной системе меша, см. Используется при bUseExplicitBladePoints. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	FVector BladeBaseLocal = FVector::ZeroVector;

	/** Кончик лезвия в локальной системе меша, см. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	FVector BladeTipLocal = FVector(100.0f, 0.0f, 0.0f);

	/** Если false — пятка/кончик считаются из bounding box'а меша (длинная ось). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	bool bUseExplicitBladePoints = false;

	/** При авто-выводе: считать ли «положительный» конец длинной оси кончиком. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	bool bAutoBladeTipAtPositiveEnd = true;

	/** Начало используемого отрезка рукояти (со стороны навершия) в локальных координатах меша, см. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	FVector HandleStartLocal = FVector(0.0f, 0.0f, 4.5f);

	/** Конец используемого отрезка рукояти (перед гардой) в локальных координатах меша, см. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	FVector HandleEndLocal = FVector(0.0f, 0.0f, 16.0f);

	/** Радиус обмотки рукояти в мировых сантиметрах (цель остановки фаланг). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	float HandleRadiusCm = 2.0f;

	/** Двуручное оружие: длинная рукоять допускает скользящий/позиционный хват и 2-ю руку. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	bool bTwoHanded = false;

	/** Если true — геометрия рукояти задана явно и не перетирается авто-выводом по мешу. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	bool bUseExplicitHandleGeometry = false;

	/** Полуширина хитбокса «в ширину» лезвия, см. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	float HitboxHalfWidth = 4.0f;

	/** Полуширина хитбокса «в толщину», см. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	float HitboxHalfThickness = 3.0f;

	/** Урон одного попадания (переопределяется настройками скиллов при спавне). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	float DamagePerHit = 25.0f;

	/** Минимальный интервал между попаданиями по одной и той же цели, сек. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	float DamageCooldownPerTarget = 0.35f;

	/** Сколько живёт «удар» после быстрого взмаха, сек: на это время хитбокс бьёт. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	float SwingDamageWindow = 0.20f;

	/**
	 * Старый урон «от касания». По умолчанию ВЫКЛЮЧЕН: урон считает
	 * USaoBladeHitComponent по скорости/покрытию/зоне (требование quizy 2026-11-18).
	 * Флаг оставлен, чтобы можно было сравнить поведение без пересборки.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Weapon")
	bool bUseLegacyContactDamage = false;

	/** Применить к мешу поправку хвата (позиция/поворот) — задаётся снаружи из ini. */
	void ApplyGripTransform(const FVector& Location, const FRotator& Rotation);

	/**
	 * Поворот «меш → кадр оружия»: клинок в +X, плоскость клинка в +Z.
	 * Корнем актора служит сам меш, поэтому этот поворот нельзя держать в относительном
	 * трансформе меша (его затирает любая установка поворота актора) — он складывается
	 * с позой при укладке/взятии (см. MakeActorTransformForFrame).
	 */
	FQuat GetGripAlignmentQuat() const;

	/**
	 * Трансформ актора для заданного «кадра оружия» (место + куда смотрит клинок):
	 * учитывает выравнивание хвата и смещение до рукояти.
	 */
	FTransform MakeActorTransformForFrame(const FTransform& Frame) const;

	/** Задать точку хвата (рукоять) в локальных координатах меша, см. */
	void SetGripPointLocal(const FVector& InGripPoint)
	{
		GripPointLocal = InGripPoint;
		DefaultGripPointLocal = InGripPoint;
	}

	const FVector& GetGripPointLocal() const { return GripPointLocal; }
	const FVector& GetHandleStartLocal() const { return HandleStartLocal; }
	const FVector& GetHandleEndLocal() const { return HandleEndLocal; }

	/** Текущий «кадр оружия» в мире (обратный к MakeActorTransformForFrame): позиция рукояти + ориентация клинка. */
	FTransform GetWeaponFrameWorld() const;

	/** Расстояние от точки хвата до гарды (BladeBaseResolved) в мировых сантиметрах. */
	float GetGripToBladeBaseDistanceCm() const;

	/**
	 * «Свободная физика»: меч лежит/падает как настоящий предмет (коллизия + RigidBody),
	 * а взятый в руку — выключается, иначе привязка к контроллеру конфликтует с симуляцией.
	 */
	void SetFreePhysics(bool bEnable);

	/** Идёт ли сейчас симуляция физики меша (для лога/самотеста). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Weapon")
	bool IsFreePhysics() const;

	// --------------------------------------------------- вес в руке и столкновения
	/**
	 * Вес меча в руке (требование quizy 2026-11-23): меш не липнет к контроллеру
	 * намертво, а догоняет руку пружиной — отставание от ускорения и доворот вокруг
	 * рукояти от угловой скорости. Плюс клинок сталкивается с миром: в лавку/стену
	 * он не входит, а через противника проходит на EnemyCollisionFactor.
	 */
	void SetHeldWeightEnabled(bool bEnable) { bHeldWeightEnabled = bEnable; }
	bool IsHeldWeightEnabled() const { return bHeldWeightEnabled; }

	/** Вибрация клинка от попадания: амплитуда (см), длительность (с). */
	void StartHitVibration(float AmplitudeCm, float DurationSec);

	/**
	 * Отскок после парирования (quizy 2026-12-01): клинок коротко отлетает от точки
	 * контакта и возвращается. Направление — в мире, переводим в систему крепления
	 * в момент вызова (рука/кость).
	 */
	void StartClashRecoil(const FVector& WorldDirection, float StrengthCm, float DurationSec);

	/** Столкновение клинков: сбросить накопленный свип, чтобы урон не «доехал» после отскока. */
	void NotifyClash(AActor* OtherOwner);

	/** Тактильный импульс в руку, которая держит меч (сила 0..1). */
	void PlayHeldHaptic(float Scale);

	/** Вибрация клинка: амплитуда и частота из ini. */
	void TriggerHitFeedback(float Strength01);

	/** Текущее отставание клинка от руки, см (для лога/тестов). */
	float GetHeldLagCm() const;

	/** Масса меча, кг (из [SaoVR.Skills] WeaponMassKg). */
	float GetHeldMassKg() const { return HeldMassKg; }

	/** Идёт ли сейчас вибрация клинка от попадания. */
	bool IsHitVibrating() const { return HitVibrationTime > 0.0f; }

	/** Последнее препятствие клинка в руке: имя актора и величина укора, см. */
	const FString& GetLastHeldBlockActor() const { return LastHeldBlockActor; }
	float GetLastHeldBlockCm() const { return LastHeldBlockPushCm; }

	/** Последний противник, через которого прошёл клинок (25% коллизия): имя и сопротивление, см. */
	const FString& GetLastHeldEnemyActor() const { return LastHeldEnemyActor; }
	float GetLastHeldEnemyDragCm() const { return LastHeldEnemyDragCm; }

	/** Сколько раз клинок получал отклик на попадание (для тестов). */
	int32 GetHitFeedbackCount() const { return HitFeedbackCount; }

	/**
	 * Сместить меш в системе координат родителя, сохранив «базу» для дрожи заряда.
	 * Нужно самотесту и отладке: если двигать актор напрямую, дрожь вернёт его назад.
	 */
	void SetMeshBaseRelativeLocation(const FVector& InLocation);

	/** Пересобрать геометрию лезвия и хитбокс (после смены меша/масштаба). */
	void RebuildBladeGeometry();

	/** Тик-независимая подстройка: вызывается, когда оружие пришло в движение. */
	void SetDamageThresholds(float InSwingTipSpeed);

protected:
	UFUNCTION()
	void HandleBladeBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	/** Удар свободного меча о мир (пол/стол): звук падения, с кулдауном от дребезга. */
	UFUNCTION()
	void HandleWeaponMeshHit(UPrimitiveComponent* HitComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

private:
	void ApplyHitboxShape();

	/** Вес в руке: пружина «догона» руки, доворот вокруг рукояти, столкновения. */
	void UpdateHeldWeight(float DeltaSeconds);

	/** Собрать и выставить трансформ меша: база + отставание + доворот + дрожь. */
	void RefreshMeshTransform(float DeltaSeconds);

	/** Укоротить ход клинка, если он упирается в мир (или в противника на 25 %). */
	void ClampHeldBlade(const FTransform& HandWorld, FVector& InOutRelativeLocation, const FQuat& RelativeRotation, float DeltaSeconds);

	/** Передать смещение упора/отскока кисти руки, чтобы рукоять не выезжала из ладони. */
	void SyncHeldHandClampOffset(const FVector& WorldOffset) const;

	/** Сбросить накопленную инерцию/вибрацию/историю свипа (при взятии, отпускании, телепорте). */
	void ResetHeldMotionState();

	/** Настройки веса/столкновений/вибрации из [SaoVR.Skills]. */
	void LoadHeldWeightSettings();

	/** Мост к шлейфу: отдаёт концы лезвия в мире. */
	bool GetBladeSpanForTrail(FVector& OutTip, FVector& OutBase);

	/** Нанести урон цели, если она ещё не получала его в этом окне. */
	void ApplyBladeHit(AActor* OtherActor);

	/** Попадание свипа: повесить на цель бледно-красную полосу по пути клинка. */
	void HandleBladeHit(AActor* Target, const FSaoDamageBreakdown& Breakdown, const TArray<FVector>& ContactPath);

	UPROPERTY(VisibleAnywhere, Category = "Sao|Weapon")
	TObjectPtr<UStaticMeshComponent> WeaponMesh;

	UPROPERTY(VisibleAnywhere, Category = "Sao|Inventory")
	TObjectPtr<USaoInventoryItemComponent> InventoryItem;

	UPROPERTY(VisibleAnywhere, Category = "Sao|Weapon")
	TObjectPtr<UBoxComponent> BladeHitBox;

	UPROPERTY(VisibleAnywhere, Category = "Sao|Weapon")
	TObjectPtr<USaoBladeTrailComponent> Trail;

	/** Свип-детектор попаданий: скорость клинка, покрытие хитбокса, зона тела. */
	UPROPERTY(VisibleAnywhere, Category = "Sao|Weapon")
	TObjectPtr<USaoBladeHitComponent> BladeHit;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> IgnitionDynamic;

	/**
	 * Копия меша поверх клинка для свечения, когда у меча нет отдельного слота
	 * материала (IgnitionSlot=-1). Иначе свечение просто негде взять.
	 */
	UPROPERTY(VisibleAnywhere, Category = "Sao|Weapon")
	TObjectPtr<UStaticMeshComponent> IgnitionMesh;

	/** Пятка/кончик, посчитанные один раз при RebuildBladeGeometry. */
	FVector BladeBaseResolved = FVector::ZeroVector;
	FVector BladeTipResolved = FVector(100.0f, 0.0f, 0.0f);
	float BladeLength = 100.0f;

	FVector PrevTip = FVector::ZeroVector;
	bool bHasPrevTip = false;
	float TipSpeed = 0.0f;

	/** Переиспользуемый буфер перекрытий: окно урона не аллоцирует TArray каждый кадр. */
	TArray<AActor*> OverlapBuffer;

	float Ignition = 0.0f;
	FLinearColor IgnitionColor = FLinearColor::White;

	float FadeOutSpeed = 0.0f; // >0 — идёт гашение, Alpha/сек
	float ChargeShakeAmplitude = 0.0f;
	float ChargeShakeFrequency = 17.0f;
	float ShakeTime = 0.0f;
	FVector MeshBaseRelativeLocation = FVector::ZeroVector;
	FRotator MeshBaseRelativeRotation = FRotator::ZeroRotator;

	float HitboxWidthScale = 1.0f;
	bool bDamageForced = false;
	float SwingTipSpeedThreshold = 260.0f;
	double LastSwingTime = -1000.0;

	// -------------------------------------------- вес в руке, столкновения, вибрация
	/** Дрожь заряда и вибрация попадания — в системе руки (родителя меша). */
	FVector ChargeShakeOffsetLocal = FVector::ZeroVector;
	FVector HitVibrationOffsetLocal = FVector::ZeroVector;
	float HitVibrationTime = 0.0f;
	float HitVibrationDuration = 0.0f;
	float HitVibrationAmplitude = 0.0f;
	float HitVibrationPhase = 0.0f;

	// Отскок от парирования: смещение в системе крепления меша, гаснет за RecoilDuration.
	FVector ClashRecoilDirLocal = FVector::ZeroVector;
	FVector ClashRecoilOffsetLocal = FVector::ZeroVector;
	float ClashRecoilTime = 0.0f;
	float ClashRecoilDuration = 0.0f;
	float ClashRecoilStrengthCm = 0.0f;
	int32 HitFeedbackCount = 0;

	/** Отставание рукояти и доворот вокруг неё — в системе руки. */
	FVector HeldLagLocal = FVector::ZeroVector;
	FQuat HeldTiltLocal = FQuat::Identity;

	/** Кинематика руки: по ней считается, насколько меч отстаёт. */
	FVector PrevHandWorldLocation = FVector::ZeroVector;
	FVector PrevHandVelocity = FVector::ZeroVector;
	FVector SmoothedHandVelocity = FVector::ZeroVector;
	FVector SmoothedHandAccel = FVector::ZeroVector;
	FQuat PrevHandWorldRotation = FQuat::Identity;
	bool bHasPrevHandXform = false;

	/** Прошлое положение клинка в мире — от него идёт свип столкновений. */
	FVector PrevHeldBladeBase = FVector::ZeroVector;
	FVector PrevHeldBladeTip = FVector::ZeroVector;
	FVector PrevHeldBladeMid = FVector::ZeroVector;
	FQuat PrevHeldBladeQuat = FQuat::Identity;
	bool bHasPrevHeldBlade = false;

	/** Прошлое желаемое (без упора) положение клинка — для честной скорости удара без ложного 100+ м/с от смещения упора. */
	FVector PrevDesiredBladeBase = FVector::ZeroVector;
	FVector PrevDesiredBladeTip = FVector::ZeroVector;
	bool bHasPrevDesiredBlade = false;

	/** Полный мировой сдвиг меча в руке от коллизий (EnemyPush + SmoothedWorldPush). */
	FVector LastHeldClampOffsetWorld = FVector::ZeroVector;

	/** Последний физический трансформ меша в системе руки (до добавления вибрации/дрожи). */
	FVector LastPhysicalRelLocation = FVector::ZeroVector;
	FQuat LastPhysicalRelRotation = FQuat::Identity;
	bool bHasPhysicalRelXform = false;

	/** Последнее препятствие, в которое упёрся клинок в руке. */
	FString LastHeldBlockActor;
	float LastHeldBlockPushCm = 0.0f;
	FVector SmoothedWorldPush = FVector::ZeroVector;
	bool bWasWorldBlocked = false;

	/** Один звук взмаха на переход «тихо -> быстро» (сброс на торможении). */
	bool bSwingWhooshArmed = false;

	/** Пауза между звуками взмаха, с: защита от двойного свиста из-за тремора. */
	double NextSwingWhooshTime = 0.0;

	/** Не чаще одного стука свободного меча в 0.18 с. */
	double NextWeaponClatterTime = 0.0;

	/** Последний противник, через которого прошёл клинок (25% коллизия). */
	FString LastHeldEnemyActor;
	float LastHeldEnemyDragCm = 0.0f;
	double LastContactBuzzTime = -1000.0;

	/** Настройки веса и столкновений (ini [SaoVR.Skills]). */
	bool bHeldWeightEnabled = true;
	float HeldMassKg = 2.0f;
	float HeldLagCmPerKgPerG = 0.35f;
	float HeldMaxLagCm = 4.0f;
	float HeldMaxTiltDeg = 9.0f;
	float HeldTiltDegPerKgPerRadPerSec = 2.0f;
	float HeldSwingTiltDegPerKgPerG = 1.5f;
	float HeldFollowRate = 18.0f;
	float HeldDroopCmPerKg = 0.35f;
	float HeldBladeRadiusCm = 1.6f;
	float HeldWorldCollisionFactor = 1.0f;
	float EnemyCollisionFactor = 0.25f;
	float HitVibrationAmplitudeCm = 0.7f;
	float HitVibrationFrequencyHz = 32.0f;
	float HitVibrationDurationSec = 0.14f;
	float HitHapticScale = 0.9f;

	/** Хват: пока false — меч свободный объект, слоты/скиллы не работают. */
	bool bHeld = false;
	EControllerHand HeldHand = EControllerHand::Right;
	TWeakObjectPtr<USceneComponent> HeldComponent;

	/** Точка хвата в локальных координатах меша (рукоять, чуть ниже гарды). */
	FVector GripPointLocal = FVector(0.0f, 0.0f, 5.0f);

	/** Базовая точка хвата по умолчанию (восстанавливается при выпускании двуручника). */
	FVector DefaultGripPointLocal = FVector(0.0f, 0.0f, 5.0f);

	/** Задел под вторую руку (состояние 2H-хвата для двуручных мечей). */
	bool bSecondaryHeld = false;
	EControllerHand SecondaryHand = EControllerHand::Left;
	TWeakObjectPtr<USceneComponent> SecondaryHandComponent;
	FVector SecondaryGripPointLocal = FVector::ZeroVector;

	TMap<TWeakObjectPtr<AActor>, double> LastDamageTimePerTarget;
};