// Copyright Epic Games, Inc. All Rights Reserved.
//
// Синтетический аватар для мультиплеерного перф-замера (SaoMP.*).
//
// Зачем отдельный актор, а не настоящий игрок: сетевого слоя в проекте нет,
// а бюджет 90 FPS надо мерить с восемью видимыми аватарами, мечами, трейлами
// и VFX. Прокси повторяет нагрузку по пикселям/дровам, но не участвует
// в геймплее: без коллизии, урона, репликации и GAS.
//
// Важно про ассеты: полнотелого манекена в Content нет — в /Game/XRMannequins
// лежат только кисти (SKM_MannyXR_left/right), а скелет SK_MannequinsXR полный.
// Поэтому тело собрано из двух статик-мешей (цилиндр + голова), кисти —
// настоящие скелетные меши манекена с idle-клипом, меч — настоящий SM_Sword,
// трейл — настоящий USaoBladeTrailComponent, VFX — эмиссивная сфера.
// Это консервативнее реального аватара по дровам (4 видимых компонента тела
// вместо 1–2), но слабее по скиннингу: скиннинг только кистей.
//
// Геометрия тела/головы/меча подгоняется по GetBounds() ассета, а не по
// захардкоженным размерам: у SM_Cylinder и меча может быть любой pivot.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "SaoMPAvatarProxy.generated.h"

class UAnimationAsset;
class UMaterialInterface;
class UProceduralMeshComponent;
class USceneComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class USaoBladeTrailComponent;

DECLARE_LOG_CATEGORY_EXTERN(LogSaoMP, Log, All);

UCLASS()
class SAO_VR_API ASaoMPAvatarProxy : public AActor
{
	GENERATED_BODY()

public:
	ASaoMPAvatarProxy();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Поставить прокси после SpawnActor: индекс, точка на полу, куда смотрит. */
	void InitProxy(int32 InIndex, const FVector& InFeetLocation, float InFacingYaw);

	/** Одна машинно-читаемая строка для SaoMP.Status. */
	FString GetStatusString() const;

	/** Сколько сэмплов сейчас в ленте трейла (0 = трейл не пишется). */
	int32 GetTrailSamples() const;

	/** Ассеты загрузились и основные компоненты готовы. */
	bool IsReady() const { return bAssetsReady; }

private:
	void LoadAssets();
	void BuildAura();
	bool GetBladeSpan(FVector& OutTip, FVector& OutBase) const;

	/** Подогнать статик-меш по высоте/радиусу и поставить его центр в CenterZ. */
	static void FitStaticMesh(UStaticMeshComponent* Component, float TargetHeightCm, float TargetRadiusCm, float CenterZ);

	/** Выровнять длинную ось меча по +Z и поставить пятку в руку. */
	void AlignSword();

	UPROPERTY(VisibleAnywhere, Category = "SaoMP")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "SaoMP")
	TObjectPtr<USceneComponent> BodyPivot;

	UPROPERTY(VisibleAnywhere, Category = "SaoMP")
	TObjectPtr<UStaticMeshComponent> BodyMesh;

	UPROPERTY(VisibleAnywhere, Category = "SaoMP")
	TObjectPtr<UStaticMeshComponent> HeadMesh;

	UPROPERTY(VisibleAnywhere, Category = "SaoMP")
	TObjectPtr<USkeletalMeshComponent> RightHand;

	UPROPERTY(VisibleAnywhere, Category = "SaoMP")
	TObjectPtr<USkeletalMeshComponent> LeftHand;

	/** Плечо правой руки: вращается в Tick, вместе с ним качаются кисть и меч. */
	UPROPERTY(VisibleAnywhere, Category = "SaoMP")
	TObjectPtr<USceneComponent> SwordPivot;

	UPROPERTY(VisibleAnywhere, Category = "SaoMP")
	TObjectPtr<UStaticMeshComponent> SwordMesh;

	UPROPERTY(VisibleAnywhere, Category = "SaoMP")
	TObjectPtr<USaoBladeTrailComponent> Trail;

	/** Эмиссивная сфера-аура: одна translucent-секция, это и есть VFX-нагрузка. */
	UPROPERTY(VisibleAnywhere, Category = "SaoMP")
	TObjectPtr<UProceduralMeshComponent> Aura;

	UPROPERTY(EditDefaultsOnly, Category = "SaoMP")
	float BodyHeightCm = 150.0f;

	UPROPERTY(EditDefaultsOnly, Category = "SaoMP")
	float BodyRadiusCm = 22.0f;

	UPROPERTY(EditDefaultsOnly, Category = "SaoMP")
	float HeadSizeCm = 24.0f;

	UPROPERTY(EditDefaultsOnly, Category = "SaoMP")
	float HeadCenterZ = 162.0f;

	UPROPERTY(EditDefaultsOnly, Category = "SaoMP")
	float SwordLengthCm = 100.0f;

	UPROPERTY(EditDefaultsOnly, Category = "SaoMP")
	float SwingAmplitudeDeg = 65.0f;

	UPROPERTY(EditDefaultsOnly, Category = "SaoMP")
	float SwingSpeedRad = 2.2f;

	UPROPERTY(EditDefaultsOnly, Category = "SaoMP")
	float AuraRadiusCm = 55.0f;

	/** Для прокси порог ниже геймплейного (1000), иначе лента не живёт на качании. */
	UPROPERTY(EditDefaultsOnly, Category = "SaoMP")
	float TrailMinTipSpeed = 120.0f;

	int32 Index = 0;
	float FacingYaw = 0.0f;
	float AgeSeconds = 0.0f;
	bool bAssetsReady = false;
};