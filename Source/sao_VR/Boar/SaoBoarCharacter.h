// Copyright Epic Games, Inc. All Rights Reserved.
//
// Первый настоящий противник — кабан из SAO (Frenzy Boar).
//
// Почему от ASaoHostilityCharacter, а не «с нуля на ACharacter»: база уже даёт
// UHealthComponent (общий пул HP проекта), USaoHostilityComponent с ролью Mob
// (красный ромб над серединой тела) и штатный TakeDamage -> HealthComponent.
// Урон от клинка приходит в UHealthComponent::ApplyDamage напрямую из
// USaoBladeHitComponent, поэтому важно, чтобы это был ТОТ ЖЕ компонент — он и есть.
//
// Что здесь, а что в контроллере:
//   * здесь — тело: капсула r=55/hh=70, меш кабана, скорость 380, доворот к цели,
//     видимость игрока, укус, поза замаха, сущностное отсечение (entity culling)
//     и смерть с осколками;
//   * в ASaoBoarAIController — FSM Idle -> Patrol -> Chase -> Attack -> Return/Dead.
// Разделение нужно потому, что тик мозга должен глохнуть ровно вместе с телом:
// дальше 25 м от игрока не тикает ни то, ни другое (требование про culling).
//
// Меш: /Game/SaoAssets/Boar/SM_SaoBoar (собран Tools/assetgen/build_boar.py).
// Если ассета нет (импорт не запускали), остаётся цилиндр базы, растянутый под
// кабана — геймплей не блокируется, в лог пишется предупреждение.

#pragma once

#include "CoreMinimal.h"
#include "Boar/SaoBoarTypes.h"
#include "Hostility/SaoHostilityCharacter.h"

#include "SaoBoarCharacter.generated.h"

class ASaoBoarAIController;
class UAnimSequence;
class UHealthComponent;
class USaoHealthBeltComponent;
class USaoMobDeathComponent;
class USceneComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;

