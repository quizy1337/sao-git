// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "SaoVRMenuActor.generated.h"

class UWidgetComponent;
class USaoMenuWidget;
class USaoProgressionSubsystem;
class USoundBase;
class UForceFeedbackEffect;
class UHapticFeedbackEffect_Base;
class ASaoItemPreviewActor;
class UStaticMesh;

/**
 * Мировое меню VR — порт Unity-реализации из проекта sao (VRMenuController + VRMenuPokeInput).
 *
 * Поведение:
 *   - панель ставится на 1.15 м впереди головы и на 5 см ниже уровня глаз;
 *   - кружки выезжают сверху, нижний первым (см. USaoMenuWidget);
 *   - взаимодействие ТОЛЬКО сенсорное: кончик указательного пальца должен реально
 *     дойти до плоскости кружка (2.0 см), отпускание — при уходе дальше 3.0 см
 *     (гистерезис против дребезга), рабочий радиус — 85% от нарисованного;
 *   - кончики приходят ПО РУКАМ, поэтому вибрация нажатия идёт в ту руку,
 *     которой коснулись (общий список без руки остался для старых вызовов);
 *   - янтарной становится только кнопка под пальцем; звук клика на нажатие.
 */
UCLASS()
class SAO_VR_API ASaoVRMenuActor : public AActor
{
	GENERATED_BODY()

public:
	ASaoVRMenuActor();

	virtual void Tick(float DeltaSeconds) override;

	bool IsMenuVisible() const { return bMenuVisible; }
	bool IsMenuClosing() const { return bClosing; }

	/** Поставить меню перед глазами и запустить выезд (отладочный путь SaoMenuOpen). */
	void OpenMenu(const FTransform& EyeTransform, const FString& TriggerName);

	/**
	 * Поставить меню в точку, где игрок начал свайп в воздухе, и запустить выезд.
	 * Панель разворачивается к глазам; дистанция ограничена Min/MaxSwipeOpenDistanceCm.
	 */
	void OpenMenuAt(const FVector& SwipeStart, const FTransform& EyeTransform, const FString& TriggerName);

	/** Пешка каждый кадр сообщает, где сейчас глаза: по этому считается «отошёл на 0.5 м». */
	void SetPlayerEyeLocation(const FVector& EyeLocation);

	/** Расстояние глаза→меню в момент открытия, см (для логов и SaoMenuStatus). */
	float GetOpenEyeDistanceCm() const { return OpenEyeDistanceCm; }

	/** Свернуть меню (короткий фейд, как в Unity-версии). */
	void CloseMenu(const FString& TriggerName);

	/** Отладочное нажатие пальцем по кнопке 1..5 (тот же визуальный путь, что и настоящий тач). */
	void DebugTouchButton(int32 ButtonIndex);

	/** Отладочное нажатие по полоске подменю 1..3 (если подменю открыто). */
	void DebugTouchSubItem(int32 SubIndex);

	/** Отладка: нажать строку подменю 3-го уровня 1..8. */
	void DebugTouchSub3Item(int32 Sub3Index);

	/** Отладка: нажать кнопку действия на выбранной строке 3-го уровня (0 = Play/вызвать, 1 = Preview/предпросмотр, 2 = Delete/удалить). */
	void DebugTouchSub3Action(int32 Action);

	/** Отладка: нажать строку подменю 4-го уровня 1..6. */
	void DebugTouchSub4Item(int32 Sub4Index);

	/** Отладка: нажать кнопку модального диалога (0 = O/Confirm, 1 = X/Cancel). */
	void DebugTouchDialogAction(int32 Action);

	/** Отладка: нажать кнопку на левой карточке карты (0=ZoomIn, 1=Reset, 2=ZoomOut). */
	void DebugTouchMapButton(int32 MapBtnIndex);

	/** Отладка: нажать кнопку подтверждения в окне аватара (открыть меню прокачки). */
	void DebugTouchAvatarConfirm();

	/** Отладка: выбрать узел графа прокачки 0..8. */
	void DebugTouchProgNode(int32 NodeId);

	/** Отладка: 0 — закрыть меню прокачки (кнопка X), 1 — Upgrade STR (узел 2), 2 — Upgrade AGI (узел 4). */
	void DebugTouchProgAction(int32 Action);

	/** Отладка: подтвердить окно Appraisal (синяя кнопка) и вернуться к инвентарю. */
	void DebugTouchAppraisalConfirm();

	/** Отладочное наведение пальца на кнопку 1..5 (янтарь без звука и вибрации). */
	void DebugHoverButton(int32 ButtonIndex);

	/** Убрать палец с меню (снять подсветку наведения). */
	void ClearDebugHover();

