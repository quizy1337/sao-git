// Copyright Epic Games, Inc. All Rights Reserved.
//
// Зеркало кастомизации.
//
// Что делает:
//   * держит плоскость-зеркало с текстурой, которую пишет SceneCapture2D;
//   * включает захват ТОЛЬКО когда локальный игрок рядом (вдали — 0.00 мс);
//   * показывает справа от рамы меню в стиле главного меню и принимает нажатия
//     кончиком указательного пальца видимой кисти (тот же палец index_03_l/r,
//     что и у главного меню);
//   * меняет внешность через USaoAvatarSubsystem и сразу применяет её к аватару.
//
// Почему один SceneCapture, а не PlanarReflection: planar reflection в Forward
// стоит лишний проход всей сцены и в стерео VR съедает бюджет 90 FPS; capture
// обновляется с частотой ниже кадра и только в радиусе. Это записано в плане.
//
// Почему голова игрока видна в зеркале: SceneCapture не имеет ViewOwner
// (USceneCaptureComponent::GetViewOwner() == nullptr), поэтому bOwnerNoSee на
// голове его не скрывает. Проверено по исходникам 5.8 (SceneCaptureComponent.h:272,
// PrimitiveSceneProxy.cpp:1588).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Mirror/SaoMirrorMenuWidget.h"
#include "SaoMirrorActor.generated.h"

class USceneComponent;
class UStaticMeshComponent;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UMaterialInstanceDynamic;
class UWidgetComponent;
class AVRPlayerPawn;

UCLASS()
class SAO_VR_API ASaoMirrorActor : public AActor
{
	GENERATED_BODY()

public:
	ASaoMirrorActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Игрок в радиусе активации (для логов и отладки). */
	bool IsPlayerNear() const { return bPlayerNear; }

	/** Меню зеркала открыто. */
	bool IsMenuOpen() const { return bMenuOpen; }

	/** Одна машинно-читаемая строка для SaoMirrorStatus. */
	FString GetStatusString() const;

	/** Высота зеркала над полом (см) — для расстановки из кода. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror")
	float MirrorCenterHeightCm = 104.0f;

	/** Ширина/высота зеркального полотна (см) — вертикальный ростовой формат. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror")
	FVector2D MirrorSizeCm = FVector2D(110.0f, 185.0f);

protected:
	/** Мировая поза камеры захвата, отражённая относительно плоскости зеркала. */
	FTransform ComputeMirroredCameraTransform(const FVector& EyeLocation, const FTransform& EyeTransform) const;

	/** Обновить захват (вызывается по таймеру частоты). */
	void CaptureMirror(const FVector& EyeLocation, const FTransform& EyeTransform);

	/** Показать/скрыть меню, подтянуть альфу. */
	void UpdateMenuVisibility(float DeltaSeconds, AVRPlayerPawn* PlayerPawn, float DistanceCm);

	/** Приём нажатий пальцем по элементам меню. */
	void HandleFingertipPress(AVRPlayerPawn* PlayerPawn, float DistanceCm);

	/** Применить выбранный элемент меню. */
	void ApplyElement(int32 Category, int32 Element);

	/** Перечитать внешность из подсистемы в виджет. */
	void RefreshMenuAppearance();

	UPROPERTY(VisibleAnywhere, Category = "SaoVR|Mirror")
	TObjectPtr<USceneComponent> Root;

	/** Полотно зеркала (плоскость). */
	UPROPERTY(VisibleAnywhere, Category = "SaoVR|Mirror")
	TObjectPtr<UStaticMeshComponent> MirrorPlane;

	/** Рама вокруг полотна (необязательный статик-меш из ini). */
	UPROPERTY(VisibleAnywhere, Category = "SaoVR|Mirror")
	TObjectPtr<UStaticMeshComponent> FrameMesh;

	UPROPERTY(VisibleAnywhere, Category = "SaoVR|Mirror")
	TObjectPtr<USceneCaptureComponent2D> Capture;

	/** Меню справа от рамы. */
	UPROPERTY(VisibleAnywhere, Category = "SaoVR|Mirror")
	TObjectPtr<UWidgetComponent> MenuWidgetComponent;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> MirrorTarget;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MirrorMID;

	UPROPERTY(Transient)
	TObjectPtr<USaoMirrorMenuWidget> MenuWidget;

	/** Игрок в радиусе активации. */
	bool bPlayerNear = false;

	/** Меню открыто. */
	bool bMenuOpen = false;

	/** Дальность захвата зеркала, см. В ростовом зеркале дальний город не виден:
	 *  при 6000 см кадр захвата стоил 633 draw / 4.69 мс (ProfileGPU 2026-12-03).
	 *  Значение перекрывается ключом [SaoVR.Mirror] CaptureMaxViewDistanceCm. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror")
	float CaptureMaxViewDistanceCm = 1200.0f;

	/** Тени в захвате. 504 из 633 draw кадра захвата — это shadow pass;
	 *  в отражении они не читаются. Перекрывается ключом bCaptureShadows. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror")
	bool bCaptureShadows = false;

	/** Аккумулятор частоты захвата. */
	float CaptureAccumulator = 0.0f;

	/** Плавное открытие меню (0..1). */
	float MenuAlpha = 0.0f;

	/** Предыдущий нажатый элемент (защита от повторного срабатывания). */
	int32 LastPressedCategory = INDEX_NONE;
	int32 LastPressedElement = INDEX_NONE;
	float PressCooldown = 0.0f;

	// ---------------------------------------------------------------- настройки

	/** Радиус, в котором зеркало вообще начинает захват, см. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror")
	float ActivationRadiusCm = 400.0f;

	/** Дистанция, на которой открывается меню, см. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror")
	float MenuDistanceCm = 260.0f;

	/** Частота обновления отражения, Гц (вдали — ноль). */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror")
	float CaptureHz = 24.0f;

	/** Разрешение рендер-таргета. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror")
	int32 RenderTargetSize = 1024;

	/** Насколько палец должен приблизиться к плоскости меню, см. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror")
	float PressDistanceCm = 2.5f;

	/** Масштаб виджета: 1 px канвы = столько см. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror")
	float MenuScaleCm = 0.045f;

	/** Смещение меню вправо от центра зеркала, см. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror")
	float MenuOffsetRightCm = 96.0f;

	/** Смещение меню по высоте относительно центра зеркала, см. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror")
	float MenuOffsetUpCm = 12.0f;

	/** Материал зеркала (параметр MirrorTexture — рендер-таргет). */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror|Assets")
	FString MirrorMaterialPath = TEXT("/Game/SaoAssets/Mirror/M_SaoMirror.M_SaoMirror");

	/** Меш полотна; по умолчанию движковая плоскость. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror|Assets")
	FString PlaneMeshPath = TEXT("/Engine/BasicShapes/Plane.Plane");

	/** Меш рамы (стоячая дубовая/золочёная рама). */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Mirror|Assets")
	FString FrameMeshPath = TEXT("/Game/SaoAssets/Mirror/SM_SaoMirrorFrame.SM_SaoMirrorFrame");
};