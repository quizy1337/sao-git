#include "Inventory/SaoInventoryComponent.h"

#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Inventory/SaoInventoryItemComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Menu/SaoMenuWidget.h"
#include "Menu/SaoVRMenuActor.h"
#include "Menu/SaoVRMenuComponent.h"
#include "SaoVRLog.h"
#include "Skills/SaoWeaponActor.h"

namespace
{
	const TCHAR* const GInventoryItemTypeWeapon = TEXT("Weapon");
}

USaoInventoryComponent::USaoInventoryComponent()
{
	// Инвентарь событийный: ни тика, ни покадрового поиска предметов у меню.
	PrimaryComponentTick.bCanEverTick = false;
}

// ---------------------------------------------------------------------- меню
ASaoVRMenuActor* USaoInventoryComponent::FindMenuActor() const
{
	const AActor* Owner = GetOwner();
	if (!IsValid(Owner))
	{
		return nullptr;
	}
	const USaoVRMenuComponent* Menu = Owner->FindComponentByClass<USaoVRMenuComponent>();
	return Menu ? Menu->GetMenuActor() : nullptr;
}

bool USaoInventoryComponent::IsReleaseLocationNearMenu(const FVector& ReleaseWorld, FVector* OutTargetWorld) const
{
	const ASaoVRMenuActor* Menu = FindMenuActor();
	if (!IsValid(Menu) || !Menu->IsMenuVisible() || Menu->IsMenuClosing())
	{
		return false;
	}

	// Корень меню — WidgetComponent в пикселях канвы, масштаб актора даёт см на пиксель.
	const FTransform Panel = Menu->GetActorTransform();
	const float Scale = static_cast<float>(FMath::Max(Panel.GetScale3D().X, 0.0001));
	const FVector Local = Panel.InverseTransformPosition(ReleaseWorld);

	const float HalfWidthCm = USaoMenuWidget::CanvasW * 0.5f * Scale + MenuBoundsPaddingCm;
	const float HalfHeightCm = USaoMenuWidget::CanvasH * 0.5f * Scale + MenuBoundsPaddingCm;
	// Как в CanvasToLocal: +X канвы -> -Y, +Y канвы -> -Z, а X — глубина от панели.
	const float LateralXCm = -Local.Y * Scale;
	const float LateralZCm = -Local.Z * Scale;
	const float DepthCm = Local.X * Scale;

	if (FMath::Abs(DepthCm) > MenuDepthToleranceCm
		|| FMath::Abs(LateralXCm) > HalfWidthCm
		|| FMath::Abs(LateralZCm) > HalfHeightCm)
	{
		return false;
	}

	if (OutTargetWorld)
	{
		// Затягиваем в центр панели, а не в точку случайного касания.
		*OutTargetWorld = Panel.GetLocation();
	}
	return true;
}

