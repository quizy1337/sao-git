// Copyright Epic Games, Inc. All Rights Reserved.
//
// ТРАНСПОРТНЫЙ формат позы VR-игрока: голова и две кисти плюс оси грипа/курка.
// Это не игровая модель, а пакет для репликации «клиент-владелец -> сервер -> остальные»,
// поэтому здесь нет ни UObject-указателей, ни ссылок на актёра, ни логики в Tick:
// структура обязана оставаться POD-подобной и дешёвой в сети.

#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "SaoVRPoseSnapshot.generated.h"

/**
 * Один снимок позы VR-игрока.
 *
 * Почему поля именно такие:
 *   - локации — FVector_NetQuantize10 (точность 0.1 см, до 24 бит на компоненту):
 *     поза передаётся 25 раз в секунду, полный double-вектор на каждую кость — расточительство;
 *   - ServerTimeSeconds — double, потому что UWorld::GetTimeSeconds() в 5.8 возвращает double
 *     (World.h:2847), и приведение к float дало бы дрейф на длинной сессии;
 *   - bValid — единственный флаг: клиент ставит его, когда снимок реально снят с рига.
 *     Нулевой/неинициализированный снимок сервер обязан отбросить.
 *
 * Про сетевую сериализацию (проверено по исходникам 5.8.4, не по памяти):
 *   - собственный NetSerialize этой структуре НЕ нужен. FRepLayout::InitFromFunction ->
 *     InitFromProperty_r разворачивает обычный USTRUCT в отдельные команды по его полям
 *     (RepLayout.cpp:6497, InitFromStructProperty), и то же самое делается для параметров
 *     Server-RPC через RepLayout::SendPropertiesForRPC. Нативный NetSerialize поля
 *     FVector_NetQuantize10 при этом вызывается сам (STRUCT_NetSerializeNative,
 *     NetSerialization.h:481-486), то есть упаковка векторов работает без нашего кода;
 *   - FStructProperty::NetSerializeItem — это другой путь (PropertyStruct.cpp:168): он
 *     вызывает NetSerialize только у структур, помеченных STRUCT_NetSerializeNative, а для
 *     остальных уходит в «Deprecated code path». К нашей структуре он не применяется.
 *
 * Если позже понадобится экономия трафика, единственная осмысленная оптимизация — свой
 * NetSerialize с SerializeCompressedShort для трёх FRotator (у FRotator нет нативного
 * сетевого сериализатора, поэтому сейчас он едет тремя вещественными числами).
 */
USTRUCT()
struct SAO_VR_API FSaoVRPoseSnapshot
{
	GENERATED_BODY()

	/**
	 * Конструктор здесь, а не в .cpp: снимок должен быть самодостаточным для любой
	 * единицы трансляции (серверный код подключит только этот заголовок).
	 * bValid инициализируем в списке инициализации: у битового поля не пишем
	 * инициализатор в объявлении, так безопаснее для UHT.
	 */
	FSaoVRPoseSnapshot()
		: bValid(false)
	{
	}

	/**
	 * Время снимка. На проводе это часы ОТПРАВИТЕЛЯ (UWorld::GetTimeSeconds() у клиента),
	 * и только для валидации скорости на сервере. Перед сохранением в реплицируемое
	 * ServerPose сервер перештамповывает поле своими часами: дальше поза расходится
	 * по всем клиентам, и общая шкала времени может быть только серверной.
	 */
	UPROPERTY()
	double ServerTimeSeconds = 0.0;

	/** Мировая позиция головы (HMD), см. */
	UPROPERTY()
	FVector_NetQuantize10 HeadLocation = FVector::ZeroVector;

	/** Мировой поворот головы. */
	UPROPERTY()
	FRotator HeadRotation = FRotator::ZeroRotator;

	/** Мировая позиция левой кисти, см. */
	UPROPERTY()
	FVector_NetQuantize10 LeftHandLocation = FVector::ZeroVector;

	/** Мировой поворот левой кисти. */
	UPROPERTY()
	FRotator LeftHandRotation = FRotator::ZeroRotator;

	/** Мировая позиция правой кисти, см. */
	UPROPERTY()
	FVector_NetQuantize10 RightHandLocation = FVector::ZeroVector;

	/** Мировой поворот правой кисти. */
	UPROPERTY()
	FRotator RightHandRotation = FRotator::ZeroRotator;

	/** Грип левой руки, 0..1. */
	UPROPERTY()
	float LeftGrip = 0.0f;

	/** Курок левой руки, 0..1. */
	UPROPERTY()
	float LeftTrigger = 0.0f;

	/** Грип правой руки, 0..1. */
	UPROPERTY()
	float RightGrip = 0.0f;

	/** Курок правой руки, 0..1. */
	UPROPERTY()
	float RightTrigger = 0.0f;

	/** Снимок снят с живого рига. false — сервер отбрасывает такую позу. */
	UPROPERTY()
	uint8 bValid : 1;

	/**
	 * Проверка «не телепорт ли это»: сервер вызывает её перед приёмом очередной позы.
	 *
	 * Prev — последняя принятая поза, Next — присланная. Отказ (false) означает, что
	 * снимок нельзя принимать: либо он невалиден, либо время не монотонно, либо смещение
	 * головы/кистей несовместимо с прошедшим временем.
	 *
	 * Пороги скоростей (см/с): голова 1000 (10 м/с), кисти 4000 (40 м/с) — с запасом
	 * покрывают рывок руки в ударе и при этом отсекают мгновенный перенос через полкарты.
	 * Шаг времени ограничен сверху окном MaxValidateStepSeconds, чтобы долгая пауза
	 * (загрузка, лаг) не открывала дорогу на произвольное расстояние.
	 */
	static bool ValidateAgainst(const FSaoVRPoseSnapshot& Prev, const FSaoVRPoseSnapshot& Next);

	/** Предел скорости головы для ValidateAgainst, см/с. */
	static constexpr double MaxHeadSpeedCmPerSec = 1000.0;

	/** Предел скорости кистей для ValidateAgainst, см/с. */
	static constexpr double MaxHandSpeedCmPerSec = 4000.0;

	/** Максимальный учитываемый шаг времени между снимками, с. */
	static constexpr double MaxValidateStepSeconds = 0.5;
};