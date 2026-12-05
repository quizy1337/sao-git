// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "SaoSkillTypes.generated.h"

/** Какой точкой оружия проверяется попадание в motion-слот. */
UENUM(BlueprintType)
enum class ESaoWeaponSlotAnchor : uint8
{
	/** Рукоять/центр оружия — так игрок ощущает «меч за плечом». */
	Grip = 0,
	/** Середина лезвия. */
	BladeMid = 1,
	/** Кончик лезвия. */
	BladeTip = 2
};

/** Какой скилл привязан к motion-слоту. */
UENUM(BlueprintType)
enum class ESaoSlotSkill : uint8
{
	None = 0,
	/** Скилл 1: выпад вперёд. */
	Lunge = 1,
	/** Скилл 2: двойной диагональный удар с двумя серповидными волнами. */
	CrossStrike = 2
};

/** Требуется ли зажатие курка для активации слота. */
UENUM(BlueprintType)
enum class ESaoSlotTriggerMode : uint8
{
	/** Только вход движением (устаревший режим). */
	MotionOnly = 0,
	/** Заряд и исполнение требуют удержания курка ведущей руки. */
	RequireTrigger = 1
};

/**
 * Motion-слот: кубический объём 0.5×0.5×0.5 м в системе координат игрока.
 *
 * Система координат игрока: начало — VROrigin (пол под игроком), поворот — только Yaw
 * взгляда HMD (без привязки к наклону головы). Координаты в сантиметрах:
 * +X — вперёд, +Y — вправо, +Z — вверх.
 */
USTRUCT(BlueprintType)
struct SAO_VR_API FSaoMotionSlot
{
	GENERATED_BODY()

	/** Имя слота — попадает в лог и в привязку слота. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Skill")
	FName SlotName = FName(TEXT("RightUpper"));

	/** Центр куба в системе координат игрока, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Skill")
	FVector Center = FVector(-49.5, 49.5, 135.0);

	/** Полуразмеры куба, см: по умолчанию 25 см (куб 0.5×0.5×0.5 м). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Skill")
	FVector Extent = FVector(25.0, 25.0, 25.0);

	/** Поворот бокса в системе координат игрока (0 — оси по телу). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Skill")
	FRotator Rotation = FRotator::ZeroRotator;

	/** Какой скилл активирует заряд в этом слоте. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Skill")
	ESaoSlotSkill Skill = ESaoSlotSkill::Lunge;

	/** Требуется ли курок для старта и удержания активации. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Skill")
	ESaoSlotTriggerMode TriggerMode = ESaoSlotTriggerMode::RequireTrigger;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Skill")
	bool bEnabled = true;

	/** Точка в системе координат игрока уже переведена в локальную систему слота. */
	bool ContainsLocalPoint(const FVector& LocalPoint) const
	{
		return FMath::Abs(LocalPoint.X) <= Extent.X
			&& FMath::Abs(LocalPoint.Y) <= Extent.Y
			&& FMath::Abs(LocalPoint.Z) <= Extent.Z;
	}

	/** Точка в системе координат игрока (не слота). */
	bool ContainsPlayerPoint(const FVector& PlayerPoint) const
	{
		const FVector Local = Rotation.UnrotateVector(PlayerPoint - Center);
		return ContainsLocalPoint(Local);
	}

	/** Полуразмер куба, см. */
	float GetHalfSizeCm() const { return static_cast<float>(Extent.GetMax()); }

	/** Слот — куб: все три стороны равны с точностью до допуска. */
	bool IsCube(float ToleranceCm = 0.1f) const
	{
		return Extent.GetMin() > 0.0f && (Extent.GetMax() - Extent.GetMin()) <= ToleranceCm;
	}

	/** Габариты куба, см. */
	FVector GetSizeCm() const { return Extent * 2.0; }

	/** Горизонтальное удаление центра слота от вертикальной оси игрока, см. */
	float GetHorizontalRadiusCm() const
	{
		return static_cast<float>(FMath::Sqrt(Center.X * Center.X + Center.Y * Center.Y));
	}

