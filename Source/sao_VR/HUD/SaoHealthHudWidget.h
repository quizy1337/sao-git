// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SaoHealthHudWidget.generated.h"

class AActor;
class AController;
class UCanvasPanel;
class UImage;
class UTextBlock;
class UWidgetComponent;
class UHealthComponent;

/**
 * HP-полоса игрока в стиле референса: «+», ник, длинная полоса со ступенькой
 * и скосом, цвет по порогам 50% / 20%.
 *
 * Дерево строится в C++ (как у меню): ни Widget Blueprint, ни импортированных
 * текстур не требуется. Все картинки — процедурные белые маски, цвет задаётся
 * тинтом. Виджет не тикает: привязывается к делегатам UHealthComponent и
 * перерисовывается только когда реально меняется HP.
 *
 * Хостится в UWidgetComponent на камере пешки (мировой виджет — так HUD виден
 * в VR в обоих глазах), но может быть добавлен и в viewport: для этого есть
 * bCompensateWorldWidgetGamma.
 *
 * На будущее (группа / party HUD): референс компактных плашек сопартийцев
 * сохранён в Saved/Refs/sao_hud/party_hud_ref.png (пока не реализуется).
 */
UCLASS()
class SAO_VR_API USaoHealthHudWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	USaoHealthHudWidget(const FObjectInitializer& ObjectInitializer);

	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeDestruct() override;

	/** Подписаться на компонент здоровья (повторный вызов перепривязывает делегаты). */
	UFUNCTION(BlueprintCallable, Category = "HUD|Health")
	void BindHealthComponent(UHealthComponent* InHealthComponent);

	/** Ник в плашке. Пустая строка вернёт «quizy». */
	UFUNCTION(BlueprintCallable, Category = "HUD|Health")
	void SetPlayerName(const FString& InPlayerName);

	/** Уровень игрока в блоке справа-внизу («LV: N»). Меньше 1 — показываем 1. */
	UFUNCTION(BlueprintCallable, Category = "HUD|Health")
	void SetPlayerLevel(int32 InLevel);

	/** Обновить полосу вручную (обычно приходит из делегата компонента). */
	UFUNCTION(BlueprintCallable, Category = "HUD|Health")
	void SetHealth(float InCurrentHealth, float InMaxHealth);

	/** Компонент-хозяин: нужен, чтобы попросить перерисовать render target мирового виджета. */
	UFUNCTION(BlueprintCallable, Category = "HUD|Health")
	void SetHostWidgetComponent(UWidgetComponent* InHostComponent);

	// Геометрия канвы в пикселях; при масштабе 0.115 это 96.6 x 17.0 см.
	// Раскладка 1-в-1 по референсу SAO:
	//   - слева отдельная плашка с выемкой (X=28..74), в выемке белый «+»-бейдж (X=1..55);
	//   - прозрачный зазор 6 px (X=74..80);
	//   - основная панель (X=80..830, 50% альфы слева -> 0% справа) с вырезом снизу-справа;
	//   - белый ник в строку с полосой HP, сама полоса (X=194..784);
	//   - под тонким хвостом полосы — две отдельные ячейки «HP / HP» и «LV: N».
	static constexpr float CanvasWidth = 840.0f;
	static constexpr float CanvasHeight = 148.0f;
	/** Левая кромка основной панели (после левой плашки и прозрачного зазора). */
	static constexpr float PanelLeft = 80.0f;
	/** Начало полосы HP на канве. */
	static constexpr float BarX = 194.0f;
	static constexpr float BarWidth = 590.0f;
	static constexpr float BarHeight = 44.0f;
	/** Верх полосы HP на канве. */
	static constexpr float BarY = 34.0f;

protected:
	UFUNCTION()
	void HandleHealthChanged(float NewHealth, float InMaxHealth, float Delta);

	UFUNCTION()
	void HandleDeath(AActor* Killer, AController* KillerController);

private:
	void BuildTree();
	void UnbindHealthComponent();
	void UpdateBar();
	void RequestHostRedraw();

	/** sRGB-цвет из настроек -> линейный тинт UMG с учётом хозяина виджета. */
	FLinearColor ToWidgetColor(const FLinearColor& SrgbColor) const;

	/** Цвет полосы по текущему проценту. */
	FLinearColor TierColor(float Percent) const;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> RootCanvas;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasPanel> FillClip;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PlayerNameText;

	/** Числа ХП в блоке справа-внизу: «8120 / 8120». */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HealthValueText;

	/** Уровень игрока в том же блоке: «LV: 40». */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> LevelValueText;

	/** Уровень игрока. В проекте системы уровней нет — значение задаётся снаружи. */
	UPROPERTY(EditAnywhere, Category = "HUD")
	int32 PlayerLevel = 1;

	UPROPERTY(Transient)
	TObjectPtr<UImage> FillImage;

	UPROPERTY(Transient)
	TObjectPtr<UImage> FillShade;

	UPROPERTY(Transient)
	TObjectPtr<UImage> FrameImage;

	UPROPERTY(Transient)
	TObjectPtr<UImage> RimImage;

	UPROPERTY(Transient)
	TObjectPtr<UImage> TrackImage;

	UPROPERTY(Transient)
	TObjectPtr<UHealthComponent> HealthComponent;

	UPROPERTY(Transient)
	TObjectPtr<UWidgetComponent> HostWidgetComponent;

	/** Цвета заданы в sRGB — так их удобно сверять с референсом. */
	UPROPERTY(EditAnywhere, Category = "HUD|Colors")
	FLinearColor HealthyColor = FLinearColor(0.463f, 0.733f, 0.090f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "HUD|Colors")
	FLinearColor WarningColor = FLinearColor(0.890f, 0.780f, 0.180f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "HUD|Colors")
	FLinearColor CriticalColor = FLinearColor(0.860f, 0.240f, 0.220f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "HUD|Colors")
	FLinearColor TextColor = FLinearColor(0.970f, 0.980f, 0.980f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "HUD|Colors")
	FLinearColor TrackColor = FLinearColor(0.440f, 0.480f, 0.450f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "HUD|Colors")
	FLinearColor FrameColor = FLinearColor(0.180f, 0.180f, 0.170f, 0.95f);

	UPROPERTY(EditAnywhere, Category = "HUD|Colors")
	FLinearColor RimColor = FLinearColor(0.760f, 0.770f, 0.760f, 0.95f);

	/** Светло-серое полупрозрачное стекло подложки (50% альфы слева -> 0% справа). */
	UPROPERTY(EditAnywhere, Category = "HUD|Colors")
	FLinearColor GlassColor = FLinearColor(0.630f, 0.640f, 0.650f, 0.50f);

	UPROPERTY(EditAnywhere, Category = "HUD|Colors")
	FLinearColor PlusColor = FLinearColor(0.230f, 0.230f, 0.230f, 1.0f);

	/** Процент, с которого полоса снова зелёная (включительно). */
	UPROPERTY(EditAnywhere, Category = "HUD|Thresholds", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float WarningThreshold = 0.5f;

	/** Процент, с которого полоса жёлтая (включительно); ниже — красная. */
	UPROPERTY(EditAnywhere, Category = "HUD|Thresholds", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CriticalThreshold = 0.2f;

	/** Мировой виджет кодирует тинт дважды; для AddToViewport выключите. */
	UPROPERTY(EditAnywhere, Category = "HUD")
	bool bCompensateWorldWidgetGamma = true;

	bool bTreeBuilt = false;
	bool bPendingRedraw = false;

	float ShownHealth = 100.0f;
	float ShownMaxHealth = 100.0f;
};