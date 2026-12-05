// Copyright Epic Games, Inc. All Rights Reserved.
//
// Компонент модульного аватара на пешке.
//
// Ответственность: собрать (или переиспользовать) Mutable-инстанс CO_SaoPlayerAvatar,
// применить к нему внешность из USaoAvatarSubsystem и отдать результат в меши пешки.
//
// Два меша на одном скелете SK_MannequinsXR:
//   Body — тело, руки, ноги, одежда (на GetMesh() пешки, его и цепляет IK);
//   Head — голова, волосы, глаза (дочерний USkeletalMeshComponent с
//          SetLeaderPoseComponent(GetMesh()), чтобы поза шла от тела).
//
// Почему голова отдельно: своя камера HMD не должна видеть лицо/глаза изнутри
// (это и артефакты, и лишняя стоимость), но зеркало и чужие игроки обязаны видеть
// голову целиком. bOwnerNoSee на HeadMesh прячет его от вида, которым владеет
// пешка, а SceneCapture зеркала владельца не имеет (GetViewOwner() == nullptr) —
// поэтому там голова рисуется. Проверено по исходникам 5.8:
// SceneCaptureComponent.h:272 и PrimitiveSceneProxy.cpp:1588.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Avatar/SaoAvatarTypes.h"
#include "SaoAvatarComponent.generated.h"

class AVRPlayerPawn;
class USkeletalMeshComponent;
class UCustomizableObject;
class UCustomizableObjectInstance;
class UCustomizableSkeletalComponent;

UCLASS(ClassGroup = (SaoVR), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoAvatarComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoAvatarComponent();

	/** Связать с пешкой и собрать аватар. Идемпотентно. */
	void Init(AVRPlayerPawn* InPawn);

	/** Применить внешность (из подсистемы или от зеркала). */
	void ApplyAppearance(const FSaoAvatarAppearance& InAppearance);

	/** Перечитать внешность из подсистемы и применить. */
	void RefreshFromSubsystem();

	/** Голова аватара (nullptr, пока аватар не собран). */
	USkeletalMeshComponent* GetHeadMesh() const { return HeadMesh; }

	/** Инстанс Mutable (nullptr, пока CO не загружен). */
	UCustomizableObjectInstance* GetAvatarInstance() const { return AvatarInstance; }

	/** Аватар реально существует и его меши сгенерированы. */
	bool IsAvatarReady() const;

	/** Строка состояния для консоли SaoAvatar.Status. */
	FString GetStatusString() const;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Создать HeadMesh/кастомные компоненты и загрузить CO. */
	void BuildAvatarRig();

	/** Создать инстанс CO (или переиспользовать) и применить параметры. */
	void EnsureInstance();

	/** Записать параметры внешности в инстанс (Enum/Color). */
	void PushParametersToInstance();

	/** Попросить Mutable перегенерировать меши (async). */
	void RequestMeshUpdate();

	/** Только локальный зритель не должен видеть свою голову изнутри. */
	void ApplyHeadVisibilityForViewer();

	UPROPERTY(Transient)
	TObjectPtr<AVRPlayerPawn> Pawn;

	/** Голова/волосы/глаза: дочерний меш с позой от тела. */
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> HeadMesh;

	/** Mutable-компоненты: тело и голова. */
	UPROPERTY(Transient)
	TObjectPtr<UCustomizableSkeletalComponent> BodyCustomizable;

	UPROPERTY(Transient)
	TObjectPtr<UCustomizableSkeletalComponent> HeadCustomizable;

	UPROPERTY(Transient)
	TObjectPtr<UCustomizableObjectInstance> AvatarInstance;

	/** CO грузится по мягкому пути из [SaoVR.Avatar] AvatarObject. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Avatar")
	TSoftObjectPtr<UCustomizableObject> AvatarObject;

	/** Имя компонента тела внутри CO. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Avatar")
	FName BodyComponentName = FName(TEXT("Body"));

	/** Имя компонента головы внутри CO. */
	UPROPERTY(EditAnywhere, Category = "SaoVR|Avatar")
	FName HeadComponentName = FName(TEXT("Head"));

	FSaoAvatarAppearance CurrentAppearance;

	bool bRigBuilt = false;
	bool bInstanceReady = false;
	bool bRandomizedThisRun = false;
};