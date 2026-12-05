// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HeadMountedDisplayTypes.h"
#include "SaoMenuHandGestureComponent.generated.h"

class IHandTracker;

/**
 * Свайп вниз распознан: рука и МИРОВАЯ ТОЧКА СТАРТА свайпа (там открывается меню).
 * Свайп только открывает: закрытие меню — отдельное правило (игрок отошёл на 0.5 м).
 */
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnSaoMenuSwipeDown, EControllerHand, FVector);

/** Состояние свайпа для одной руки: у каждой свой якорь и свой взвод. */
struct FSaoMenuSwipeHand
{
	/** Кисть-источник (PoseableMesh на контроллере); пусто — идём в hand tracking. */
	TWeakObjectPtr<USceneComponent> Mesh;

	/** Кость кончика указательного пальца (index_03_l / index_03_r). */
	FName BoneName;

	bool bArmed = false;
	bool bHasLastSample = false;
	FVector LastSample = FVector::ZeroVector;
	double LastSampleTime = 0.0;
};

/**
 * Детектор жеста «свайп сверху вниз указательным пальцем».
 *
 * Источник по умолчанию — кончик указательного пальца ВИДИМОЙ кисти: PoseableMesh
 * на грип-компоненте контроллера, кость index_03_l/index_03_r. Это та же кисть,
 * которую видит игрок: грип гнёт средний/безымянный/мизинец, указательный остаётся
 * вытянутым — и свайп считается именно по нему, а не по абстрактному трекеру.
 *
 * Запасной источник (если пешка не отдала кисть) — IHandTracker плагина
 * OpenXRHandTracking. Плагин уже возвращает мировые координаты (сам умножает на
 * GetTrackingToWorldTransform), поэтому повторно применять VROrigin НЕЛЬЗЯ:
 * иначе точка уезжает на величину трансформа пешки (так и было до правки).
 *
 * Жест взводится только в позе «грип зажат, триггер не тронут» (ставится пешкой
 * из Enhanced Input). Без позы обычный взмах рукой меню не открывает.
 */
UCLASS(ClassGroup = (VR), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoMenuHandGestureComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoMenuHandGestureComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	/**
	 * Куда смотреть за кончиком указательного пальца: компонент кисти в мире и
	 * имя кости (index_03_l / index_03_r). Пешка зовёт это после AttachTemplateHands.
	 */
	void SetFingertipSource(EControllerHand Hand, USceneComponent* HandMesh, FName IndexTipBone);

	/** Есть ли живой трекер рук (запасной источник, когда кисть не задана). */
	bool IsHandTrackingAvailable() const;

	/** Мировая позиция кончика указательного пальца; false — данных нет. */
	bool GetFingertipLocation(EControllerHand Hand, FVector& OutWorld) const;

	/** Какая рука сейчас даёт валидный кончик пальца (для тача меню и логов). */
	bool SampleFingertipHand(EControllerHand& OutHand, FVector& OutWorld) const;

	/** Мировая позиция произвольного кейпоинта (только hand tracking; отладка). */
	bool GetKeypointLocation(EControllerHand Hand, EHandKeypoint Keypoint, FVector& OutWorld) const;

	/**
	 * Поза «можно свайпать»: её выставляет пешка из Enhanced Input
	 * (грип зажат, триггер не тронут). Без позы жест не взводится.
	 */
	void SetSwipePoseActive(bool bActive);

	/**
	 * Отладка без шлема: прогнать синтетический свайп вниз (25 см за два кадра)
	 * через тот же детектор, что и настоящий жест, и написать PASS/FAIL в лог.
	 */
	void DebugRunSwipeTest();

	/** Состояние детектора одной строкой (exec SaoMenuStatus). */
	FString DescribeState() const;

	/** Свайп вниз распознан: рука и мировая точка старта свайпа. */
	FOnSaoMenuSwipeDown OnSwipeDown;

	/** Минимальная длина свайпа вниз, см. */
	UPROPERTY(EditAnywhere, Category = "Swipe")
	float SwipeDistanceCm = 18.0f;

	/** Максимальное время свайпа, с. По просьбе quizy ослаблено в 1.5 раза (0.40 -> 0.60):
	 *  прежний порог требовал слишком быстрого взмаха. */
	UPROPERTY(EditAnywhere, Category = "Swipe")
	float SwipeMaxDuration = 0.60f;

	/** Допустимый боковой уход пальца, см. */
	UPROPERTY(EditAnywhere, Category = "Swipe")
	float SwipeMaxSideDriftCm = 12.0f;

private:
	static int32 HandIndex(EControllerHand Hand)
	{
		return Hand == EControllerHand::Left ? 0 : 1;
	}

	static EControllerHand HandFromIndex(int32 Index)
	{
		return Index == 0 ? EControllerHand::Left : EControllerHand::Right;
	}

	IHandTracker* GetTracker() const;

	/** Мировой кончик указательного пальца из кисти (или из hand tracking). */
	bool SampleHandWorld(EControllerHand Hand, FVector& OutWorld) const;

	/** Один сэмпл через детектор; true — на этом сэмпле распознан свайп. */
	bool DetectSwipeOnSample(FSaoMenuSwipeHand& State, EControllerHand Hand,
		const FVector& Sample, double NowTime);

	void ResetHandStates(bool bArm);

	/** Шаг отладочного самотеста (вызывается из TickComponent, пока bDebugSwipeTest). */
	void RunDebugSwipeStep(double NowTime);

	FSaoMenuSwipeHand Hands[2];

	/** true, пока грип зажат и триггер не тронут (ставится из Enhanced Input). */
	bool bSwipePoseActive = false;

	// ------------------------------------------------------- отладочный самотест
	bool bDebugSwipeTest = false;
	int32 DebugSwipeStep = 0;
	FVector DebugSwipeStart = FVector::ZeroVector;
	bool bDebugSwipeFired = false;
};