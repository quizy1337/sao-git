// Copyright Epic Games, Inc. All Rights Reserved.
//
// Внешность модульного игрока: то, что выбирается в зеркале и переживает перезапуск.
//
// Тело, голова, причёска, кожа, волосы и глаза — выбор игрока (SaveGame).
// Одежда и обувь на этом этапе выдаются случайно при каждом запуске: магазина ещё
// нет, а требование quizy звучит как «одежда всегда рандом, но тело игрок выбирает».
//
// Структура намеренно плоская и POD-подобная: её же будут возить по сети
// (FSaoAvatarAppearance) для удалённых аватаров, поэтому здесь нет UObject-ссылок,
// только целые числа и цвета.

#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "SaoAvatarTypes.generated.h"

/** Пол базового тела. Два сгенерированных локально тела делят один скелет SK_MannequinsXR. */
UENUM(BlueprintType)
enum class ESaoAvatarGender : uint8
{
	Male = 0 UMETA(DisplayName = "Male"),
	Female = 1 UMETA(DisplayName = "Female")
};

/**
 * Полный набор настраиваемых черт аватара.
 *
 * Идентификаторы (HairStyleId и т.п.) — это индексы Enum-параметров Mutable
 * (`SetIntParameterSelectedOption`), поэтому при изменении порядка опций в
 * CO_SaoPlayerAvatar их нельзя переставлять: сохранения станут неверными.
 */
USTRUCT(BlueprintType)
struct SAO_VR_API FSaoAvatarAppearance
{
	GENERATED_BODY()

	/** Базовое тело: мужское или женское. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Avatar")
	ESaoAvatarGender Gender = ESaoAvatarGender::Male;

	/** Вариант телосложения (пресеты роста/полноты внутри пола). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Avatar", meta = (ClampMin = "0"))
	int32 BodyId = 0;

	/** Форма причёски (0 — короткая, 1 — длинная, 2 — хвост, 3 — пучок). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Avatar", meta = (ClampMin = "0"))
	int32 HairStyleId = 0;

	/** Цвет кожи. Красится в материале маски, не текстурой. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Avatar")
	FLinearColor SkinColor = FLinearColor(0.92f, 0.76f, 0.66f, 1.0f);

	/** Цвет волос. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Avatar")
	FLinearColor HairColor = FLinearColor(0.09f, 0.06f, 0.05f, 1.0f);

	/** Цвет радужки. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Avatar")
	FLinearColor EyeColor = FLinearColor(0.20f, 0.45f, 0.62f, 1.0f);

	/** Верх: 0 — куртка/плащ, 1 — рубашка, 2 — лёгкий нагрудник. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Outfit", meta = (ClampMin = "0"))
	int32 UpperId = 0;

	/** Низ: 0 — брюки, 1 — шорты, 2 — юбка-шорты. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Outfit", meta = (ClampMin = "0"))
	int32 LowerId = 0;

	/** Обувь: 0 — сапоги, 1 — ботинки. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Outfit", meta = (ClampMin = "0"))
	int32 FootwearId = 0;

	/**
	 * Масштаб аватара под рост игрока (1.0 — 175 см). Калибруется по HMD в зеркале.
	 * Держим в разумных пределах: слишком мелкий/крупный аватар ломает IK и капсулу.
	 */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Avatar", meta = (ClampMin = "0.85", ClampMax = "1.15"))
	float HeightScale = 1.0f;

	/** Случайная одежда из пула (магазина ещё нет — требование «одежда всегда рандом»). */
	void RandomizeOutfit(FRandomStream& Stream, int32 UpperCount, int32 LowerCount, int32 FootwearCount)
	{
		UpperId = UpperCount > 0 ? Stream.RandRange(0, UpperCount - 1) : 0;
		LowerId = LowerCount > 0 ? Stream.RandRange(0, LowerCount - 1) : 0;
		FootwearId = FootwearCount > 0 ? Stream.RandRange(0, FootwearCount - 1) : 0;
	}

	/** Цвета и форма в допустимых пределах (защита от мусора в старом сейве). */
	void Sanitize()
	{
		BodyId = FMath::Max(0, BodyId);
		HairStyleId = FMath::Max(0, HairStyleId);
		UpperId = FMath::Max(0, UpperId);
		LowerId = FMath::Max(0, LowerId);
		FootwearId = FMath::Max(0, FootwearId);
		HeightScale = FMath::Clamp(HeightScale, 0.85f, 1.15f);
		SkinColor.A = 1.0f;
		HairColor.A = 1.0f;
		EyeColor.A = 1.0f;
	}

	/** Человекочитаемая строка для логов и SaoAvatar.Status. */
	FString ToDebugString() const
	{
		return FString::Printf(
			TEXT("gender=%s body=%d hair=%d skin=(%.2f,%.2f,%.2f) haircol=(%.2f,%.2f,%.2f) eyes=(%.2f,%.2f,%.2f) upper=%d lower=%d shoes=%d height=%.2f"),
			Gender == ESaoAvatarGender::Female ? TEXT("F") : TEXT("M"),
			BodyId, HairStyleId,
			SkinColor.R, SkinColor.G, SkinColor.B,
			HairColor.R, HairColor.G, HairColor.B,
			EyeColor.R, EyeColor.G, EyeColor.B,
			UpperId, LowerId, FootwearId, HeightScale);
	}
};