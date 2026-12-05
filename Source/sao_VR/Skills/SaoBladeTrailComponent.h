// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"

#include "SaoBladeTrailComponent.generated.h"

/**
 * Шлейф меча: лента, которая строится по положению лезвия в предыдущие кадры.
 *
 * Почему процедурный меш, а не Niagara/частицы: ленте нужны ровно две точки на кадр
 * (пятка и кончик лезвия) и полный контроль над цветом/прозрачностью каждой вершины.
 * ProceduralMeshComponent даёт это без ассетов: геометрия и vertex color считаются в C++,
 * а материал (M_SaoTrail) только умножает цвет вершины на параметр.
 *
 * Шлейф не «висит» постоянно: сэмплы пишутся только когда кончик лезвия быстрее
 * порога (TrailMinTipSpeed). Как только скорость упала, старые сэмплы доживают своё
 * время жизни и секция очищается.
 */
UCLASS(ClassGroup = (SaoVR), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoBladeTrailComponent : public UProceduralMeshComponent
{
	GENERATED_BODY()

public:
	USaoBladeTrailComponent(const FObjectInitializer& ObjectInitializer);

	// UPrimitiveComponent
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void OnRegister() override;

	/** Цвет шлейфа (обычно — цвет свечения лезвия, по умолчанию белый). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Trail")
	void SetTrailColor(const FLinearColor& InColor);

	const FLinearColor& GetTrailColor() const { return TrailColor; }

	/** Источник концов лезвия в мире. Вернуть false, если оружие не готово (тогда кадр пропускается). */
	DECLARE_DELEGATE_RetVal_TwoParams(bool, FOnGetBladeSpan, FVector& /*OutTip*/, FVector& /*OutBase*/);
	FOnGetBladeSpan OnGetBladeSpan;

	/** Порог скорости кончика, ниже которого шлейф не пишется, см/с. */
	UPROPERTY(EditAnywhere, Category = "Sao|Trail")
	float MinTipSpeed = 1000.0f;

	/** Время жизни сэмпла, сек. */
	UPROPERTY(EditAnywhere, Category = "Sao|Trail")
	float SampleLifeTime = 0.13f;

	/** Максимум сэмплов (вершин в ленте = 2 × Samples). */
	UPROPERTY(EditAnywhere, Category = "Sao|Trail")
	int32 MaxSamples = 28;

	/** Затухание к хвосту: 1 — линейно, больше 1 — хвост гаснет мягче. */
	UPROPERTY(EditAnywhere, Category = "Sao|Trail")
	float FadePower = 1.6f;

	/**
	 * Какая доля клинка покрыта лентой, считая от КОНЧИКА к пятке.
	 * 0.3333 — внешняя треть (требование quizy: шлейф не по всему лезвию).
	 */
	UPROPERTY(EditAnywhere, Category = "Sao|Trail")
	float LengthFraction = 0.3333f;

	/**
	 * Альфа внутреннего края ленты (у пятки). Низкая — плавный переход без резкой кромки;
	 * вторая кромка (у кончика) остаётся яркой, как и положено следу клинка.
	 */
	UPROPERTY(EditAnywhere, Category = "Sao|Trail")
	float InnerEdgeAlpha = 0.06f;

	/** Яркость самого свежего сэмпла: чуть меньше 1 — мягкий передний край. */
	UPROPERTY(EditAnywhere, Category = "Sao|Trail")
	float FrontEdgeAlpha = 0.65f;

	/** Масштаб яркости вершин (RGB), альфа отвечает за прозрачность. */
	UPROPERTY(EditAnywhere, Category = "Sao|Trail")
	float Brightness = 1.0f;

	/** Множитель свечения материала шлейфа (меньше — прозрачнее лента). */
	UPROPERTY(EditAnywhere, Category = "Sao|Trail")
	float MaterialIntensity = 1.2f;

	/** Материал шлейфа (M_SaoTrail). Назначается оружием. */
	void SetTrailMaterial(UMaterialInterface* InMaterial);

	/** Сколько сэмплов сейчас в ленте (для отладки/самотеста). */
	int32 GetNumSamples() const { return Samples.Num(); }

	/** Вершин в секции меша: должно быть ровно 2 × max(MaxSamples, 2). */
	int32 GetTrailVertexCount();

	/** Треугольников в секции меша: (max(MaxSamples, 2) − 1) × 2. */
	int32 GetTrailTriangleCount();

	/** Вершины секции 0 в мировых координатах — для проверки геометрии шлейфа. */
	void GetTrailVerticesWorld(TArray<FVector>& OutVertices);

	/** Скорость кончика в прошлом кадре, см/с (для отладки/самотеста). */
	float GetLastTipSpeed() const { return LastTipSpeed; }

	/** Идёт ли запись прямо сейчас. */
	bool IsEmitting() const { return bEmitting; }

private:
	struct FSample
	{
		FVector Base = FVector::ZeroVector;
		FVector Tip = FVector::ZeroVector;
		double Time = 0.0;
	};

	void RebuildMeshSection();
	void ClearTrail();

	TArray<FSample> Samples;

	// Переиспользуемые буферы: секция меша создаётся один раз на MaxSamples,
	// дальше каждый кадр только обновляются вершины. Иначе CreateMeshSection
	// каждый кадр аллоцирует три TArray и пересоздаёт RHI-буферы.
	TArray<FVector> TrailVertices;
	TArray<int32> TrailTriangles;
	TArray<FLinearColor> TrailColors;
	int32 BuiltMaxSamples = -1;
	bool bSectionCreated = false;

	FLinearColor TrailColor = FLinearColor::White;

	FVector PrevTip = FVector::ZeroVector;
	bool bHasPrevTip = false;
	float LastTipSpeed = 0.0f;
	bool bEmitting = false;

	/** Накопленное время до пересборки секции; пересобираем каждый кадр, но не чаще кадра. */
	double LastBuildTime = 0.0;

	TObjectPtr<UMaterialInstanceDynamic> TrailMaterialDynamic = nullptr;
};