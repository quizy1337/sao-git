// Copyright Epic Games, Inc. All Rights Reserved.
//
// Объёмные сине-бирюзовые глитч-полосы вокруг умирающего моба на базе Niagara.
//
// Как устроено:
//   * OverlayMaterial (M_SaoMobGlitch) рвёт и подсвечивает само тело моба по его
//     реальному силуэту;
//   * ASaoDeathGlitch активирует систему /Game/SaoAssets/Effects/VFX/NS_SaoDeathGlitch
//     с эмиттерами GlitchSlicesBlue / GlitchSlicesTeal (горизонтальные цифровые срезы
//     в границах WorldBounds с рандомным Yaw и мерцанием ~24 Гц) + GlitchSparks.
//   * Симуляция и рендер целиком внутри UNiagaraComponent — акторный Tick отключён.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "SaoDeathGlitch.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;

UCLASS()
class SAO_VR_API ASaoDeathGlitch : public AActor
{
	GENERATED_BODY()

public:
	ASaoDeathGlitch();

	/** Заранее подгрузить и скомпилировать NS_SaoDeathGlitch вне кадра смерти. */
	static UNiagaraSystem* PreloadSystem();

	/** Запустить сине-бирюзовые глитч-полосы в объёме WorldBounds на DurationSeconds. */
	void InitGlitch(const FBox& WorldBounds, float InDurationSeconds,
		const FLinearColor& InBlueColor, const FLinearColor& InTealColor);

	/** Проверка для самотестов: ассет Niagara назначен и компонент активен. */
	UFUNCTION(BlueprintPure, Category = "Sao|DeathGlitch")
	bool HasActiveNiagara() const;

	UPROPERTY(EditDefaultsOnly, Category = "Sao|DeathGlitch")
	TSoftObjectPtr<UNiagaraSystem> GlitchSystemAsset;

private:
	UFUNCTION()
	void HandleNiagaraFinished(UNiagaraComponent* FinishedComponent);

	UPROPERTY(VisibleAnywhere, Category = "Sao|DeathGlitch")
	TObjectPtr<UNiagaraComponent> GlitchNiagara = nullptr;
};