// ------------------------------------------------------------------ проверки
int32 USaoInventoryComponent::FindEntryIndex(const FGuid& ItemId) const
{
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		if (Entries[Index].Record.ItemId == ItemId)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

bool USaoInventoryComponent::CanStoreReleasedActor(AActor* Item, const FVector& ReleaseWorld,
	ESaoInventoryStoreResult* OutResult) const
{
	ESaoInventoryStoreResult Result = ESaoInventoryStoreResult::Success;

	if (!IsValid(Item))
	{
		Result = ESaoInventoryStoreResult::InvalidActor;
	}
	else if (Item->IsHidden())
	{
		// Уже припаркованный или невидимый актор повторно не кладём.
		Result = ESaoInventoryStoreResult::AlreadyStored;
	}
	else if (const USaoInventoryItemComponent* ItemData = Item->FindComponentByClass<USaoInventoryItemComponent>())
	{
		if (!ItemData->CanBeStored())
		{
			Result = ESaoInventoryStoreResult::StorageDisabled;
		}
		else if (ItemData->IsInInventory() || FindEntryIndex(ItemData->GetItemId()) != INDEX_NONE)
		{
			Result = ESaoInventoryStoreResult::AlreadyStored;
		}
	}
	else
	{
		Result = ESaoInventoryStoreResult::NotInventoryItem;
	}

	if (Result == ESaoInventoryStoreResult::Success)
	{
		if (Entries.Num() >= Capacity)
		{
			Result = ESaoInventoryStoreResult::InventoryFull;
		}
		else if (!FindMenuActor())
		{
			Result = ESaoInventoryStoreResult::MenuUnavailable;
		}
		else if (!IsReleaseLocationNearMenu(ReleaseWorld))
		{
			Result = ESaoInventoryStoreResult::OutsideMenuBounds;
		}
	}

	if (OutResult)
	{
		*OutResult = Result;
	}
	return Result == ESaoInventoryStoreResult::Success;
}

// ---------------------------------------------------------------- укладка
bool USaoInventoryComponent::BuildRecord(AActor* Item, const FTransform& StoredTransform,
	FSaoInventoryItemRecord& OutRecord) const
{
	const USaoInventoryItemComponent* ItemData = Item->FindComponentByClass<USaoInventoryItemComponent>();
	if (!ItemData)
	{
		return false;
	}

	OutRecord = FSaoInventoryItemRecord();
	OutRecord.ItemId = ItemData->GetItemId();
	OutRecord.DisplayName = ItemData->GetDisplayName().IsEmpty()
		? FText::FromString(Item->GetName())
		: ItemData->GetDisplayName();
	OutRecord.ItemType = ItemData->GetItemType();
	OutRecord.ActorClass = Item->GetClass();
	OutRecord.StoredActorTransform = StoredTransform;

	if (const ASaoWeaponActor* Weapon = Cast<ASaoWeaponActor>(Item))
	{
		OutRecord.bIsWeapon = true;
		OutRecord.WeaponDamage = Weapon->GetDamagePerHit();
		if (OutRecord.ItemType.IsNone())
		{
			OutRecord.ItemType = FName(GInventoryItemTypeWeapon);
		}
	}

	const FTransform ActorTransform = Item->GetActorTransform();
	TInlineComponentArray<UStaticMeshComponent*> MeshComponents(Item);
	for (const UStaticMeshComponent* MeshComponent : MeshComponents)
	{
		if (!IsValid(MeshComponent))
		{
			continue;
		}
		FSaoInventoryMeshSnapshot Snapshot;
		Snapshot.ComponentName = MeshComponent->GetFName();
		Snapshot.AttachParentName = MeshComponent->GetAttachParent()
			? MeshComponent->GetAttachParent()->GetFName()
			: NAME_None;
		Snapshot.AttachSocketName = MeshComponent->GetAttachSocketName();
		Snapshot.RelativeTransform = MeshComponent->GetRelativeTransform();
		Snapshot.ActorRelativeTransform = MeshComponent->GetComponentTransform().GetRelativeTransform(ActorTransform);
		Snapshot.StaticMesh = MeshComponent->GetStaticMesh();
		Snapshot.bVisible = MeshComponent->IsVisible();
		Snapshot.bHiddenInGame = MeshComponent->bHiddenInGame;

		const int32 MaterialCount = MeshComponent->GetNumMaterials();
		Snapshot.Materials.Reserve(MaterialCount);
		for (int32 MaterialIndex = 0; MaterialIndex < MaterialCount; ++MaterialIndex)
		{
			const UMaterialInterface* Material = MeshComponent->GetMaterial(MaterialIndex);
			// MID живёт только на акторе; для превью достаточно родительского ассета.
			if (const UMaterialInstanceDynamic* Dynamic = Cast<UMaterialInstanceDynamic>(Material))
			{
				Material = Dynamic->Parent;
			}
			if (Material)
			{
				Snapshot.Materials.Add(TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(Material)));
			}
			else
			{
				Snapshot.Materials.Add(TSoftObjectPtr<UMaterialInterface>());
			}
		}

		if (!OutRecord.PreviewMesh.IsValid() && IsValid(MeshComponent->GetStaticMesh()))
		{
			OutRecord.PreviewMesh = MeshComponent->GetStaticMesh();
		}
		OutRecord.Meshes.Add(MoveTemp(Snapshot));
	}

	return !OutRecord.Meshes.IsEmpty();
}

void USaoInventoryComponent::ParkActor(AActor* Item, TArray<FSaoInventoryParkedState>& OutStates) const
{
	OutStates.Reset();
	// Гасим тик у ВСЕХ компонентов, а не только у примитивов: детектор клинка
	// живёт отдельным UActorComponent и не должен работать у скрытого меча.
	TInlineComponentArray<UActorComponent*> Components(Item);
	OutStates.Reserve(Components.Num());
	for (UActorComponent* Component : Components)
	{
		if (!IsValid(Component))
		{
			continue;
		}
		FSaoInventoryParkedState State;
		State.Component = Component;
		State.bComponentTickEnabled = Component->IsComponentTickEnabled();
		if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component))
		{
			State.bSimulatePhysics = Primitive->IsSimulatingPhysics();
			State.SavedCollision = static_cast<uint8>(Primitive->GetCollisionEnabled());
			Primitive->SetSimulatePhysics(false);
			Primitive->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		Component->SetComponentTickEnabled(false);
		OutStates.Add(State);
	}

	Item->SetActorTickEnabled(false);
	Item->SetActorEnableCollision(false);
	Item->SetActorHiddenInGame(true);
}

void USaoInventoryComponent::UnparkActor(AActor* Item, const TArray<FSaoInventoryParkedState>& States) const
{
	Item->SetActorEnableCollision(true);
	Item->SetActorHiddenInGame(false);
	Item->SetActorTickEnabled(true);

	for (const FSaoInventoryParkedState& State : States)
	{
		UActorComponent* Component = State.Component;
		if (!IsValid(Component))
		{
			continue;
		}
		Component->SetComponentTickEnabled(State.bComponentTickEnabled);
		if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component))
		{
			Primitive->SetCollisionEnabled(static_cast<ECollisionEnabled::Type>(State.SavedCollision));
			if (State.bSimulatePhysics)
			{
				Primitive->SetSimulatePhysics(true);
			}
		}
	}
}

