#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SaoInventoryAbsorbEffect.generated.h"

class ASaoVRMenuActor;
class UNiagaraComponent;
class UNiagaraSystem;
class USceneComponent;

/**
 * Короткоживущая Niagara-презентация укладки предмета.
 *
 * На каждый видимый статик-меш предмета создаётся свой Niagara-компонент:
 * система берёт поверхность из User.ItemMesh (Static Mesh DI), поэтому частицы
 * повторяют реальную геометрию, а не bounding box. Точка притяжения — центр
 * открытой панели меню; она обновляется, пока панель движется.
 */
UCLASS(NotBlueprintable)
class SAO_VR_API ASaoInventoryAbsorbEffect : public AActor
{
	GENERATED_BODY()

public:
	ASaoInventoryAbsorbEffect();
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Сигнатура native OnItemStoring; поверхность читается Niagara до скрытия актора. */
	static void SpawnForItem(AActor* Item, ASaoVRMenuActor* Menu, const FVector& TargetWorld);
	static UNiagaraSystem* PreloadSystem();

	UFUNCTION(BlueprintPure, Category="Sao|Inventory")
	bool HasActiveNiagara() const;

	UFUNCTION(BlueprintPure, Category="Sao|Inventory")
	int32 GetSurfaceParticleCount() const { return SurfaceParticleCount; }

	UFUNCTION(BlueprintPure, Category="Sao|Inventory")
	int32 GetEmitterCount() const { return Emitters.Num(); }

private:
	bool InitFromItem(AActor* Item, ASaoVRMenuActor* Menu, const FVector& TargetWorld);
	int32 GetLiveEmitterCount() const;

	UFUNCTION()
	void HandleSystemFinished(UNiagaraComponent* FinishedComponent);

	UPROPERTY(VisibleAnywhere, Category="Inventory")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> Emitters;

	// Soft reference объявляет зависимость для cook; загрузка — в BeginPlay пешки.
	UPROPERTY(EditDefaultsOnly, Category="Inventory")
	TSoftObjectPtr<UNiagaraSystem> SystemAsset;

	UPROPERTY(EditDefaultsOnly, Category="Inventory", meta=(ClampMin="64", ClampMax="1800"))
	int32 ParticleBudget = 1100;

	UPROPERTY(EditDefaultsOnly, Category="Inventory", meta=(ClampMin="0.25", ClampMax="3.0"))
	float DurationSeconds = 1.2f;

	UPROPERTY(EditDefaultsOnly, Category="Inventory", meta=(ClampMin="0.1", ClampMax="3.0"))
	float ShardSizeCm = 2.0f;

	TWeakObjectPtr<ASaoVRMenuActor> TargetMenu;
	FVector TargetInMenu = FVector::ZeroVector;
	FVector LastTargetWorld = FVector::ZeroVector;
	int32 SurfaceParticleCount = 0;
	bool bFinished = false;
};