/** Кабан умер: событие для спавнера, звука и статистики. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSaoBoarDied, AActor*, Killer, AController*, KillerController);

UCLASS()
class SAO_VR_API ASaoBoarCharacter : public ASaoHostilityCharacter
{
	GENERATED_BODY()

public:
	ASaoBoarCharacter();

	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/**
	 * Урон по кабану. База уже отправляет его в UHealthComponent, поэтому
	 * переопределение нужно только чтобы разбудить спящего кабана: спать он
	 * может и в момент, когда игрок нанёс удар с дальней дистанции.
	 */
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent,
		class AController* EventInstigator, AActor* DamageCauser) override;

	UPROPERTY(BlueprintAssignable, Category = "Sao|Boar")
	FSaoBoarDied OnBoarDied;

	// ------------------------------------------------------------------ запросы

	UFUNCTION(BlueprintPure, Category = "Sao|Boar")
	bool IsDead() const;

	/** Горизонталь игнорируется: кабан решает по прямой дистанции до игрока. */
	UFUNCTION(BlueprintPure, Category = "Sao|Boar")
	float GetPlayerDistanceCm() const;

	UFUNCTION(BlueprintPure, Category = "Sao|Boar")
	bool IsPlayerWithin(float RadiusCm) const;

	/** Прямая видимость: трасса от «глаз» кабана к глазам игрока, ECC_Visibility. */
	UFUNCTION(BlueprintPure, Category = "Sao|Boar")
	bool HasLineOfSightToPlayer() const;

	UFUNCTION(BlueprintPure, Category = "Sao|Boar")
	AActor* GetPlayerTarget() const;

	UFUNCTION(BlueprintPure, Category = "Sao|Boar")
	FVector GetHomeLocation() const { return HomeLocation; }

	UFUNCTION(BlueprintPure, Category = "Sao|Boar")
	ASaoBoarAIController* GetBoarController() const;

	UFUNCTION(BlueprintPure, Category = "Sao|Boar")
	ESaoBoarState GetBrainState() const;

	/**
	 * Скелетный меш кабана (SK_FrenzyBoar + клипы Anim_*).
	 * Старый процедурный статик-меш BodyMesh остаётся на месте, но скрыт:
	 * менять базовый тип уже сохранённого в карте компонента нельзя — UE падает
	 * на Serial size mismatch. Поэтому новый тип живёт отдельным компонентом,
	 * который появляется и у сохранённых в L_TownOfBeginnings акторов.
	 */
	UFUNCTION(BlueprintPure, Category = "Sao|Boar|Anim")
	USkeletalMeshComponent* GetBoarSkeletalMesh() const { return SkeletalMesh; }

	/** Какое имя клипа играет сейчас — для логов и SaoBoar.Status. */
	UFUNCTION(BlueprintPure, Category = "Sao|Boar|Anim")
	FString GetCurrentAnimName() const;

	/** Текущая скорость проигрывания клипа (её ставит UpdateAnimation). */
	UFUNCTION(BlueprintPure, Category = "Sao|Boar|Anim")
	float GetCurrentAnimRate() const { return CurrentAnimRate; }

	UFUNCTION(BlueprintPure, Category = "Sao|Boar|Death")
	USaoMobDeathComponent* GetMobDeathComponent() const { return MobDeathComponent; }

	/** Парящий HP-пояс вокруг кабана (скрывается сразу при смерти и возвращается при респавне). */
	UFUNCTION(BlueprintPure, Category = "Sao|Boar|Health")
	USaoHealthBeltComponent* GetHealthBelt() const { return HealthBelt; }

	// --------------------------------------------------- параметры для мозга
	// Контроллер читает настройки тела через эти геттеры, а не через UPROPERTY
	// напрямую: тогда числа остаются в одном месте (класс кабана), а FSM не
	// дублирует их у себя. Мы намеренно НЕ UFUNCTION: Python/BP читают те же
	// значения из самих UPROPERTY, а лишняя рефлексия тут не нужна.
	float GetChaseRadiusCm() const { return ChaseRadiusCm; }
	float GetAttackReachCm() const { return AttackReachCm; }
	float GetAttackDamage() const { return AttackDamage; }
	float GetWindupSeconds() const { return AttackWindupSeconds; }
	float GetAttackCooldownSeconds() const { return AttackCooldownSeconds; }
	float GetPatrolRadiusCm() const { return PatrolRadiusCm; }
	int32 GetPatrolPointCount() const { return PatrolPointCount; }

	// ----------------------------------------------------------------- действия

	/** Укус: 25 урона в общий UHealthComponent игрока (требование quizy 2026-12-04). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Boar")
	void ApplyBite();

	/** Красные глаза на замахе: горят, пока кабан готовит укус. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Boar|Combat")
	void SetEyeGlowVisible(bool bVisible);

	UFUNCTION(BlueprintPure, Category = "Sao|Boar|Combat")
	bool IsEyeGlowVisible() const { return bEyeGlowVisible; }

	/** Морда/клыки в мире: по ней проверяется парирование укуса. */
	UFUNCTION(BlueprintPure, Category = "Sao|Boar|Combat")
	FVector GetMuzzleLocation() const;

	/** Лезвие игрока перед клыками в момент укуса? Точка контакта — OutParryPoint. */
	bool TryParryBite(AActor* Player, FVector& OutParryPoint) const;

	/** Кому смотреть в морду. nullptr — доворачиваться по вектору движения. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Boar")
	void SetLookTarget(AActor* Target);

	/** Поза замаха: приседание и наклон корпуса на AttackWindupSeconds. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Boar")
	void PlayAttackWindup();

	/** Рык агрессии: зовётся мозгом на переходе в Chase, с кулдауном от спама. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Boar")
	void PlayAggroRoar();

	UFUNCTION(BlueprintCallable, Category = "Sao|Boar")
	void StopAttackWindup();

	/** Кабана ударили: просыпаемся и злимся, даже если игрок далеко. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Boar")
	void NotifyDamagedBy(AActor* DamageCauser);

	/** Сущностное отсечение: тик тела и мозга включается/выключается парой. */
	void WakeBrain();
	void SleepBrain();

	UFUNCTION(BlueprintPure, Category = "Sao|Boar")
	bool IsBrainAwake() const { return bBrainAwake; }

	// -------------------------------------------------------------- параметры

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Health", meta = (ClampMin = "1.0"))
	float BoarMaxHealth = 150.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Health", meta = (ClampMin = "0.5"))
	float RespawnDelayAfterDeath = 8.0f;

	/** Радиус парящей дуги HP-пояса вокруг кабана, см (больше полудлины туши ~90 см, чтобы не клиппать в морду). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Health", meta = (ClampMin = "20.0"))
	float HealthBeltRadiusCm = 94.0f;

	/** Высота полосы HP-пояса, см (-35% от 8.5 см; дуга 78° приходит из SM_SaoHealthBar). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Health", meta = (ClampMin = "1.0"))
	float HealthBeltHeightCm = 5.525f;

	/** Смещение пояса по Z от центра капсулы, см (минус — на уровне холки/груди кабана). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Health")
	float HealthBeltZOffsetCm = -12.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Movement", meta = (ClampMin = "1.0"))
	float RunSpeedCmPerSecond = 380.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Movement", meta = (ClampMin = "10.0"))
	float TurnRateDegPerSecond = 240.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Movement", meta = (ClampMin = "50.0"))
	float PatrolRadiusCm = 400.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Movement", meta = (ClampMin = "1"))
	int32 PatrolPointCount = 4;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Awareness", meta = (ClampMin = "100.0"))
	float ChaseRadiusCm = 900.0f;

	/** Дальше этого тик кабана полностью выключается (entity culling). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Awareness", meta = (ClampMin = "500.0"))
	float CullingDistanceCm = 2500.0f;

	/** Как часто просыпающийся кабан проверяет дистанцию до игрока. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Awareness", meta = (ClampMin = "0.05"))
	float CullingRecheckSeconds = 0.25f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Combat", meta = (ClampMin = "50.0"))
	float AttackReachCm = 220.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Combat", meta = (ClampMin = "0.0"))
	float AttackDamage = 25.0f;

	/** Радиус, в котором лезвие перед мордой считается парированием укуса, см. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Combat", meta = (ClampMin = "10.0"))
	float BiteParryRadiusCm = 42.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Combat", meta = (ClampMin = "0.05"))
	float AttackWindupSeconds = 0.45f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Combat", meta = (ClampMin = "0.1"))
	float AttackCooldownSeconds = 1.2f;

	/** Масштаб меша: 1.0 соответствует FBX из build_boar.py (177 см по длине). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Mesh", meta = (ClampMin = "0.05"))
	float BoarMeshScale = 1.0f;

	/** Насколько корпус приседает в замахе, см. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Mesh")
	float WindupDropCm = 8.0f;

	/** Наклон корпуса в замахе, градусы (минус — носом вниз). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Mesh")
	float WindupPitchDeg = 12.0f;

	// ------------------------------------------------------------ анимации
	// Скелетный меш из Tools/assetgen/boar_frenzy_custom: ~179 см по
	// длине, ~97 см в холке, морда +X, копыта на z=0, деформ-костей 32, 3 LOD.

	/** Масштаб скелетного меша: FBX уже 177–180 см, 1.0 — «как есть». */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Anim", meta = (ClampMin = "0.1"))
	float SkeletalMeshScale = 1.0f;

	/** Скорость, на которую рассчитан клип Anim_Walk (см/с): от неё считается play rate. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Anim", meta = (ClampMin = "10.0"))
	float WalkClipSpeedCmPerSecond = 170.0f;

	/** Скорость, на которую рассчитан клип Anim_Run (см/с). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Anim", meta = (ClampMin = "10.0"))
	float RunClipSpeedCmPerSecond = 330.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Anim", meta = (ClampMin = "0.1"))
	float MinAnimPlayRate = 0.6f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Anim", meta = (ClampMin = "0.1"))
	float MaxAnimPlayRate = 2.0f;

	/** Ускорение клипа замаха: 1.0 = как в Blender (1.30 с). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Anim", meta = (ClampMin = "0.1"))
	float AttackAnimPlayRate = 1.0f;

	/** Сколько секунд кабан залагивает в текущей позе перед глитчем. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Death", meta = (ClampMin = "0.0"))
	float DeathLagSeconds = 1.0f;

	/** Длительность сине-бирюзового глитч-эффекта перед распадом на осколки, с. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Death", meta = (ClampMin = "0.05"))
	float DeathGlitchSeconds = 0.60f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Death", meta = (ClampMin = "4"))
	int32 DeathShardCount = 36;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Death", meta = (ClampMin = "0.1"))
	float DeathShardsLifeSeconds = 1.2f;

	/** Награда за убийство кабана для окна Result (Exp / Col / Items). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Reward", meta = (ClampMin = "0"))
	int32 RewardExp = 352;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Reward", meta = (ClampMin = "0"))
	int32 RewardCol = 180;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Boar|Reward", meta = (ClampMin = "0"))
	int32 RewardItems = 1;

protected:
	/** Смерть: залагивание -> сине-бирюзовый глитч -> бирюзовые осколки и скрытие тела. */
	UFUNCTION()
	void HandleBoarDied(AActor* Killer, AController* KillerController);

	/** Кабан снова живой (респавн базы): вернуть меш и мозг. */
	void HandleBoarRevived();

	/** Тело исчезает сразу после глитч-эффекта (в момент появления осколков). */
	void HideCorpse();

	/** Докрутить доворот, позу замаха и гейт тика. */
	void UpdateFacing(float DeltaSeconds);
	void UpdateAttackPose(float DeltaSeconds);
	void UpdateCulling();

	/**
	 * Подобрать клип под состояние FSM и включить его (без AnimBP — single node).
	 * Вызывается из Tick каждую кадру, но PlayAnimation дёргается только на
	 * смену клипа: PlayAnimation перезапускает клип с нуля.
	 */
	void UpdateAnimation(float DeltaSeconds);

	/** Поставить шары глаз в глазницы по rest-позе кости Head. */
	void PlaceEyeGlowOnHead();

	/** Копыта: шаг на каждые HoofStrideCm фактического пути (только на земле). */
	void UpdateHoofAudio(float DeltaSeconds);

	/** Запустить клип с нужной скоростью; null-safe. */
	void PlayBoarAnim(UAnimSequence* Sequence, bool bLoop, float InPlayRate);

	/** Скелетный меш кабана: единственный видимый корпус (BodyMesh скрыт). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Boar|Anim")
	TObjectPtr<USkeletalMeshComponent> SkeletalMesh = nullptr;

	/** Глаза-угли: красный unlit-шар на кости Head, включается на замахе. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Boar|Combat")
	TObjectPtr<UStaticMeshComponent> EyeGlowLeft = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Boar|Combat")
	TObjectPtr<UStaticMeshComponent> EyeGlowRight = nullptr;

	bool bEyeGlowVisible = false;
	bool bHeadCalibrated = false;
	FVector MuzzleLocalInHead = FVector::ZeroVector;

	/** Компонент 3-фазной смерти моба (залагивание -> глитч -> бирюзовые осколки). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Boar|Death")
	TObjectPtr<USaoMobDeathComponent> MobDeathComponent = nullptr;

	/** Парящий HP-пояс (как у спарринг-груш и манекенов), подогнан под габариты кабана. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Boar|Health")
	TObjectPtr<USaoHealthBeltComponent> HealthBelt = nullptr;

	/** Клипы из /Game/SaoAssets/FrenzyBoar. Грузятся в конструкторе: ассеты жёсткие. */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> AnimIdle = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> AnimWalk = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> AnimRun = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> AnimAttack = nullptr;

	/** Какой клип запущен сейчас (для «не перезапускать» и для лога). */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> CurrentAnim = nullptr;

	/** Последнее состояние FSM, под которое выбран клип. */
	ESaoBoarState AnimState = ESaoBoarState::Dead;

	/** Скорость проигрывания, выставленная последним UpdateAnimation. */
	float CurrentAnimRate = 1.0f;

	/** Таймер респавна кабана после смерти. */
	FTimerHandle BoarRespawnTimer;

	/** Просыпающийся кабан проверяет дистанцию (тик самого актора в это время спит). */
	void RecheckAwareness();

	/** Точка «глаз» кабана для трассы видимости. */
	FVector GetEyeLocation() const;

	/** Куда смотреть в морду (игрок в погоне). Не двигает кабаном сам. */
	TWeakObjectPtr<AActor> LookTarget;

	/** Кто наносил урон последним: по нему берём провокатора для агро-лога. */
	TWeakObjectPtr<AActor> LastDamageCauser;

	/** Убийца на время между началом смерти и распадом на осколки (уведомление Result). */
	TWeakObjectPtr<AActor> LastDeathKiller;
	TWeakObjectPtr<AController> LastDeathKillerController;
	bool bPendingKillNotification = false;

	FVector HomeLocation = FVector::ZeroVector;
	FTimerHandle WakeTimer;

	float CachedPlayerDistanceCm = TNumericLimits<float>::Max();
	float AttackPoseAlpha = 0.0f;
	bool bBrainAwake = true;
	bool bAttackPoseActive = false;
	bool bDeathHandled = false;

	/** Копыта: накопленный путь и время последнего шага (см/с). */
	float HoofDistanceAccumCm = 0.0f;
	double NextHoofSoundTime = 0.0;

	/** Рык агрессии не чаще раза в 3 с: иначе FSM дребезжит и кабан хрипит без умолку. */
	double NextAggroRoarTime = 0.0;

	/** Визг боли не чаще 0.7 с, иначе серия ударов сливается в один вой. */
	double NextHurtSoundTime = 0.0;
};