bool USaoInventoryComponent::TryStoreReleasedActor(AActor* Item, const FVector& ReleaseWorld)
{
	ESaoInventoryStoreResult Reason = ESaoInventoryStoreResult::Busy;
	if (!CanStoreReleasedActor(Item, ReleaseWorld, &Reason))
	{
		LastStoreResult = Reason;
		return false;
	}

	FVector TargetWorld = ReleaseWorld;
	if (!IsReleaseLocationNearMenu(ReleaseWorld, &TargetWorld))
	{
		LastStoreResult = ESaoInventoryStoreResult::OutsideMenuBounds;
		return false;
	}
	ASaoVRMenuActor* Menu = FindMenuActor();
	if (!Menu)
	{
		LastStoreResult = ESaoInventoryStoreResult::MenuUnavailable;
		return false;
	}

	USaoInventoryItemComponent* ItemData = Item->FindComponentByClass<USaoInventoryItemComponent>();
	FSaoInventoryEntry Entry;
	// Снимок и эффект — до парковки: у эффекта ещё есть настоящая геометрия.
	if (!ItemData || !BuildRecord(Item, Item->GetActorTransform(), Entry.Record))
	{
		LastStoreResult = ESaoInventoryStoreResult::SnapshotFailed;
		return false;
	}

	OnItemStoring.Broadcast(Item, Menu, TargetWorld);

	ParkActor(Item, Entry.ParkedStates);
	ItemData->SetInInventory(true);
	Entry.Actor = Item;
	Entries.Add(MoveTemp(Entry));

	LastStoreResult = ESaoInventoryStoreResult::Success;
	OnInventoryChanged.Broadcast();
	UE_LOG(LogSaoVR, Display, TEXT("[SaoInventory] stored type=%s id=%s items=%d/%d"),
		*Entries.Last().Record.ItemType.ToString(), *Entries.Last().Record.ItemId.ToString(),
		Entries.Num(), Capacity);
	return true;
}

// ---------------------------------------------------------------- возврат
bool USaoInventoryComponent::TryRetrieve(const FGuid& ItemId, const FTransform& PlaceTransform, AActor*& OutActor)
{
	OutActor = nullptr;
	const int32 Index = FindEntryIndex(ItemId);
	if (Index == INDEX_NONE)
	{
		return false;
	}
	if (PlaceTransform.ContainsNaN())
	{
		return false;
	}

	FSaoInventoryEntry& Entry = Entries[Index];
	AActor* Item = Entry.Actor;
	USaoInventoryItemComponent* ItemData = IsValid(Item)
		? Item->FindComponentByClass<USaoInventoryItemComponent>()
		: nullptr;
	if (!IsValid(Item) || !ItemData)
	{
		// Запись со снимком остаётся: предмет можно будет восстановить будущим save-сервисом.
		UE_LOG(LogSaoVR, Warning, TEXT("[SaoInventory] retrieve: actor for %s unavailable, snapshot kept"),
			*Entry.Record.ItemId.ToString());
		return false;
	}

	UnparkActor(Item, Entry.ParkedStates);
	Item->SetActorTransform(PlaceTransform, /*bSweep=*/false, nullptr, ETeleportType::TeleportPhysics);
	// Сначала снимаем флаг, иначе оружие не разрешит себе свободную физику.
	ItemData->SetInInventory(false);

	OutActor = Item;
	Entries.RemoveAt(Index);
	OnInventoryChanged.Broadcast();
	UE_LOG(LogSaoVR, Display, TEXT("[SaoInventory] retrieved id=%s items=%d/%d"),
		*ItemId.ToString(), Entries.Num(), Capacity);
	return true;
}

TArray<FSaoInventoryItemRecord> USaoInventoryComponent::GetItems() const
{
	TArray<FSaoInventoryItemRecord> Items;
	Items.Reserve(Entries.Num());
	for (const FSaoInventoryEntry& Entry : Entries)
	{
		Items.Add(Entry.Record);
	}
	return Items;
}

void USaoInventoryComponent::SetCapacity(int32 InCapacity)
{
	Capacity = FMath::Clamp(InCapacity, 1, 128);
	// Ужимать хранилище ниже занятого нельзя: предметы иначе стали бы недоступны.
	Capacity = FMath::Max(Capacity, Entries.Num());
}

void USaoInventoryComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Инвентарь не должен уносить скрытые акторы с собой: возвращаем их в мир.
	for (FSaoInventoryEntry& Entry : Entries)
	{
		AActor* Item = Entry.Actor;
		if (!IsValid(Item))
		{
			continue;
		}
		UnparkActor(Item, Entry.ParkedStates);
		Item->SetActorTransform(Entry.Record.StoredActorTransform, false, nullptr, ETeleportType::TeleportPhysics);
		if (USaoInventoryItemComponent* ItemData = Item->FindComponentByClass<USaoInventoryItemComponent>())
		{
			ItemData->SetInInventory(false);
		}
	}
	Entries.Reset();

	Super::EndPlay(EndPlayReason);
}