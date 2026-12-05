// Copyright Epic Games, Inc. All Rights Reserved.
//
// Ромб враждебности над головой/телом.
//
// Это мир-виджет (UWidgetComponent), поэтому он всегда обращён к камере игрока:
// у игрока точка отсчёта — верх капсулы (голова) + 30 см, у моба — центр капсулы
// (середина тела) + 30 см. Высота и размер настраиваются свойствами компонента.
//
// Почему мир-виджет, а не экранный: экранный виджет не знает глубины сцены и
// просвечивает сквозь стены, а в VR он ещё и "прилипает" к глазу. Мир-виджет
// стоит в пространстве, перекрывается геометрией и одинаково виден в стерео.

#pragma once

#include "CoreMinimal.h"
#include "Components/WidgetComponent.h"
#include "Hostility/HostilityTypes.h"
#include "SaoHostilityMarkerComponent.generated.h"

class USaoHostilityComponent;

UCLASS(ClassGroup = (Sao), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoHostilityMarkerComponent : public UWidgetComponent
{
	GENERATED_BODY()

public:
	USaoHostilityMarkerComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** От чего отсчитывать точку ромба. Auto: человек — над головой, моб — над серединой тела. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker")
	ESaoMarkerAnchor Anchor = ESaoMarkerAnchor::Auto;

	/** Расстояние от точки отсчёта до центра ромба, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker", meta = (ClampMin = "0.0"))
	float HeightAboveAnchorCm = 42.0f;

	/** Ширина ромба в сантиметрах (базовая, до адаптации под размер существа; +40% к прежним 18 см). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker", meta = (ClampMin = "1.0"))
	float MarkerWidthCm = 25.2f;

	/** Соотношение высоты к ширине: 1.5 — вытянутый по вертикали ромб. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker", meta = (ClampMin = "1.0"))
	float MarkerAspectRatio = 1.5f;

	/**
	 * Ромб масштабируется под размер владельца: ширина = MarkerWidthCm *
	 * (рост / ReferenceCreatureHeightCm)^AdaptiveSizeExponent.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker")
	bool bAdaptSizeToCreature = true;

	/** Рост существа, для которого действует базовая ширина ромба, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker", meta = (ClampMin = "1.0"))
	float ReferenceCreatureHeightCm = 180.0f;

	/** Показатель адаптации: 0 — размер фиксирован, 1 — пропорционален росту. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float AdaptiveSizeExponent = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker", meta = (ClampMin = "1.0"))
	float MinMarkerWidthCm = 8.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker", meta = (ClampMin = "1.0"))
	float MaxMarkerWidthCm = 120.0f;

	/** Как часто пересчитывать размер под габариты владельца, секунды. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker", meta = (ClampMin = "0.05"))
	float SizeUpdateInterval = 0.5f;

	/** Поворачивать ромб к камере локального игрока каждый кадр. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker")
	bool bFaceViewCamera = true;

	/** Прятать ромб от самого владельца (свой ромб над головой игроку не нужен). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker")
	bool bHideForLocalPlayer = true;

	/**
	 * Моб: вынести ромб из тела в сторону камеры, чтобы он не тонул в меше.
	 * Вертикальное смещение при этом остаётся ровно HeightAboveAnchorCm (30 см).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker")
	bool bKeepInFrontOfBody = true;

	/** Зазор между телом и ромбом при выносе, см. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker", meta = (ClampMin = "0.0"))
	float BodySurfaceOffsetCm = 6.0f;

	/** Предел выноса, см (чтобы ромб не улетал далеко от крупного моба). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker", meta = (ClampMin = "0.0"))
	float MaxBodySurfaceOffsetCm = 120.0f;

	/** Сменить цвет ромба (обычно это делает UHostilityComponent). */
	UFUNCTION(BlueprintCallable, Category = "Marker")
	void SetMarkerColor(ESaoHostilityColor NewColor);

	UFUNCTION(BlueprintPure, Category = "Marker")
	ESaoHostilityColor GetMarkerColor() const { return MarkerColor; }

	/** Мировая точка отсчёта ромба: верх головы/середина тела + 30 см. */
	UFUNCTION(BlueprintPure, Category = "Marker")
	FVector ComputeAnchorLocation() const;

	/** Итоговая точка ромба: точка отсчёта + вынос из тела к камере для мобов. */
	UFUNCTION(BlueprintPure, Category = "Marker")
	FVector ComputeMarkerWorldLocation() const;

	/** Пересчитать мировые позицию, поворот и видимость ромба. */
	void UpdateTransform();

	/** Какой режим отсчёта реально применяется (Auto разворачивается по роли владельца). */
	UFUNCTION(BlueprintPure, Category = "Marker")
	ESaoMarkerAnchor ResolveAnchorMode() const;

	/** Владелец — пешка локального игрока? */
	UFUNCTION(BlueprintPure, Category = "Marker")
	bool IsLocalPlayerOwner() const;

	/** Текущий размер ромба в мире, см: X — ширина, Y — высота. */
	UFUNCTION(BlueprintPure, Category = "Marker")
	FVector2D GetMarkerSizeCm() const { return CurrentMarkerSizeCm; }

	/** Рост владельца в см (капсула, иначе габариты актора) — база для адаптивного размера. */
	UFUNCTION(BlueprintPure, Category = "Marker")
	float GetOwnerCreatureHeightCm() const;

	/** Пересчитать масштаб ромба под габариты владельца. */
	void UpdateMarkerScale();

protected:
	USaoHostilityComponent* FindHostility() const;
	void UpdateVisibilityForViewer();

	UPROPERTY(BlueprintReadOnly, Category = "Marker", meta = (AllowPrivateAccess = "true"))
	ESaoHostilityColor MarkerColor = ESaoHostilityColor::Green;

	/** Кеш текущего размера ромба (см) для тестов/логов. */
	UPROPERTY(BlueprintReadOnly, Category = "Marker", meta = (AllowPrivateAccess = "true"))
	FVector2D CurrentMarkerSizeCm = FVector2D::ZeroVector;

	float SizeUpdateAccumulator = 0.0f;
};