	/**
	 * Старый путь: кончики без указания руки. Пешка его больше не использует —
	 * оставлен для отладки и обратной совместимости: такие кончики считаются
	 * рукой HapticHand (раньше вибрация тоже всегда шла туда).
	 */
	void SetFingertips(const TArray<FVector>& InTips);

	/**
	 * Кончики ОДНОЙ руки (мировые позиции), обновляются пешкой каждый кадр.
	 * Рука нужна, чтобы нажатие вибрировало в ту же руку, которой коснулись:
	 * раньше список был общий, и левая рука жала «в пустоту» (вибрация в правую).
	 */
	void SetFingertipsForHand(EControllerHand Hand, const TArray<FVector>& InTips);

	/**
	 * Панель твёрдая: если мировая точка пальца оказалась за плоскостью в области
	 * рельса, вернуть, на сколько сантиметров её отодвинуть от панели (0 — упора нет).
	 * Пешка сдвигает на эту величину видимую кисть, поэтому палец не проходит сквозь кнопки.
	 */
	float GetPanelWallPushCm(const FVector& PointWorld) const;

	/**
	 * Насколько кончик пальца останавливается перед плоскостью панели, см.
	 *
	 * Стена меряется по КОСТИ index_03, а видимая подушечка выступает за неё
	 * примерно на 0.7–1.0 см. Было 0.4 — то есть стена меньше самой подушечки,
	 * и палец визуально проваливался сквозь кружок. 1.5 см = кость плюс подушечка:
	 * рука упирается тогда, когда палец реально лежит на кнопке.
	 * Пороги нажатия/отпускания подняты синхронно (см. ниже) — иначе палец
	 * упирается в стену раньше, чем срабатывает PressDistanceCm, и нажатия
	 * перестают регистрироваться вовсе.
	 */
	UPROPERTY(EditAnywhere, Category = "Menu")
	float PanelWallCm = 1.5f;

	/** Дистанция появления меню от головы, см (Unity: 1.15 м). Отладка SaoMenuOpen. */
	UPROPERTY(EditAnywhere, Category = "Menu")
	float OpenDistanceCm = 115.0f;

	/**
	 * Закрывать, когда игрок отошёл от меню на столько см (quizy: полметра).
	 * Свайп меню НЕ закрывает — только это правило.
	 */
	UPROPERTY(EditAnywhere, Category = "Menu")
	float CloseDistanceCm = 50.0f;

	/** Панель не ставим ближе этого к глазам, см (страховка от свайпа у самого лица). */
	UPROPERTY(EditAnywhere, Category = "Menu")
	float MinSwipeOpenDistanceCm = 55.0f;

	/** Панель не ставим дальше этого от глаз, см. */
	UPROPERTY(EditAnywhere, Category = "Menu")
	float MaxSwipeOpenDistanceCm = 140.0f;

	/** Отладка: прибавить к расстоянию до игрока N см (проверка закрытия «отошёл»). */
	float DebugExtraDistanceCm = 0.0f;

	/** Смещение по вертикали от уровня глаз, см (Unity: -5 см). */
	UPROPERTY(EditAnywhere, Category = "Menu")
	float EyeOffsetCm = -5.0f;

	/**
	 * Порог касания плоскости кружка, см (Unity: 1.2).
	 * Поднят до 2.0 вместе со стеной панели (PanelWallCm = 1.5): без запаса
	 * в 0.5 см кончик, остановленный стеной, никогда не дошёл бы до порога.
	 */
	UPROPERTY(EditAnywhere, Category = "Menu")
	float PressDistanceCm = 2.0f;

	/** Порог отпускания, см (Unity: 2.2). Держим гистерезис 1 см к PressDistanceCm. */
	UPROPERTY(EditAnywhere, Category = "Menu")
	float ReleaseDistanceCm = 3.0f;

	/** Рабочий радиус кружка как доля нарисованного (Unity: 0.85). */
	UPROPERTY(EditAnywhere, Category = "Menu")
	float RadiusFactor = 0.85f;

	/**
	 * Наведение пальца: на каком расстоянии до плоскости панели кнопка уже горит
	 * янтарём (quizy: 4 см). Это «рядом», но ещё не нажатие (PressDistanceCm = 2).
	 */
	UPROPERTY(EditAnywhere, Category = "Menu")
	float HoverDistanceCm = 4.0f;

	/** Микровибрация нажатия: амплитуда 0..1 и длительность в секундах (Unity: 0.25 / 0.04). */
	UPROPERTY(EditAnywhere, Category = "Menu")
	float HapticAmplitude = 0.45f;

