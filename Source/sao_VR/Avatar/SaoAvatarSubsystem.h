// Copyright Epic Games, Inc. All Rights Reserved.
//
// Подсистема внешности: единственный источник правды о том, как выглядит игрок.
// Живёт на GameInstance, поэтому переживает смену уровня и респавн пешки.
// Компонент аватара на пешке только читает отсюда и применяет.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Avatar/SaoAvatarTypes.h"
#include "SaoAvatarSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE(FSaoAvatarAppearanceChanged);

/**
 * Хранит внешность, грузит/сохраняет её и рассылает событие изменения.
 *
 * Одежда при каждом запуске игры выдаётся случайно: магазина и инвентаря ещё нет,
 * а quizy просил «одежда всегда рандом». Сохраняются только выборы тела/лица/волос.
 */
UCLASS()
class SAO_VR_API USaoAvatarSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Текущая внешность (после загрузки сейва). */
	const FSaoAvatarAppearance& GetAppearance() const { return Appearance; }

	/** Заменить внешность целиком и сохранить (вызывается зеркалом). */
	void SetAppearance(const FSaoAvatarAppearance& InAppearance);

	/** Подобрать новую случайную одежду и сохранить (кнопка «Случайная одежда»). */
	void RandomizeOutfit();

	/** Сохранить текущее состояние в слот. */
	void Save();

	/** Событие: внешность изменилась (подписка компонентов и меню зеркала). */
	FSaoAvatarAppearanceChanged OnAppearanceChanged;

	/** Сколько вариантов в пуле (из секции [SaoVR.Avatar]; страховка — 1). */
	int32 GetUpperCount() const;
	int32 GetLowerCount() const;
	int32 GetFootwearCount() const;
	int32 GetHairStyleCount() const;

	/** Отладочная строка состояния для консоли. */
	FString GetStatusString() const;

private:
	void LoadOrCreate();

	UPROPERTY(Transient)
	FSaoAvatarAppearance Appearance;

	bool bLoaded = false;

	/** Пул-счётчики читаются один раз из ini и кэшируются. */
	int32 UpperCount = 3;
	int32 LowerCount = 3;
	int32 FootwearCount = 2;
	int32 HairStyleCount = 4;
};