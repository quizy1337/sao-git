// Copyright Epic Games, Inc. All Rights Reserved.
//
// Платформа для тестов меча и урона.
//
// Это геометрия стенда: приподнятая квадратная площадка, на которую ставится
// тренировочная мишень (ASaoTargetDummy). Мишень — отдельная сущность, потому что
// у неё свои HP, метка враждебности и HP-пояс; платформа только держит её.
// Опционально платформа умеет спавнить мишень сама (bSpawnTargetOnBeginPlay) —
// это удобно для скриптовых прогонов и консольных тестов.
//
// Всё из примитивов движка (Cube), без ассетов: стенд не должен зависеть от
// контента, который можно случайно переименовать.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "SaoTrainingPlatform.generated.h"

class ASaoTargetDummy;
class UStaticMeshComponent;

UCLASS()
class SAO_VR_API ASaoTrainingPlatform : public AActor
{
	GENERATED_BODY()

public:
	ASaoTrainingPlatform();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Platform")
	TObjectPtr<UStaticMeshComponent> PlatformMesh = nullptr;

	/** Сторона площадки, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Platform", meta = (ClampMin = "50.0"))
	float PlatformSizeCm = 400.0f;

	/** Высота площадки, см (верх = низ + высота). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Platform", meta = (ClampMin = "2.0"))
	float PlatformHeightCm = 20.0f;

	/** Спавнить мишень в BeginPlay (если в уровне мишень не поставлена вручную). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Platform")
	bool bSpawnTargetOnBeginPlay = false;

	/** Класс мишени; по умолчанию — ASaoTargetDummy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Platform")
	TSubclassOf<ASaoTargetDummy> TargetClass;

	/** Смещение мишени от центра площадки в локальных XY, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Platform")
	FVector TargetOffset = FVector::ZeroVector;

	/** Дополнительный yaw мишени поверх yaw платформы, градусы. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Platform")
	float TargetYawOffset = 0.0f;

	/** Поставить мишень на площадку сейчас. Повторный вызов вернёт уже стоящую. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Platform")
	ASaoTargetDummy* SpawnTargetNow();

	UFUNCTION(BlueprintPure, Category = "Sao|Platform")
	ASaoTargetDummy* GetSpawnedTarget() const { return SpawnedTarget; }

protected:
	/** Пересчитать масштаб и посадку меша площадки по размерам. */
	void ApplyPlatformDimensions();

	UPROPERTY(Transient)
	TObjectPtr<ASaoTargetDummy> SpawnedTarget = nullptr;
};