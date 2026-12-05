// Copyright Epic Games, Inc. All Rights Reserved.
//
// HP-пояс сущности: парящая дуга вокруг середины роста.
//
// Требование (quizy):
//   * висит на середине роста сущности;
//   * «летающий пояс» шириной 10 см, летает кольцом на радиусе 0.5 м и обгибает
//     1/3 кольца вокруг существа;
//   * всегда находится в правой части существа с точки зрения игрока;
//   * цвет по порогам HP: 100..50% — изумрудный, 50..20% — жёлтый, 20..0% — красный.
//
// Геометрия — сетка quizy (CurvedBarDONE.blend → /Game/HUD/SM_SaoHealthBar). Она
// заменила процедурную дугу 2026-11-17: у меша своя белая окантовка, зелёная
// заливка, «ступенька» по нижней кромке, а внутренняя полоса занимает 78°
// (0.65 * 120° = -35% длины дуги, чтобы не врезаться в тела при уменьшении).
// Меш запечён с центром дуги в (0,0,0), серединой в +X, внешним радиусом 50 см,
// высотой 10 см; компонент масштабирует сетку под BeltRadiusCm / BeltHeightCm.
//
// Заливка — не геометрия, а маска в материале (/Game/HUD/M_SaoHealthBar_Fill):
// в меш запечён UV «ArcUV», где U идёт по углу вдоль дуги (0 — якорь заливки, тот
// самый конец, что был у процедурного пояса, 1 — противоположный), а материал
// сравнивает U с параметром Fill. Поэтому урон больше НЕ перестраивает сетку: в
// тике остаётся только доворот к игроку, а цвет порогов едет параметром FillColor.
//
// ПОЧЕМУ БАЗА — UProceduralMeshComponent, хотя своей геометрии у пояса больше нет.
// В карте L_XRTemplate пояс мишени сохранён как объект класса
// USaoHealthBeltComponent; при смене БАЗОВОГО класса (UProceduralMeshComponent →
// UStaticMeshComponent) сохранённый объект перестаёт читаться («Serial size
// mismatch» в LinkerLoad) и редактор падает на загрузке карты. Поэтому база
// оставлена прежней — она теперь пустая (секции процедурной сетки чистятся в
// OnRegister), а видимую геометрию несёт дочерний UStaticMeshComponent BeltVisual.
// Убрать процедурную базу можно будет только после пересоздания мишени в карте.

#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"

#include "SaoHealthBeltComponent.generated.h"

class UHealthComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS(ClassGroup = (Sao), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoHealthBeltComponent : public UProceduralMeshComponent
{
	GENERATED_BODY()

public:
	USaoHealthBeltComponent(const FObjectInitializer& ObjectInitializer);

	virtual void OnRegister() override;
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** Подписаться на компонент здоровья (повторный вызов перепривязывает делегаты). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Health Belt")
	void BindHealthComponent(UHealthComponent* InHealthComponent);

	/** Обновить сетку, масштаб и параметры материала после изменения настроек. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Health Belt")
	void RefreshBeltVisual();

	/** Доля HP 0..1: какая часть дуги залита цветом порога. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Health Belt")
	void SetHealthFraction(float NewFraction);

	/** Текущая доля HP 0..1. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Health Belt")
	float GetHealthFraction() const { return HealthFraction; }

	/** Радиус кольца пояса, см (не меньше 5). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Health Belt")
	float GetBeltRadiusCm() const;

	/** Измеренный по мешу внешний радиус дуги, см (0 — сетка не загрузилась). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Health Belt")
	float GetMeshRadiusCm() const { return MeshRadiusCm; }

	/** Измеренная по мешу высота полосы, см (0 — сетка не загрузилась). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Health Belt")
	float GetMeshHeightCm() const { return MeshHeightCm; }

	/** Цвет текущего порога HP. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Health Belt")
	FLinearColor GetTierColor() const;

	/** Длина дуги пояса на радиусе (см) — чистая математика: нужна отчётам и самотесту. */
	UFUNCTION(BlueprintCallable, Category = "Sao|Health Belt")
	static float ComputeArcLengthCm(float InRadiusCm, float InArcFraction);

	/** Yaw, при котором середина дуги повёрнута влево от «строго справа» (65° — видна вся дуга). */
	UFUNCTION(BlueprintCallable, Category = "Sao|Health Belt")
	static float ComputeBeltYawDegrees(const FVector& EntityLocation, const FVector& PlayerLocation, float YawBiasDeg = 65.0f);

	/** Цвет порога по доле HP без экземпляра компонента — для самотеста. */
	static FLinearColor GetTierColorForFraction(float Fraction);

	// ------------------------------------------------------------------ настройки
	// Числа приходят из Config/DefaultGame.ini, секция [SaoVR.Targets] (пишет
	// ASaoTargetDummy в LoadSettings), поэтому они публичные, как и раньше.

	/** Радиус кольца, см: сетка масштабируется так, чтобы её внешний радиус совпал с ним (зазор от корпуса). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt", meta = (ClampMin = "5.0"))
	float BeltRadiusCm = 42.5f;

	/** Доля кольца (78° = -35% от прежней 1/3 кольца, как и дуга меша SM_SaoHealthBar). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float ArcFraction = 0.65f / 3.0f;

	/** Высота полосы, см: сетка масштабируется по Z под неё (-35% от 8.5 см). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt", meta = (ClampMin = "0.5"))
	float BeltHeightCm = 5.525f;

	/**
	 * Доворот пояса по оси Z влево от «строго справа», градусы.
	 * Больше — дуга поворачивается вокруг противника влево (к фронту/центру),
	 * чтобы не прятаться на правой половине и быть видимой целиком (>= 70%).
	 */
	static constexpr float DefaultBeltYawBiasDeg = 65.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sao|Belt")
	float BeltYawBiasDeg = DefaultBeltYawBiasDeg;

	/** Толщина окантовки, см. У меша окантовка своя (-35%), число осталось ради отчёта. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt", meta = (ClampMin = "0.0"))
	float BorderCm = 0.82875f;

	/** Доворачивать пояс к игроку (иначе висит по локальному yaw сущности). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt")
	bool bFaceLocalPlayer = true;

	/** Предпросмотр заливки: в редакторном мире BeginPlay не зовётся, а пояс нужно
	 *  видеть на любой доле HP. В игре значение перезаписывается здоровьем владельца. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PreviewFraction = 1.0f;

	// ------------------------------------------------------------------ цвета
	/** Пустая часть полосы (параметр TrackColor): белое матовое стекло. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt")
	FLinearColor TrackColor = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);

	/** 100..50% HP. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt")
	FLinearColor HealthyColor = FLinearColor(0.02f, 0.78f, 0.24f, 1.0f);

	/** 50..20% HP. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt")
	FLinearColor WoundedColor = FLinearColor(1.0f, 0.70f, 0.02f, 1.0f);

	/** 20..0% HP. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt")
	FLinearColor CriticalColor = FLinearColor(0.8f, 0.005f, 0.002f, 1.0f);

	/** Толщина мягкого края заливки в UV (0.01 ≈ 1 см на радиусе 50 см). 0 — жёсткий край. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt", meta = (ClampMin = "0.0", ClampMax = "0.5"))
	float EdgeSoftness = 0.01f;

	/** Яркость свечения полосы (unlit-эмиссия). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt", meta = (ClampMin = "0.0", ClampMax = "8.0"))
	float Glow = 1.0f;

	/** Непрозрачность пустой части: 0.22 — полупрозрачное белое матовое стекло, 0 — пустота. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Health Belt", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TrackOpacity = 0.22f;

protected:
	// ------------------------------------------------------------------ ассеты
	/** Сетка пояса: /Game/HUD/SM_SaoHealthBar. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sao|Health Belt")
	TObjectPtr<UStaticMesh> BeltMesh = nullptr;

	/** Белая окантовка (слот SaoBarBorder): /Game/HUD/M_SaoHealthBar_Border. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sao|Health Belt")
	TObjectPtr<UMaterialInterface> BorderMaterial = nullptr;

	/** Заливка по углу (слот SaoBarFill): /Game/HUD/M_SaoHealthBar_Fill. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Sao|Health Belt")
	TObjectPtr<UMaterialInterface> FillMaterial = nullptr;

	/** Дочерний компонент, который и рисует сетку пояса (см. шапку файла). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Sao|Health Belt")
	TObjectPtr<UStaticMeshComponent> BeltVisual = nullptr;

private:
	/** Натянуть сетку и материалы на BeltVisual, посчитать масштаб из BeltRadiusCm/BeltHeightCm. */
	void ApplyBeltAssets();

	/** Передать в материал долю HP и цвет порога. */
	void ApplyHealthToMaterial();

	/** Довернуть пояс серединой дуги к игроку. */
	void UpdatePlayerFacing();

	UFUNCTION()
	void HandleHealthChanged(float NewHealth, float MaxHealth, float Delta);

	/** Здоровье владельца, на которое подписан пояс. */
	UPROPERTY(Transient)
	TObjectPtr<UHealthComponent> HealthComponent = nullptr;

	/** Динамические материалы слотов (создаются один раз). */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BorderMID = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FillMID = nullptr;

	/** Текущая доля HP 0..1. */
	float HealthFraction = 1.0f;

	/** Метрики сетки, см: считаются по bounds один раз, от них идёт масштаб. */
	float MeshRadiusCm = 0.0f;
	float MeshHeightCm = 0.0f;
};
