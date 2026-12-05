// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SaoItemPreviewActor.generated.h"

class USceneCaptureComponent2D;
class UStaticMeshComponent;
class UStaticMesh;
class UTexture;
class UTextureRenderTarget2D;

/**
 * Невидимый актор-витрина для окна Appraisal.
 *
 * Живёт далеко под миром: SceneCapture2D смотрит на статический меш предмета
 * и пишет его base color в прозрачный рендер-таргет. Виджет показывает таргет
 * как обычную картинку, поэтому 3D-модель оказывается «внутри» окна меню.
 */
UCLASS()
class SAO_VR_API ASaoItemPreviewActor : public AActor
{
	GENERATED_BODY()

public:
	ASaoItemPreviewActor();

	/** Подставить меш и вписать его в кадр (максимальная сторона ~90 см). */
	void ShowMesh(UStaticMesh* InMesh);

	UTexture* GetRenderTexture() const;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Sao|Preview")
	TObjectPtr<USceneCaptureComponent2D> Capture;

	UPROPERTY(VisibleAnywhere, Category = "Sao|Preview")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	/** Белая подложка за предметом: иначе фон рендер-таргета чёрный. */
	UPROPERTY(VisibleAnywhere, Category = "Sao|Preview")
	TObjectPtr<UStaticMeshComponent> Backdrop;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> RenderTarget;
};