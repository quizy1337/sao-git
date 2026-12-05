// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SaoSkyDomeComponent.generated.h"

class AVRPlayerPawn;
class UStaticMeshComponent;

/**
 * Небо игрока: unlit-купол (сфера) вокруг VR-корня.
 *
 * Вынесено из AVRPlayerPawn вместе с остальными подсистемами пешки. Купол
 * висит на VROrigin, поэтому следует за игроком и не наклоняется от головы;
 * коллизии у него нет — иначе игрок внутри сферы выталкивался бы физикой.
 *
 * Компонент НЕ тикает сам (PrimaryComponentTick.bCanEverTick = false):
 * купол статичен и создаётся один раз, покадровой работы у него нет.
 */
UCLASS(ClassGroup=(SaoVR), meta=(BlueprintSpawnableComponent))
class SAO_VR_API USaoSkyDomeComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoSkyDomeComponent();

	/** Привязка к пешке: вешает купол на VROrigin. Зовётся из BeginPlay пешки, идемпотентно. */
	void Init(AVRPlayerPawn* InPawn);

	/** Создаёт купол, если его ещё нет (идемпотентно). */
	void EnsureSkyDome();

protected:
	/** Пешка-владелец: её VR-корень — родитель купола. */
	UPROPERTY(Transient)
	TObjectPtr<AVRPlayerPawn> Pawn;

	/**
	 * Меш купола. Создаётся в рантайме (NewObject), а не в конструкторе: сфера и
	 * материал грузятся по мягким путям, и их отсутствие не должно ломать CDO.
	 */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> SkyDomeComponent;
};