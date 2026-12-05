#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SaoInventorySurfaceData.generated.h"

class UStaticMesh;

/** Запечённая поверхность: работает и в cooked-сборке без CPU-копии render buffers. */
USTRUCT()
struct SAO_VR_API FSaoInventoryMeshSurface
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Inventory")
	TSoftObjectPtr<UStaticMesh> Mesh;

	/** Равномерные по площади треугольников точки в локальных координатах меша. */
	UPROPERTY(EditAnywhere, Category="Inventory")
	TArray<FVector> Points;
};

UCLASS()
class SAO_VR_API USaoInventorySurfaceData : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Inventory")
	TArray<FSaoInventoryMeshSurface> Surfaces;

	const TArray<FVector>* FindPoints(const UStaticMesh* Mesh) const;

	/** Только при доступных CPU buffers; не меняет исходный меш и не имитирует bbox. */
	static bool BuildSurfacePoints(UStaticMesh* Mesh, int32 Count, TArray<FVector>& OutPoints);
};
