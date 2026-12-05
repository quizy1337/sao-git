#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SaoInventoryItemComponent.generated.h"

/**
 * Маркер и паспорт предмета для инвентаря.
 *
 * Отдельный компонент, а не интерфейс: предметом может быть оружие, проп или
 * будущий актор из Blueprint-ассета, и ни один из них не обязан наследовать
 * общий C++ класс. Состояние «в инвентаре» хранится здесь, чтобы сам предмет
 * (например, меч) мог запретить повторный хват, не зная об инвентаре.
 */
UCLASS(ClassGroup=(SaoVR), meta=(BlueprintSpawnableComponent))
class SAO_VR_API USaoInventoryItemComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoInventoryItemComponent();

	virtual void BeginPlay() override;

	UFUNCTION(BlueprintPure, Category="Sao|Inventory")
	bool IsInInventory() const { return bInInventory; }

	UFUNCTION(BlueprintPure, Category="Sao|Inventory")
	bool CanBeStored() const { return bStorageEnabled; }

	UFUNCTION(BlueprintPure, Category="Sao|Inventory")
	FGuid GetItemId() const { return ItemId; }

	UFUNCTION(BlueprintCallable, Category="Sao|Inventory")
	void SetDisplayName(const FText& InName) { DisplayName = InName; }

	UFUNCTION(BlueprintPure, Category="Sao|Inventory")
	const FText& GetDisplayName() const { return DisplayName; }

	UFUNCTION(BlueprintCallable, Category="Sao|Inventory")
	void SetItemType(FName InType) { ItemType = InType; }

	UFUNCTION(BlueprintPure, Category="Sao|Inventory")
	FName GetItemType() const { return ItemType; }

	UFUNCTION(BlueprintCallable, Category="Sao|Inventory")
	void SetStorageEnabled(bool bEnabled) { bStorageEnabled = bEnabled; }

	/** Только инвентарь: переводит предмет в припаркованное состояние или обратно. */
	void SetInInventory(bool bNewInInventory);

private:
	UPROPERTY(VisibleAnywhere, Category="Sao|Inventory")
	FGuid ItemId;

	UPROPERTY(EditAnywhere, Category="Sao|Inventory")
	FText DisplayName;

	UPROPERTY(EditAnywhere, Category="Sao|Inventory")
	FName ItemType = FName(TEXT("Item"));

	UPROPERTY(EditAnywhere, Category="Sao|Inventory")
	bool bStorageEnabled = true;

	bool bInInventory = false;
};