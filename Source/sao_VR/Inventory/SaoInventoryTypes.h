// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPtr.h"
#include "SaoInventoryTypes.generated.h"

class AActor;
class UMaterialInterface;
class UStaticMesh;

UENUM(BlueprintType)
enum class ESaoInventoryStoreResult : uint8
{
	Success,
	Busy,
	InvalidActor,
	NotInventoryItem,
	StorageDisabled,
	AlreadyStored,
	InventoryFull,
	MenuUnavailable,
	OutsideMenuBounds,
	StillHeld,
	UnsupportedActor,
	SnapshotFailed
};

UENUM(BlueprintType)
enum class ESaoInventoryRetrieveResult : uint8
{
	Success,
	Busy,
	NotFound,
	InvalidTransform,
	ActorUnavailable,
	RestoreFailed
};

/** Данные внешнего вида не содержат ссылок на живые компоненты/акторы. */
USTRUCT(BlueprintType)
struct SAO_VR_API FSaoInventoryMeshSnapshot
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	FName ComponentName = NAME_None;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	FName AttachParentName = NAME_None;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	FName AttachSocketName = NAME_None;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	FTransform RelativeTransform = FTransform::Identity;

	/** Позволяет отрисовать составной предмет независимо от исходной иерархии. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	FTransform ActorRelativeTransform = FTransform::Identity;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	TSoftObjectPtr<UStaticMesh> StaticMesh;

	/** Для MID хранится родительский asset; точные runtime MID остаются на акторе. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	TArray<TSoftObjectPtr<UMaterialInterface>> Materials;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	bool bVisible = true;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	bool bHiddenInGame = false;
};

/**
 * Сериализуемое описание для UI/будущего save-сервиса, а не универсальный actor save.
 * В этой версии инвентарь возвращает тот же живой актор; диск и respawn не реализуются.
 */
USTRUCT(BlueprintType)
struct SAO_VR_API FSaoInventoryItemRecord
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	FGuid ItemId;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	FText DisplayName;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	FName ItemType = NAME_None;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	TSoftClassPtr<AActor> ActorClass;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	TSoftObjectPtr<UStaticMesh> PreviewMesh;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	TArray<FSaoInventoryMeshSnapshot> Meshes;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	FTransform StoredActorTransform = FTransform::Identity;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	bool bIsWeapon = false;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category="Inventory")
	float WeaponDamage = 0.0f;
};
