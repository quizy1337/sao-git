// Copyright Epic Games, Inc. All Rights Reserved.
//
// Центральный звуковой канал проекта.
//
// Почему отдельная подсистема, а не вызовы UGameplayStatics по классам:
//   * один список событий (ESaoSound) — видно, какие моменты игры озвучены, а какие нет;
//   * варианты одного события (шаги, взмахи, попадания) выбираются случайно, поэтому
//     повтор не звучит как заевшая пластинка;
//   * 3D-затухание настраивается один раз на категорию (бой/существо/мир), а не в каждом
//     классе, и остаётся одинаковым для всех источников;
//   * загрузка ассетов идёт в Initialize (вне кадра), в Tick не тратится ни одной строки;
//   * SaoAudio.Status и SaoAudio.Play дают плейтесту машинно-читаемое доказательство,
//     что звук действительно загружен и сработал.
//
// Ассеты: /Game/SaoAssets/Audio/<категория>/S_*.usound (CC0, см. Tools/audio_import/SOURCES.md).
// Пути можно переопределить в [SaoVR.Audio] (DefaultGame.ini), не пересобирая игру.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

#include "SaoAudioSubsystem.generated.h"

class USoundAttenuation;
class USoundBase;

/** Звуковое событие игры. Порядок = порядок категорий в списке по умолчанию. */
UENUM(BlueprintType)
enum class ESaoSound : uint8
{
	// --- локомоция игрока
	StepStone		UMETA(DisplayName = "Шаг по камню"),
	Jump			UMETA(DisplayName = "Прыжок"),
	Land			UMETA(DisplayName = "Приземление"),
	WindLoop		UMETA(DisplayName = "Ветер скорости"),

	// --- бой и оружие
	SwingBlade		UMETA(DisplayName = "Взмах меча"),
	HitFlesh		UMETA(DisplayName = "Попадание по телу"),
	HitWood			UMETA(DisplayName = "Попадание по дереву"),
	ShieldBlock		UMETA(DisplayName = "Блок щита"),
	GrabWeapon		UMETA(DisplayName = "Хват оружия"),
	WeaponDrop		UMETA(DisplayName = "Падение оружия"),
	BladeTap		UMETA(DisplayName = "Стук клинка о мир"),

	// --- существа
	Hoof			UMETA(DisplayName = "Копыто кабана"),
	BoarRoar		UMETA(DisplayName = "Рык кабана"),
	BoarSnarl		UMETA(DisplayName = "Замах кабана"),
	BoarBite		UMETA(DisplayName = "Укус кабана"),
	BoarHurt		UMETA(DisplayName = "Боль кабана"),
	MobAttack		UMETA(DisplayName = "Атака моба"),
	MobHurt			UMETA(DisplayName = "Боль моба"),

	// --- игрок: урон, смерть, лечение
	PlayerHurt		UMETA(DisplayName = "Боль игрока"),
	Heartbeat		UMETA(DisplayName = "Сердцебиение"),
	Heal			UMETA(DisplayName = "Лечение"),
	MobGlitch		UMETA(DisplayName = "Глитч смерти моба"),
	MobShatter		UMETA(DisplayName = "Осколки моба"),
	PlayerShatter	UMETA(DisplayName = "Осколки игрока"),
	Revive			UMETA(DisplayName = "Возрождение"),

	// --- скиллы
	SkillCharge		UMETA(DisplayName = "Заряд скилла"),
	SkillReady		UMETA(DisplayName = "Скилл готов"),
	SkillDash		UMETA(DisplayName = "Рывок"),
	CrossWaveLaunch	UMETA(DisplayName = "Запуск волны"),
	CrossWaveHit	UMETA(DisplayName = "Попадание волны"),

	// --- UI
	MenuOpen		UMETA(DisplayName = "Меню открылось"),
	MenuClose		UMETA(DisplayName = "Меню закрылось"),
	UiClick			UMETA(DisplayName = "Клик UI"),
	UiSelect		UMETA(DisplayName = "Выбор UI"),
	UiBack			UMETA(DisplayName = "Назад UI"),

	Count			UMETA(Hidden)
};

/** Один банк события: варианты, затухание и счётчик срабатываний. */
USTRUCT()
struct FSaoSoundBank
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<TObjectPtr<USoundBase>> Sounds;

	/** null — звук 2D (шаги/UI/собственное тело): не зависит от позиции в мире. */
	UPROPERTY()
	TObjectPtr<USoundAttenuation> Attenuation;

	/** Сколько раз событие реально играло (для SaoAudio.Status и плейтестов). */
	int32 PlayCount = 0;
};

UCLASS()
class SAO_VR_API USaoAudioSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Подсистема ближайшего мира; null, если мира нет (CDO, teardown). */
	static USaoAudioSubsystem* Get(const UObject* WorldContext);

	/**
	 * Проиграть событие как 2D: шаги, UI, собственное тело игрока.
	 * Volume уже включает громкость категории; PitchJitter — случайный разброс высоты.
	 */
	void PlaySfx(ESaoSound Sound, float Volume = 1.0f, float PitchJitter = 0.06f);

	/**
	 * Проиграть событие в точке мира с затуханием категории.
	 * Для ударов, существ, осколков и волн: в VR источник должен быть слышен со стороны.
	 */
	void PlaySfxAt(ESaoSound Sound, const FVector& Location, float Volume = 1.0f,
		float PitchJitter = 0.06f);

	/** Есть ли у события хотя бы один загруженный вариант. */
	bool IsLoaded(ESaoSound Sound) const;

	/** Первый вариант события (для одновременного цикла, например сердцебиения). */
	USoundBase* GetSoundAsset(ESaoSound Sound) const;

	/** Сколько вариантов загружено (0 — событие молчит). */
	int32 GetVariantCount(ESaoSound Sound) const;

	int32 GetPlayCount(ESaoSound Sound) const;

	/** Сколько всего событий без звука (для регрессии: должно быть 0). */
	int32 CountMissingEvents() const;

	/** Строка состояния: loaded=N/M events=N/M played=N [подробно по событиям]. */
	FString GetStatusString(bool bVerbose) const;

	/** Перечитать [SaoVR.Audio] и заново загрузить банк (SaoAudio.Reload). */
	void ReloadBank();

	/** Описание звука по умолчанию: ключ ini, категория затухания и варианты. */
	struct FSoundDefaults
	{
		ESaoSound Sound;
		const TCHAR* Key;
		const TCHAR* Attenuation; // "combat"/"creature"/"world"/nullptr
		const TCHAR* Paths[8];    // nullptr — конец списка
	};

	static const TCHAR* SoundToString(ESaoSound Sound);
	static bool SoundFromString(const FString& Name, ESaoSound& OutSound);

private:
	void LoadBank();
	void LoadCategoryVolumes();
	USoundBase* PickVariant(ESaoSound Sound);
	float GetCategoryVolume(ESaoSound Sound) const;
	USoundAttenuation* MakeAttenuation(float FalloffCm, float SphereRadiusCm);

	UPROPERTY(Transient)
	TMap<uint8, FSaoSoundBank> Banks;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> AttenCombat;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> AttenCreature;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> AttenWorld;

	FRandomStream Random;

	float MasterVolume = 1.0f;
	float FootstepVolume = 0.55f;
	float UiVolume = 0.75f;

	/** Счётчики для SaoAudio.Status: сколько звуков реально загружено. */
	int32 LoadedVariants = 0;
	int32 ExpectedVariants = 0;
	int32 PlayedTotal = 0;
	bool bLoaded = false;
};