	/**
	 * Кратчайшее расстояние между боксами в системе игрока, см.
	 * 0 — касаются гранью (встык) или пересекаются.
	 */
	float GetPlayerBoxGapCm(const FSaoMotionSlot& Other) const
	{
		const FVector MinA = Center - Extent;
		const FVector MaxA = Center + Extent;
		const FVector MinB = Other.Center - Other.Extent;
		const FVector MaxB = Other.Center + Other.Extent;

		float DistanceSq = 0.0f;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const double AxisGap = FMath::Max3(MinB[Axis] - MaxA[Axis], MinA[Axis] - MaxB[Axis], 0.0);
			DistanceSq += static_cast<float>(AxisGap * AxisGap);
		}
		return FMath::Sqrt(DistanceSq);
	}

	/**
	 * Истинное пересечение объёмов (внутреннее перекрытие > ToleranceCm по всем 3 осям).
	 * Касание грань-в-грань (например, верхний Z=[110..160] и нижний Z=[60..110]) не является
	 * пересечением.
	 */
	bool OverlapsPlayerBoxInterior(const FSaoMotionSlot& Other, float ToleranceCm = 0.05f) const
	{
		const FVector MinA = Center - Extent;
		const FVector MaxA = Center + Extent;
		const FVector MinB = Other.Center - Other.Extent;
		const FVector MaxB = Other.Center + Other.Extent;

		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const double OverlapDepth = FMath::Min(MaxA[Axis], MaxB[Axis]) - FMath::Max(MinA[Axis], MinB[Axis]);
			if (OverlapDepth <= ToleranceCm)
			{
				return false;
			}
		}
		return true;
	}

	/**
	 * Канонический набор из 4 симметричных слотов 0.5×0.5×0.5 м:
	 *   - RightUpper / RightLower: диагональ 0.7 м назад-вправо (-49.5, +49.5), Скилл 1 (Lunge);
	 *   - LeftUpper / LeftLower: диагональ 0.7 м назад-влево (-49.5, -49.5), Скилл 2 (CrossStrike);
	 *   - верхний слот: плечо..10 см до пояса (Z ∈ [110, 160]), нижний: от его низа (Z ∈ [60, 110]).
	 */
	static TArray<FSaoMotionSlot> MakeDefaultSet()
	{
		auto Make = [](const TCHAR* Name, const FVector& Center, float HalfSizeCm, ESaoSlotSkill InSkill)
		{
			FSaoMotionSlot Slot;
			Slot.SlotName = FName(Name);
			Slot.Center = Center;
			Slot.Extent = FVector(HalfSizeCm, HalfSizeCm, HalfSizeCm);
			Slot.Skill = InSkill;
			Slot.TriggerMode = ESaoSlotTriggerMode::RequireTrigger;
			Slot.bEnabled = true;
			return Slot;
		};

		TArray<FSaoMotionSlot> Set;
		Set.Reserve(4);
		Set.Add(Make(TEXT("RightUpper"), FVector(-49.5, 49.5, 135.0), 25.0f, ESaoSlotSkill::Lunge));
		Set.Add(Make(TEXT("RightLower"), FVector(-49.5, 49.5, 85.0), 25.0f, ESaoSlotSkill::Lunge));
		Set.Add(Make(TEXT("LeftUpper"), FVector(-49.5, -49.5, 135.0), 25.0f, ESaoSlotSkill::CrossStrike));
		Set.Add(Make(TEXT("LeftLower"), FVector(-49.5, -49.5, 85.0), 25.0f, ESaoSlotSkill::CrossStrike));
		return Set;
	}
};

/**
 * Единые настройки системы скиллов (читаются из [SaoVR.Skills] на BeginPlay пешки).
 * Единицы UE: длина — см, скорость — см/с, время — секунды.
 */
USTRUCT(BlueprintType)
struct SAO_VR_API FSaoSkillSettings
{
	GENERATED_BODY()

	// ---------------------------------------------------- предохранитель курком
	/** Минимальное нажатие курка (IndexCurl 0..1) для старта активации в слоте. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Trigger")
	float TriggerActivationThreshold = 0.70f;

	/** Порог отпускания курка (гистерезис ниже ActivationThreshold против дрожания пальца). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Trigger")
	float TriggerReleaseThreshold = 0.50f;

	// ------------------------------------------------------------------ заряд
	/** Сколько секунд оружие должно удерживаться в слоте с курком до готовности. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Charge")
	float ChargeDuration = 0.5f;

	/** Скорость оружия при выходе из слота, выше которой выход считается «быстрым взмахом». */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Charge")
	float FastExitSpeed = 200.0f;

