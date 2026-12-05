// Copyright Epic Games, Inc. All Rights Reserved.
//
// Искры от удара (требование quizy 2026-12-01): щит отражает меч, меч парирует меч.
// Реализация переведена на Niagara (/Game/SaoAssets/Combat/VFX/NS_SaoSparks).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "SaoSparkBurst.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;

/**
 * Одноразовый залп искр на базе Niagara: разворачивает конус искр вдоль Normal
 * и самоуничтожается по завершении симуляции (без покадрового Tick актёра).
 */
UCLASS()
class SAO_VR_API ASaoSparkBurst : public AActor
{
	GENERATED_BODY()

public:
	ASaoSparkBurst();

	virtual void BeginPlay() override;

	/** Заранее подгрузить и дождаться компиляции ассета искр вне боевого кадра. */
	static UNiagaraSystem* PreloadSystem();

	/**
	 * Залп в точке: Count искр разлетаются конусом вокруг Normal.
	 * Возвращает null, если мира нет.
	 */
	static ASaoSparkBurst* SpawnBurst(UWorld* World, const FVector& Location, const FVector& Normal,
		int32 Count = 20, float SpeedCmPerSec = 580.0f, float LifeSeconds = 0.45f);

	/** Сколько искр запрошено для залпа (для самотеста). */
	int32 GetSparkCount() const { return RequestedCount; }

	/** Проверка для самотеста: ассет Niagara назначен и компонент активирован. */
	bool HasActiveNiagara() const;

private:
	void ConfigureBurst(int32 Count, float SpeedCmPerSec, float LifeSeconds);

	UFUNCTION()
	void HandleNiagaraFinished(UNiagaraComponent* FinishedComponent);

	UPROPERTY(VisibleAnywhere, Category = "Sao|Sparks")
	TObjectPtr<UNiagaraComponent> NiagaraComponent = nullptr;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|Sparks")
	TSoftObjectPtr<UNiagaraSystem> SparkSystemAsset;

	int32 RequestedCount = 0;
};
