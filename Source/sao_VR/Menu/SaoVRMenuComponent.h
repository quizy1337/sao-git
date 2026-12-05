// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HeadMountedDisplayTypes.h"
#include "InputCoreTypes.h"
#include "Engine/TimerHandle.h"
#include "Templates/SubclassOf.h"
#include "SaoVRMenuComponent.generated.h"

class AVRPlayerPawn;
class ASaoVRMenuActor;
class USaoMenuHandGestureComponent;

/**
 * VR-меню игрока: актор меню, открытие/закрытие, свайп-жест и отладочные команды.
 *
 * Вынесено из AVRPlayerPawn 1:1 (бывший God Object). Поведение не менялось:
 *  - меню ставится в точку старта свайпа (OpenMenuAt) или перед глазами (OpenMenu);
 *  - свайп только ОТКРЫВАЕТ: закрытие — когда игрок отошёл от меню на CloseDistanceCm;
 *  - жест считается по кончику указательного пальца ВИДИМОЙ кисти (PoseableMesh),
 *    hand tracking — запасной источник внутри USaoMenuHandGestureComponent.
 *
 * Компонент НЕ тикает сам: пешка зовёт TickMenu()/UpdateFingertips() из своего Tick.
 * Так порядок кадра остаётся прежним — позиция глаз отдаётся меню, а кончики пальцев
 * читаются уже ПОСЛЕ того, как кисть упёрлась в твёрдую панель (ClampHandsToMenuPanel
 * живёт у рук).
 */