	/** Скорость кончика лезвия, при которой взмах считается ударом (окно урона клинка). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Charge")
	float SwingTipSpeed = 260.0f;

	/** Период ступенчатого роста вибрации во время заряда, сек. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Charge")
	float ChargeHapticPeriod = 0.1f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Charge")
	float ChargeHapticStartScale = 0.10f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Charge")
	float ChargeHapticEndScale = 0.50f;

	/** Длительность резкой вибрации «готово» при завершении заряда, сек. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Charge")
	float ReadyPulseDuration = 0.12f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Charge")
	float ReadyPulseScale = 1.0f;

	/** Визуальная дрожь оружия на полном заряде, см. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Charge")
	float ChargeShakeAmplitude = 1.1f;

	/** Частота визуальной дрожи, Гц. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Charge")
	float ChargeShakeFrequency = 17.0f;

	// ---------------------------------------------------------- выпад (1-й скилл)
	/** Дистанция выпада вперёд, см. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Lunge")
	float LungeDistance = 1000.0f;

	/** Скорость выпада, см/с. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Lunge")
	float LungeSpeed = 4800.0f;

	/** Во сколько раз шире хитбокс меча во время выпада. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Lunge")
	float LungeHitboxWidthScale = 2.0f;

	/** За сколько секунд гаснет лезвие после выпада/отмены. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Lunge")
	float IgnitionFadeOutTime = 1.0f;

	/** Базовый урон клинка, используемый, если у оружия не задан DamagePerHit. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Lunge")
	float BladeDamage = 25.0f;

	// ------------------------------------------------------------------ шлейф
	/** Минимальная скорость кончика, при которой шлейф пишется. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Trail")
	float TrailMinTipSpeed = 1000.0f;

	/** Время жизни сэмпла шлейфа, сек. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Trail")
	float TrailLifeTime = 0.09f;

	/** Максимум сэмплов в ленте. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Trail")
	int32 TrailMaxSamples = 28;

	/** Показатель затухания к хвосту шлейфа. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Trail")
	float TrailFadePower = 2.2f;

	/** Доля длины лезвия для шлейфа (0..1). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Trail")
	float TrailLengthFraction = 0.3333f;

	/** Мягкость внутреннего края ленты (0..1). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Trail")
	float TrailEdgeSoftness = 0.35f;

	// ------------------------------------------------- двойной удар (2-й скилл)
	/** Множитель базового урона меча для КАЖДОЙ из двух волн (1.5 = 150%). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossStrikeDamageMultiplier = 1.50f;

	/** Максимальное время ожидания первого диагонального взмаха после заряда, сек. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossStrikeWindowSeconds = 2.5f;

	/** Минимальная длина пути кончика меча (GetBladeTip) на КАЖДЫЙ из 2 взмахов, см (0.7 м = 70 см). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossSwingMinPathCm = 70.0f;

	/** Минимальное снижение кончика меча по вертикали (сверху вниз, ΔZ <= -MinDrop), см. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossSwingMinDropCm = 25.0f;

	/** Минимальное горизонтальное смещение по диагонали (|ΔY| >= MinHoriz), см. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossSwingMinHorizCm = 20.0f;

	/** Минимальная скорость кончика для набора дуги взмаха, м/с. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossSwingMinSpeedMps = 1.50f;

	/** Окно между 1-м и 2-м взмахами (на возврат замаха и 2-й взмах), сек. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossSwingMaxGapSec = 1.50f;

	/** Скорость ниже которой (или при подъёме вверх ΔZ>0) считается смена фазы между взмахами, м/с. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossSwingRechamberSpeedMps = 0.80f;

	/** Задержка вылета второй серповидной полоски после первой, сек (300 мс = 0.30 с). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossWaveSecondDelaySec = 0.30f;

	/** Дальность полёта каждой волны вперёд, см. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossWaveDistanceCm = 700.0f;

	/** Длительность полёта каждой волны, сек. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossWaveDurationSeconds = 0.45f;

	/** Полуширина коридора урона волны, см. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossWaveRadiusCm = 75.0f;

	/** Полувысота коридора урона волны, см. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossWaveHalfHeightCm = 75.0f;

	/** Высота центра волны над полом игрока, см (грудь). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossWaveHeightCm = 115.0f;

	/** Отступ старта волны от игрока вперёд, см. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossWaveStartForwardCm = 90.0f;

	/** Скорость, предъявляемая волной в модель урона USaoDamageModel (м/с). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Cross")
	float CrossWaveSpeedMps = 15.0f;

	/** Цвет свечения лезвия у 1-го скилла (заряд/выпад) — жёлтый. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Colors")
	FLinearColor LungeGlowColor = FLinearColor(1.0f, 0.85f, 0.15f);

	/** Цвет свечения лезвия и полосок у 2-го скилла (двойной удар) — синий. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Colors")
	FLinearColor CrossGlowColor = FLinearColor(0.2f, 0.55f, 1.0f);

	// ------------------------------------------------------------ контракт слотов
	/** Ровно 4 симметричных куба 0.5×0.5×0.5 м. */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Slot")
	int32 RequiredSlotCount = 4;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Slot")
	float SlotCubeHalfSizeMinCm = 24.5f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Slot")
	float SlotCubeHalfSizeMaxCm = 25.5f;

