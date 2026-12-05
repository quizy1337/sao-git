#include "Inventory/SaoInventoryItemComponent.h"

USaoInventoryItemComponent::USaoInventoryItemComponent()
{
	// Инвентарь работает по событиям: паспорт предмета не тикает.
	PrimaryComponentTick.bCanEverTick = false;
}

void USaoInventoryItemComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!ItemId.IsValid())
	{
		ItemId = FGuid::NewGuid();
	}
	if (DisplayName.IsEmpty() && GetOwner())
	{
		DisplayName = FText::FromString(GetOwner()->GetName());
	}
}

void USaoInventoryItemComponent::SetInInventory(bool bNewInInventory)
{
	if (bInInventory == bNewInInventory)
	{
		return;
	}
	bInInventory = bNewInInventory;
}