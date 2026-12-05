// Copyright Epic Games, Inc. All Rights Reserved.
//
// Смерть в стиле SAO на базе Niagara: противник или игрок распадается на гранёные
// полигональные кристаллы-осколки, рой цифровых искр и вспышку распада.
//
// Ассет /Game/SaoAssets/Effects/VFX/NS_SaoDeathShards:
//   * CrystalShards — гранёные кристаллы SM_SaoDeathShard с Fresnel-рёбрами,
//     CurlNoise-завихрением и плавным затуханием;
//   * DigitalSparks — рой острых ромб-искр с вихревым подъёмом;
//   * ShatterStreaks — короткая вспышка скоростных штрихов в момент исчезновения тела.
//
// Симуляция целиком на стороне Niagara — актор не тратит кадр на Tick.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "SaoDeathShards.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;

UCLASS()
class SAO_VR_API ASaoDeathShards : public AActor
{
	GENERATED_BODY()

public:
	ASaoDeathShards();

	/** Заранее подгрузить и скомпилировать NS_SaoDeathShards вне кадра смерти. */
	static UNiagaraSystem* PreloadSystem();

	/**
	 * Наполнить осколками объём тела WorldBounds и запустить Niagara-распад.
	 * Цвета ShardColor / ShardEdgeColor и масштаб ShardSizeCm считываются при InitShards.
	 */
	void InitShards(const FBox& WorldBounds, int32 ShardCount, float InLifeSeconds);

	/** Проверка для самотестов: ассет Niagara назначен и компонент активен. */
	UFUNCTION(BlueprintPure, Category = "Sao|DeathShards")
	bool HasActiveNiagara() const;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|DeathShards", meta = (ClampMin = "1"))
	int32 DefaultShardCount = 28;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|DeathShards", meta = (ClampMin = "0.1"))
	float DefaultLifeSeconds = 1.2f;

	/** Скорость разлёта от центра, см/с. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|DeathShards", meta = (ClampMin = "0.0"))
	float BurstSpeedCmPerSecond = 210.0f;

	/** Базовый размер осколка, см (SM_SaoDeathShard имеет высоту ~10 см). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|DeathShards", meta = (ClampMin = "0.5"))
	float ShardSizeCm = 9.0f;

	/** Основной тон осколков. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|DeathShards")
	FLinearColor ShardColor = FLinearColor(0.9f, 0.25f, 0.25f, 0.85f);

	/** Светлая кромка и искры распада. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|DeathShards")
	FLinearColor ShardEdgeColor = FLinearColor(1.0f, 0.78f, 0.78f, 0.9f);

	/** Множитель яркости осколков. */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|DeathShards", meta = (ClampMin = "0.1"))
	float ShardIntensity = 1.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|DeathShards")
	TSoftObjectPtr<UNiagaraSystem> ShardsSystemAsset;

private:
	UFUNCTION()
	void HandleNiagaraFinished(UNiagaraComponent* FinishedComponent);

	UPROPERTY(VisibleAnywhere, Category = "Sao|DeathShards")
	TObjectPtr<UNiagaraComponent> ShardsNiagara = nullptr;
};