	/** Расстояние от вертикальной оси головы по диагонали назад, см (0.7 м = 70 см). */
	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Slot")
	float SlotDiagonalDistCm = 70.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Slot")
	float SlotDiagonalToleranceCm = 1.5f;

	UPROPERTY(BlueprintReadOnly, Category = "Sao|Skill|Slot")
	float SlotSymmetryToleranceCm = 0.5f;
};

/** Состояние сенсора слотов и предохранителя курка в текущем кадре. */
struct SAO_VR_API FSaoMotionSlotState
{
	/** Активный слот (если внутри куба и прошёл фильтр, либо для телеметрии). */
	bool bInside = false;
	/** Индекс активного слота в USaoMotionSlotComponent::Slots, -1 если нет. */
	int32 SlotIndex = INDEX_NONE;
	/** Имя активного слота. */
	FName SlotName;
	/** Скилл активного слота. */
	ESaoSlotSkill Skill = ESaoSlotSkill::None;
	/** Оружие физически находится внутри куба слота, но ждёт зажатия курка. */
	bool bPendingTriggerGate = false;
	/** Текущий курок ведущей руки зажат (>= TriggerActivationThreshold с учётом гистерезиса). */
	bool bTriggerHeld = false;
	/** Сырая ось курка 0..1 для ведущей руки. */
	float TriggerAlpha = 0.0f;
	/** Скорость оружия (точки-якоря) относительно игрока, см/с. */
	float WeaponSpeed = 0.0f;
	/** Скорость кончика лезвия в системе мира, см/с. */
	float TipSpeed = 0.0f;
	/** Сколько секунд оружие непрерывно удерживается в активном слоте. */
	float TimeInside = 0.0f;
};

/** Параметры запуска одной серповидной волны воздушного удара (Скилл 2). */
struct SAO_VR_API FSaoCrossWaveParams
{
	/** Номер волны в серии (1 — сразу при активации, 2 — через +300 мс). */
	int32 WaveIndex = 1;
	FVector StartLocation = FVector::ZeroVector;
	FVector Forward = FVector::ForwardVector;
	/** Диагональное направление взмаха в плоскости YZ игрока (+Y вправо, +Z вверх). */
	FVector2D SlashDirectionYZ = FVector2D(0.7071f, -0.7071f);
	float DistanceCm = 700.0f;
	float DurationSeconds = 0.45f;
	float RadiusCm = 75.0f;
	float HalfHeightCm = 75.0f;
	float BaseWeaponDamage = 25.0f;
	float DamageMultiplier = 1.50f;
	float DamageSpeedMps = 15.0f;
	FLinearColor Color = FLinearColor(0.2f, 0.55f, 1.0f, 1.0f);
};
