// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "SaoEntityCull.generated.h"

class FAutoConsoleCommand;

/**
 * Entity culling для сущностей, которых на карте много, а игрок видит единицы:
 * кабаны/мобы, эффекты, маркеры, декоративные акторы.
 *
 * Что делает (и чего не делает):
 *  - дальше TickDistanceCm актёр перестаёт тикать и получает CustomTimeDilation < 1
 *    (анимация и CharacterMovement замедляются плавно, без телепорта и без «стоп-кадра»);
 *  - дальше HiddenDistanceCm актёр скрывается полностью (рендер, тени, вклад в draw calls);
 *  - спавн/деспавн по дистанции здесь НАМЕРЕННО не делается: это меняет состояние мира
 *    (потеря HP, агро, лут) и требует решения геймплея, а не оптимизации. Скрытие и
 *    замедление обратимы и не меняют логику.
 *
 * Почему не тикает сам компонент: тогда каждый такой актор всё равно просыпается каждый
 * кадр. Тик идёт в USaoEntityCullSubsystem с шагом 0.25 с — на 30 сущностях это 120
 * проверок в секунду вместо 2700.
 *
 * Как подключать (одна строка, чужие классы не ломаются):
 *   Cull = CreateDefaultSubobject<USaoEntityCullComponent>(TEXT("SaoCull"));
 * или в редакторе добавить компонент на актор, или повесить тег "Sao.Cull" на актор
 * уровня — подсистема сама подхватит его с дистанциями по умолчанию.
 */
UCLASS(ClassGroup = (SaoVR), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoEntityCullComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoEntityCullComponent();

	/** Ближе этого расстояния от глаз до актора тик включён, анимация нормальная (см). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SaoVR|Cull")
	float NearbyDistanceCm = 3000.0f;

	/** Дальше этого актор скрывается целиком (см). 0 или меньше — никогда не скрывать. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SaoVR|Cull")
	float HiddenDistanceCm = 12000.0f;

	/** CustomTimeDilation для дальней зоны: 0.25 = анимация в 4 раза медленнее. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SaoVR|Cull")
	float FarTimeDilation = 0.25f;

	/** Дать актору тикать в ближней зоне. Выключать, если актор не тикает вовсе. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SaoVR|Cull")
	bool bCullTick = true;

	/** Скрывать актор в дальней зоне (тени и draw calls тоже уходят). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SaoVR|Cull")
	bool bCullRender = true;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Радиус, внутри которого сущность обязана быть видимой и тикать. */
	float GetNearbyDistanceCm() const { return NearbyDistanceCm; }
	float GetHiddenDistanceCm() const { return bCullRender ? HiddenDistanceCm : 0.0f; }
	float GetFarTimeDilation() const { return FMath::Clamp(FarTimeDilation, 0.01f, 1.0f); }
	bool IsCullTickEnabled() const { return bCullTick; }
};

/**
 * Мир-подсистема, которая раз в TickInterval секунд пересчитывает «близко/далеко»
 * для всех зарегистрированных сущностей и переключает им тик/рендер.
 *
 * Работает только в игре и PIE (как USaoPerfSubsystem): редакторский мир не тикает зря.
 * Когда регистраций нет, IsTickable() возвращает false и подсистема не стоит ни такта.
 *
 * Тег уровня "Sao.Cull": актор подхватывается автоматически с дистанциями
 * 3000/12000 см и FarTimeDilation 0.25. Это позволяет включить каллинг для BP или
 * ещё не переписанных классов без правки их кода.
 */
UCLASS()
class SAO_VR_API USaoEntityCullSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// UWorldSubsystem
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	/** Регистрация компонента (зовётся из USaoEntityCullComponent::BeginPlay). */
	void RegisterComponent(USaoEntityCullComponent* Component);
	void UnregisterComponent(USaoEntityCullComponent* Component);

	/** Число сущностей под управлением, из них «далеко» и скрытых (для SaoCull.Status). */
	void GetStats(int32& OutTotal, int32& OutFar, int32& OutHidden) const;

	/** Шаг проверки: 0.25 с. Меньше — точнее, дороже; больше 1 с — заметно вблизи. */
	static constexpr float CheckIntervalSeconds = 0.25f;

	/** Дистанции по умолчанию для акторов с тегом Sao.Cull. */
	static constexpr float DefaultNearbyCm = 3000.0f;
	static constexpr float DefaultHiddenCm = 12000.0f;
	static constexpr float DefaultFarDilation = 0.25f;

private:
	struct FEntry
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<USaoEntityCullComponent> Component;
		float NearbyCm = DefaultNearbyCm;
		float HiddenCm = DefaultHiddenCm;
		float FarDilation = DefaultFarDilation;
		bool bCullTick = true;
		/** Текущее состояние, чтобы не звать SetActorHiddenInGame каждый проход. */
		bool bIsFar = false;
		bool bIsHidden = false;
		/** Каким актор был ДО каллинга: возвращаем ровно это, чужих решений не меняем. */
		bool bBaseTickEnabled = true;
		bool bBaseHidden = false;
	};

	void AddTaggedActorsOnce();
	void ApplyState(FEntry& Entry, bool bFar, bool bHidden, bool bForce);
	static bool IsCulledLocallyControlledPawn(const AActor* Actor, const AActor* ViewPawn);

	TArray<FEntry> Entries;
	float TimeAccumulator = 0.0f;
	float LogAccumulator = 0.0f;
	bool bScannedTags = false;
	/** Initialize() уже прошёл: до этого Tick не имеет права работать. */
	bool bWorldReady = false;
	/** Живёт от Initialize до Deinitialize; nullptr в мире без подсистемы. */
	FAutoConsoleCommand* StatusCommandHandle = nullptr;
};