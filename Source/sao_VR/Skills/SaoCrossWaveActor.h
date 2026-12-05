// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Skills/SaoSkillTypes.h"

#include "SaoCrossWaveActor.generated.h"

class ASaoWeaponActor;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class UNiagaraSystem;
class UProceduralMeshComponent;
class USaoSkillComponent;
class USceneComponent;

/**
 * Одна летящая закруглённая серповидная полоска воздушного удара (Скилл 2: Двойной удар).
 *
 * Спавнятся две такие полоски: первая сразу при активации (0 мс), вторая через 300 мс.
 * Каждая ориентируется по реальной диагонали взмаха, рисуется через Niagara (/Game/Skills/VFX/NS_SaoSlashWave)
 * с фолбэком на процедурную серповидную дугу и по пути пролёта наносит всем целям в коридоре
 * ровно по одному удару силой 150% от урона меча через UGameplayStatics::ApplyDamage.
 */
UCLASS()
class SAO_VR_API ASaoCrossWaveActor : public AActor
{
	GENERATED_BODY()

public:
	ASaoCrossWaveActor();

	static UNiagaraSystem* PreloadNiagaraSystem();
	static FTransform ComputeWaveTransform(const FVector& StartLocation, const FVector& Forward, const FVector2D& SlashDirYZ);

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void InitWave(const FSaoCrossWaveParams& InParams, ASaoWeaponActor* InWeaponCauser, USaoSkillComponent* InSkillComponent);

	float GetTravelledCm() const { return TravelledCm; }
	float GetDistanceCm() const { return Params.DistanceCm; }
	int32 GetWaveIndex() const { return Params.WaveIndex; }
	bool HasActiveNiagara() const;

private:
	void ConfigureVisuals();
	void BuildFallbackCrescentMesh();
	void SweepAndApplyWaveDamage(const FVector& SegmentStart, const FVector& SegmentEnd);

	UPROPERTY(VisibleAnywhere, Category = "Sao|Skill")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "Sao|Skill")
	TObjectPtr<UNiagaraComponent> WaveNiagara;

	UPROPERTY(VisibleAnywhere, Category = "Sao|Skill")
	TObjectPtr<UProceduralMeshComponent> FallbackCrescentMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FallbackMaterial;

	UPROPERTY(Transient)
	TWeakObjectPtr<ASaoWeaponActor> WeaponCauser;

	UPROPERTY(Transient)
	TWeakObjectPtr<USaoSkillComponent> SkillComponent;

	FSaoCrossWaveParams Params;
	FVector Direction = FVector::ForwardVector;
	FVector PrevWorldLocation = FVector::ZeroVector;
	float TravelSpeedCmPerSec = 1555.0f;
	float TravelledCm = 0.0f;
	bool bFlightFinished = false;
	float PostFlightWaitSec = 0.0f;

	TSet<TWeakObjectPtr<AActor>> HitActorsThisWave;
};