	UPROPERTY(EditAnywhere, Category = "Menu")
	float HapticDuration = 0.035f;

	/**
	 * Резервная рука для вибрации. Нужна только там, где рука неизвестна:
	 * старый SetFingertips и отладочный SaoMenuTouch. Настоящее нажатие
	 * вибрирует в ту руку, которой коснулись (см. UpdatePoke).
	 */
	UPROPERTY(EditAnywhere, Category = "Menu")
	EControllerHand HapticHand = EControllerHand::Right;

	/**
	 * Масштаб виджета: 1 единица канвы = столько см.
	 * Канва 760x780 при 0.1 даёт ровно 76x78 см — как холст Unity-билдера (0.001 м на юнит).
	 * По просьбе quizy меню уменьшено в 1.5 раза (0.1 / 1.5 = 0.0666667), затем ещё на 10 %
	 * (0.0666667 * 0.9 = 0.06) — это дефолт; размер будет настраиваться из меню настроек.
	 */
	UPROPERTY(EditAnywhere, Category = "Menu")
	float WidgetScale = 0.06f;

	/** Временная отладка: рисовать сферы в рассчитанных центрах кнопок (exec SaoMenuDebugGeo). */
	UFUNCTION(Exec)
	void SaoMenuDebugGeo();

	bool bDebugGeo = false;

private:
	void DrawDebugGeometry() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void PlaySoundIfAny(USoundBase* Sound, float Volume = 1.0f);
	USoundBase* LoadSound(const TCHAR* Path);
	void UpdatePoke(float DeltaSeconds);

	/** Hand — рука, которой коснулись: в неё же уходит вибрация. Для INDEX_NONE не важна. */
	void SetPressedIndex(int32 NewIndex, EControllerHand Hand = EControllerHand::Right);
	void RefreshHighlight();
	void PlayPressHaptic(EControllerHand Hand);
	void BuildHapticEffect();

	/** Общая часть открытия: поставить панель, включить виджет, записать дистанцию до глаз. */
	void ApplyOpen(const FVector& MenuLocation, const FVector& EyeLocation, const FString& TriggerName);

	/** Закрыть, если игрок отошёл от меню на CloseDistanceCm (в горизонтали). */
	void UpdateDistanceClose();

	/** Пиксели канвы -> локальные координаты актора (масштаб актора = WidgetScale). */
	FVector CanvasToLocal(float CanvasX, float CanvasY) const;

	FVector GetButtonWorldCenter(int32 Index) const;
	bool EvaluateSlotHit(int32 SlotIndex, const FVector& TipWorld, const FVector& Normal,
		const FTransform& Panel, float Scale, float RadiusCm, float& OutPlaneDist, float& OutScore,
		float MaxPlaneDist = -1.0f) const;
	float DistanceToSlot(int32 SlotIndex, const FVector& TipWorld, const FTransform& Panel, float Scale) const;

	UPROPERTY() TObjectPtr<UWidgetComponent> WidgetComponent = nullptr;
	UPROPERTY() TObjectPtr<USaoMenuWidget> MenuWidget = nullptr;
	UPROPERTY() TObjectPtr<USoundBase> OpenSound = nullptr;
	UPROPERTY() TObjectPtr<USoundBase> ClickSound = nullptr;
	UPROPERTY() TObjectPtr<UHapticFeedbackEffect_Base> HapticEffect = nullptr;

	/** Старый путь: кончики без руки (SetFingertips), считаются рукой HapticHand. */
	TArray<FVector> Fingertips;

	/** Кончики левой кисти (SetFingertipsForHand), обновляются пешкой каждый кадр. */
	TArray<FVector> LeftHandTips;

	/** Кончики правой кисти (SetFingertipsForHand). */
	TArray<FVector> RightHandTips;

	bool bMenuVisible = false;
	bool bClosing = false;
	float MenuTime = 0.0f;
	float CloseTime = 0.0f;
	int32 PressedIndex = INDEX_NONE;

	/** Последняя нажатая кнопка: янтарь горит на ней, пока не нажмут другую (quizy). */
	int32 HighlightIndex = INDEX_NONE;
	/** Последняя нажатая полоска подменю (0..2), сбрасывается при смене кнопки или открытии. */
	int32 SubHighlightIndex = INDEX_NONE;

public:
	/** Палец рядом с кружком (4 см): 0..4, INDEX_NONE — рядом ничего нет (для логов и тестов). */
	int32 GetHoverIndex() const { return HoverIndex; }
	/** Палец рядом со строкой подменю (4 см): 0..2, INDEX_NONE — нет. */
	int32 GetSubHoverIndex() const { return SubHoverIndex; }
	/** Общий слот наведения (для проверки 3/4 уровня, карты, диалога). */
	int32 GetHoverSlot() const { return HoverSlot; }

private:

	/** Палец рядом с кружком рельса (4 см) — янтарь без нажатия. */
	int32 HoverIndex = INDEX_NONE;

	/** Палец рядом со строкой подменю (4 см) — янтарь без нажатия. */
	int32 SubHoverIndex = INDEX_NONE;

	/** Общий последний слот наведения (для 4 см подсветки на всех уровнях). */
	int32 HoverSlot = INDEX_NONE;

	struct FSaoMenuItemEntry
	{
		bool bFromInventory = false;
		FGuid InventoryId;
		bool bIsWeapon = false;
		FString PresetKey;
		FString Label;
	};

	void PlayMenuWav(const FString& AbsPath, float BaseVolume = 0.7f);
	void ApplyHoverSlotToWidget(int32 NewHoverSlot);
	void EnsureInventoryBound();
	void HandleInventoryChanged();
	void RebuildSub3Menu();
	void RebuildSub4Menu();
	void UpdateMapPlayerPose();
	void EquipSwordPreset(const FString& PresetName, bool bSummonWithNiagara = false);
	void ExecuteSub3ItemAction(int32 ActionIndex, EControllerHand Hand);
	void OpenAppraisal(const FSaoMenuItemEntry& Entry);
	void CloseAppraisal(bool bConfirmed);
	void UpgradeProgressionNode(int32 NodeId, EControllerHand Hand);
	bool ResolveItemPreviewMesh(const FSaoMenuItemEntry& Entry, UStaticMesh*& OutMesh, float& OutDamage) const;
	bool IsItemActionListActive() const { return HighlightIndex == 0 && (SubHighlightIndex == 0 || SubHighlightIndex == 1); }
	void ApplyGraphicSettingToggle(int32 OptionRow);
	void ApplySoundSettingCycle(int32 OptionRow);
	void ShowNotImplementedAlert(const FString& CustomMsg = TEXT(""));
	int32 GetActiveSub3Count() const;
	int32 GetActiveSub4Count() const;

	FString ErrorSoundPath;
	FString ItemSpawnSoundPath;
	FString DialogOpenSoundPath;
	FString DialogConfirmSoundPath;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> LastDynamicWave = nullptr;

	TArray<FSaoMenuItemEntry> Sub3Entries;
	TSet<FString> DeletedMenuPresets;
	int32 Sub3HighlightIndex = INDEX_NONE;
	int32 Sub3ActionRow = INDEX_NONE;
	int32 Sub4HighlightIndex = INDEX_NONE;
	bool bInventoryDelegateBound = false;
	bool bSub3Open = false;
	bool bSub4Open = false;
	bool bInParty = false;
	bool bMapShowQuests = false;
	float MapZoom = 1.0f;
	int32 PotionCount = 5;

	bool bOptHudEnabled = true;
	bool bOptRealtimeShadows = true;
	bool bOptPostProcessing = true;
	bool bOptHighFoliage = true;
	bool bOptFarTrees = true;
	bool bOptHighShadows = true;
	float SfxVolumeScale = 1.0f;
	float ItemVolumeScale = 1.0f;
	float MusicVolumeScale = 1.0f;
	float AmbienceVolumeScale = 1.0f;
	/** Открыт ли диалог подтверждения выхода (Logout). */
	bool bConfirmDialogOpen = false;

	/** Открыто ли отдельное окно Appraisal (главное меню скрыто). */
	bool bAppraisalOpen = false;
	UPROPERTY(Transient)
	TObjectPtr<ASaoItemPreviewActor> ItemPreviewActor = nullptr;

	/** Открыто ли меню прокачки (рельс, подменю и окно аватара при этом скрыты). */
	bool bProgressionOpen = false;

	/** Выбранный узел графа прокачки (0 — ядро, 1..8 — ветки). */
	int32 ProgSelectedNode = INDEX_NONE;

	/** Подтянуть модель прокачки из подсистемы и передать её виджету. */
	void RefreshProgression();

	/** Подсистема прогрессии текущего GameInstance (может быть nullptr). */
	USaoProgressionSubsystem* GetProgression() const;

	/** Обновить имя игрока в окне аватара из HUD-компонента пешки. */
	void RefreshAvatarIdentity();
	FTimerHandle ReleaseTimer;

	/** Расстояние глаза→меню в момент открытия, см (горизонтальное). */
	float OpenEyeDistanceCm = 0.0f;

	/** Последняя известная позиция глаз от пешки (для закрытия «отошёл»). */
	FVector LastEyeLocation = FVector::ZeroVector;
	bool bHasEyeLocation = false;
};