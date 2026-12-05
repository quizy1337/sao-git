#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Inventory/SaoInventoryTypes.h"
#include "SaoInventoryComponent.generated.h"

class ASaoVRMenuActor;
class UPrimitiveComponent;

/** Вызывается ДО скрытия предмета: эффект успевает снять геометрию с живого меша. */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnSaoInventoryItemStoring, AActor* /*Item*/, ASaoVRMenuActor* /*Menu*/, const FVector& /*TargetWorld*/);
DECLARE_MULTICAST_DELEGATE(FOnSaoInventoryChanged);

/** Сохранённое физическое состояние компонента, чтобы возврат был точным, а не догадкой. */
USTRUCT()
struct FSaoInventoryParkedState
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UActorComponent> Component;

	UPROPERTY()
	bool bSimulatePhysics = false;

	UPROPERTY()
	uint8 SavedCollision = 0;

	UPROPERTY()
	bool bComponentTickEnabled = true;
};

USTRUCT()
struct FSaoInventoryEntry
{
	GENERATED_BODY()

	UPROPERTY()
	FSaoInventoryItemRecord Record;

	/** Живой актор паркуется, а не пересоздаётся: поза, MID и материалы остаются те же. */
	UPROPERTY()
	TObjectPtr<AActor> Actor;

	UPROPERTY()
	TArray<FSaoInventoryParkedState> ParkedStates;
};

/**
 * Инвентарь игрока: данные и события, без интерфейса.
 *
 * Подменю инвентаря (отдельная задача UI) читает GetItems() и подписывается на
 * OnInventoryChanged; укладка идёт из отпускания предмета у панели меню.
 *
 * Предмет не уничтожается и не спавнится заново: живой актор паркуется
 * (скрыт, без тика, коллизий и физики), поэтому возврат сохраняет MID, позу
 * рукояти и накопленное состояние оружия. Сериализуемый Record рядом — то,
 * что нужно сетке/сохранению, но диск в этой версии не трогается.
 */
UCLASS(ClassGroup=(SaoVR), meta=(BlueprintSpawnableComponent))
class SAO_VR_API USaoInventoryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoInventoryComponent();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ------------------------------------------------------------------ события
	FOnSaoInventoryItemStoring OnItemStoring;
	FOnSaoInventoryChanged OnInventoryChanged;

	// --------------------------------------------------------------------- API
	bool IsReleaseLocationNearMenu(const FVector& ReleaseWorld, FVector* OutTargetWorld = nullptr) const;

	bool CanStoreReleasedActor(AActor* Item, const FVector& ReleaseWorld,
		ESaoInventoryStoreResult* OutResult = nullptr) const;

	bool TryStoreReleasedActor(AActor* Item, const FVector& ReleaseWorld);

	bool TryRetrieve(const FGuid& ItemId, const FTransform& PlaceTransform, AActor*& OutActor);

	/** Копия ради UI: наружу не отдаём внутренний контейнер. */
	TArray<FSaoInventoryItemRecord> GetItems() const;

	UFUNCTION(BlueprintPure, Category="Sao|Inventory")
	int32 GetItemCount() const { return Entries.Num(); }

	UFUNCTION(BlueprintPure, Category="Sao|Inventory")
	int32 GetCapacity() const { return Capacity; }

	UFUNCTION(BlueprintCallable, Category="Sao|Inventory")
	void SetCapacity(int32 InCapacity);

	ESaoInventoryStoreResult GetLastStoreResult() const { return LastStoreResult; }

	/** Дистанция «предмет у панели» по нормали, см. */
	UPROPERTY(EditDefaultsOnly, Category="Sao|Inventory", meta=(ClampMin="5.0", ClampMax="120.0"))
	float MenuDepthToleranceCm = 35.0f;

	/** Запас вокруг нарисованной панели, см. */
	UPROPERTY(EditDefaultsOnly, Category="Sao|Inventory", meta=(ClampMin="0.0", ClampMax="40.0"))
	float MenuBoundsPaddingCm = 8.0f;

private:
	ASaoVRMenuActor* FindMenuActor() const;

	bool BuildRecord(AActor* Item, const FTransform& StoredTransform, FSaoInventoryItemRecord& OutRecord) const;

	void ParkActor(AActor* Item, TArray<FSaoInventoryParkedState>& OutStates) const;
	void UnparkActor(AActor* Item, const TArray<FSaoInventoryParkedState>& States) const;

	int32 FindEntryIndex(const FGuid& ItemId) const;

private:
	UPROPERTY(EditAnywhere, Category="Sao|Inventory", meta=(ClampMin="1", ClampMax="128"))
	int32 Capacity = 24;

	UPROPERTY()
	TArray<FSaoInventoryEntry> Entries;

	ESaoInventoryStoreResult LastStoreResult = ESaoInventoryStoreResult::Success;
};