UCLASS(ClassGroup=(SaoVR), meta=(BlueprintSpawnableComponent))
class SAO_VR_API USaoVRMenuComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoVRMenuComponent();

	// ------------------------------------------------------------- жизненный цикл

	/**
	 * Связать компонент с пешкой и настроить жест. Зовётся из BeginPlay пешки ПОСЛЕ
	 * Hands::Init: источники свайпа — видимые кисти (PoseableMesh), их на тот момент
	 * ещё нет. Идемпотентно: повторный вызов не навешивает вторую подписку.
	 */
	void Init(AVRPlayerPawn* InPawn);

	/**
	 * Позиция глаз для меню (бывшие строки Tick пешки 1429–1434): по ней меню считает
	 * «игрок отошёл на 0.5 м». Зовётся ДО кистей — чтобы упор пальца в панель считался
	 * по свежей позе панели.
	 */
	void TickMenu(float DeltaSeconds);

	/**
	 * Передача кончиков пальцев в меню — ПОСЛЕ того, как руки упёрлись в панель
	 * (ClampHandsToMenuPanel): нажатие должно видеть уже отодвинутый кончик.
	 * Поэтому это отдельный вызов, а не часть TickMenu: пешка держит прежний порядок.
	 */
	void UpdateFingertips();

	// ------------------------------------------------------------- запросы

	ASaoVRMenuActor* GetMenuActor() const { return MenuActor; }
	bool IsMenuVisible() const;
	USaoMenuHandGestureComponent* GetMenuGesture() const { return MenuGesture; }

	/** Включены ли клавиши отладки меню (1..5 и MenuToggleKey) — решает BindKey во вводе. */
	bool AreDebugMenuKeysEnabled() const { return bEnableDebugMenuKeys; }

	/** Клавиша открытия/закрытия меню без шлема (по умолчанию V). */
	FKey GetMenuToggleKey() const { return MenuToggleKey; }

	// ------------------------------------------------------------- ввод меню

	/** Грип зажат — взводит позу свайпа (вторая половина условия — триггер не тронут). */
	void SetGripHeld(bool bHeld);

	/** Триггер зажат — снимает позу свайпа: со сжатым триггером жест не считается. */
	void SetTriggerHeld(bool bHeld);

	// ------------------------------------------------------------- управление меню

	void ToggleMenu(const FString& TriggerName);
	void OpenMenu(const FString& TriggerName);

	/** Открыть меню в точке старта свайпа (quizy: «с места, где начал свайп»). */
	void OpenMenuAt(const FVector& SwipeStart, const FString& TriggerName);

	void CloseMenu(const FString& TriggerName);

	// ------------------------------------------------------------- демо без шлема

	/**
	 * Демо-цикл меню для записи видео без шлема: меню раскрывается само, кружки по
	 * очереди «нажимаются», затем сворачивается и раскрывается заново. Перенесено
	 * дословно из BeginPlay пешки; пешка зовёт это в ветке «HMD не подключён».
	 */
	void StartFlatPreviewDemo();

	// ------------------------------------------------------------- отладка

	/** Клавиша из MenuToggleKey: открыть/закрыть меню (по умолчанию V). */
	void HandleDebugToggleKey();

	/** Клавиши 1..5: эмуляция кончика пальца на соответствующей кнопке. */
	void HandleDebugTouchKey(FKey Key);

	// Бывшие exec-функции пешки: теперь обычные методы, пешка переэкспортирует их
	// как Exec-фасад (UFUNCTION(Exec) требует UObject, а фасад остаётся у пешки).

	void SaoMenuToggle();
	void SaoMenuOpen();
	void SaoMenuClose();
	void SaoMenuGestureDebug(bool bActive);
	void SaoMenuTouch(int32 ButtonNumber);
	void SaoMenuSubTouch(int32 SubNumber);
	void SaoMenuSub3Touch(int32 Sub3Number);
	void SaoMenuSub3Action(int32 Action);
	void SaoMenuSub4Touch(int32 Sub4Number);
	void SaoMenuDialogAction(int32 Action);
	void SaoMenuMapZoom(int32 BtnIndex);
	void SaoMenuAvatarConfirm();
	void SaoMenuProgNode(int32 NodeId);
	void SaoMenuProgAction(int32 Action);
	void SaoMenuAppraisalConfirm();
	void SaoMenuDistance(float DistanceCm);
	void SaoMenuSwipeTest();
	void SaoMenuStatus();
	void SaoMenuCloseDistance(float DistanceCm);
	void SaoMenuDistanceTest();

	// ------------------------------------------------------------- настройка
	// Как было у пешки: настройки открыты, чтобы ввод мог прочитать MenuToggleKey
	// и bEnableDebugMenuKeys при биндинге клавиш.

	/** Детектор свайпа. Сабобжект этого компонента (в оригинале — сабобжект пешки). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR|Menu")
	TObjectPtr<USaoMenuHandGestureComponent> MenuGesture;

	/** Класс актора меню, спавнится при первом открытии. */
	UPROPERTY(EditDefaultsOnly, Category = "VR|Menu")
	TSubclassOf<ASaoVRMenuActor> MenuActorClass;

	/** Клавиша открытия/закрытия меню без шлема (по умолчанию V). */
	UPROPERTY(EditAnywhere, Category = "VR|Menu")
	FKey MenuToggleKey;

	/** Клавиши 1..5 эмулируют кончик пальца на соответствующей кнопке. */
	UPROPERTY(EditAnywhere, Category = "VR|Menu")
	bool bEnableDebugMenuKeys = true;

	/** Заспавненный актор меню: живёт весь уровень, в закрытом виде скрыт. */
	UPROPERTY(Transient)
	TObjectPtr<ASaoVRMenuActor> MenuActor;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Поза меню по глазам; без камеры — трансформ пешки (как было в оригинале). */
	FTransform GetMenuEyeTransform() const;

	/** Спавн актора меню при первом обращении (идемпотентно). */
	ASaoVRMenuActor* EnsureMenuActor();

	/** Колбэк свайпа из USaoMenuHandGestureComponent. */
	void HandleMenuSwipe(EControllerHand Hand, FVector SwipeStart);

	/** Свести два флага в позу свайпа: грип зажат И триггер не тронут. */
	void UpdateMenuSwipePose();

	/** Пешка-владелец (не UPROPERTY-настройка: только транзиентная ссылка). */
	UPROPERTY(Transient)
	TObjectPtr<AVRPlayerPawn> Pawn;

	/** Поза свайпа: грип зажат. */
	bool bMenuGripHeld = false;

	/** Поза свайпа: триггер зажат (ломает жест). */
	bool bMenuTriggerHeld = false;

	/** Переиспользуемый буфер кончиков для меню: не аллоцируем TArray каждый кадр. */
	TArray<FVector> MenuFingertipsBuffer;

	/** Init уже выполнился: защита от второй подписки на свайп. */
	bool bInitialized = false;

	/** Таймеры демо-цикла и отладочного теста дистанции (чистятся в EndPlay). */
	FTimerHandle DemoCycleTimer;
	TArray<FTimerHandle> DemoStepTimers;
	FTimerHandle DistanceTestTimer;
};