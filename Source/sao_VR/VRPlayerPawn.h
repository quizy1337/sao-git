// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "GameFramework/Character.h"
#include "InputCoreTypes.h"
#include "Effects/SaoPostProcessComponent.h"
#include "VRPlayerPawn.generated.h"

class UCameraComponent;
class UAudioComponent;
class UMotionControllerComponent;
class UInputComponent;
class UHealthComponent;
class UAbilitySystemComponent;
class USaoSkillComponent;
class USaoMotionSlotComponent;
class USaoWindEffectComponent;
class USaoPostProcessComponent;
class USaoVRInputComponent;
class USaoVRHandsComponent;
class USaoInventoryComponent;
class USaoVRMenuComponent;
class USaoHealthHudComponent;
class USaoKillResultComponent;
class USaoPlayerDeathComponent;
class USaoSkyDomeComponent;
class USaoVRPoseComponent;
class USaoAvatarComponent;
class ASaoMirrorActor;
struct FDamageEvent;
struct FSaoProgressionBonuses;

/**
 * PCVR-игрок (Quest 2/3 через Link/Air Link, OpenXR).
 *
 * Пешка — это ТОЛЬКО риг и оркестрация:
 *   - VROrigin на полу, камера bLockToHmd, два MotionController-компонента;
 *   - покадровая сборка: локомоция -> кисти -> меню -> HUD -> ветер;
 *   - exec-фасад для консоли (все команды остались с прежними именами).
 *
 * Всё остальное разнесено по компонентам, у каждого своя ответственность:
 *   USaoVRInputComponent      — runtime-IMC/IA, стики, грип/триггер, поза кистей;
 *   USaoVRHandsComponent      — кисти шаблона, поза AnimBP, упор в панель меню;
 *   USaoVRMenuComponent       — актор меню, открытие/закрытие, свайп-жест;
 *   USaoHealthHudComponent    — плашка здоровья и её «плавание» за шлемом;
 *   USaoPlayerDeathComponent  — осколки, глушение ввода, возврат после оживления;
 *   USaoSkyDomeComponent      — unlit-купол неба вокруг игрока.
 *   USaoPostProcessComponent  — cel shading, outline, bloom для аниме-стиля.
 *
 * IMC/IA создаются в рантайме (NewObject), поэтому ассетов ввода в проекте нет.
 */
UCLASS()
class SAO_VR_API AVRPlayerPawn : public ACharacter, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	AVRPlayerPawn();

	virtual void Tick(float DeltaSeconds) override;

	// ------------------------------------------------------------------ риг
	/** Корень VR: стоит на полу, к нему крепятся камера и контроллеры. */
	USceneComponent* GetVROrigin() const { return VROrigin; }

	/** Камера, которую ведёт HMD. */
	UCameraComponent* GetVRCamera() const { return VRCamera; }

	UMotionControllerComponent* GetLeftController() const { return LeftController; }
	UMotionControllerComponent* GetRightController() const { return RightController; }

	/** Мировой трансформ глаз: камера, а если её нет — сама пешка. */
	FTransform GetVREyeTransform() const;

	// ------------------------------------------------------------- компоненты
	USaoVRInputComponent* GetVRInput() const { return VRInput; }
	USaoVRHandsComponent* GetHands() const { return HandsComponent; }
	USaoVRMenuComponent* GetMenu() const { return MenuComponent; }

	/** Бекенд инвентаря: данные и события для подменю, без собственной отрисовки. */
	UFUNCTION(BlueprintPure, Category="Sao|Inventory")
	USaoInventoryComponent* GetInventory() const { return InventoryComponent; }
	USaoHealthHudComponent* GetHud() const { return HudComponent; }
	USaoKillResultComponent* GetKillResult() const { return KillResultComponent; }
	USaoPlayerDeathComponent* GetDeath() const { return DeathComponent; }
	USaoSkyDomeComponent* GetSkyDome() const { return SkyDomeComponent; }

	/** Скиллы: настройки из [SaoVR.Skills], оружие в правой руке, выдача способностей. */
	USaoSkillComponent* GetSkillComponent() const { return SkillComponent; }

	/** Сенсор motion-слотов: в каком боксе вокруг игрока находится оружие. */
	USaoMotionSlotComponent* GetMotionSlots() const { return MotionSlots; }

	/** Ветер в лицо: компонент на VRCamera (интенсивность ведёт Tick пешки). */
	USaoWindEffectComponent* GetWindEffect() const { return WindEffect; }

	/** Пост-процесс для аниме-стиля (cel shading + outline). */
	USaoPostProcessComponent* GetPostProcess() const { return PostProcessComponent; }

	/** Сетевая поза рига: компонент есть всегда, снимает данные только при Sao.Net.PoseSend=1. */
	USaoVRPoseComponent* GetPoseComponent() const { return PoseComponent; }

	/** Модульный аватар (Mutable): тело, голова, одежда. */
	USaoAvatarComponent* GetAvatar() const { return AvatarComponent; }

	/** Debug/QA: состояние аватара — CO, инстанс, сгенерированный меш, внешность. */
	UFUNCTION(Exec)
	void SaoAvatarStatus();

	/** Debug/QA: состояние зеркала — близость, меню, материал, рендер-таргет. */
	UFUNCTION(Exec)
	void SaoMirrorStatus();

	/** Поставить зеркало перед спавном игрока (идемпотентно). */
	UFUNCTION(Exec)
	void SaoMirrorSpawn();

	/** Компонент здоровья игрока (создаётся в конструкторе пешки). */
	UFUNCTION(BlueprintPure, Category = "Health")
	UHealthComponent* GetHealthComponent() const { return HealthComponent; }

	/** ASC пешки: он же владелец способностей скиллов. */
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	/** Игрок в презентации смерти (осколки + блокировка ввода) — для SaoEffects.Status. */
	bool IsPlayerDead() const;

	// ------------------------------------------------------------ skills (GAS)
	UFUNCTION(Exec)
	void SaoSkillsStatus();

	UFUNCTION(Exec)
	void SaoSkillsReload();

	UFUNCTION(Exec)
	void SaoSkillsSelfTest();

	// -------------------------------------------------------------------- menu
	/** Opens the menu if it is hidden, closes it otherwise. */
	void ToggleMenu(const FString& TriggerName);
	void OpenMenu(const FString& TriggerName);

	/** Открыть меню в точке старта свайпа (quizy: «с места, где начал свайп»). */
	void OpenMenuAt(const FVector& SwipeStart, const FString& TriggerName);

	void CloseMenu(const FString& TriggerName);

	/** Opens/closes the menu (default: V). Used for recording without a headset. */
	UFUNCTION(Exec)
	void SaoMenuToggle();

	UFUNCTION(Exec)
	void SaoMenuOpen();

	UFUNCTION(Exec)
	void SaoMenuClose();

	/**
	 * Тестовый хук: включить/выключить позу «грип зажат» для свайп-жеста без
	 * реального грипа (PlaytestRig не доставляет OculusTouch_*_Grip_Axis в
	 * Enhanced Input, и pose=off не даёт проверить сам свайп).
	 */
	UFUNCTION(Exec)
	void SaoMenuGestureDebug(bool bActive);

	/** Emulates a fingertip on button 1..5 (same contact path as real touch). */
	UFUNCTION(Exec)
	void SaoMenuTouch(int32 ButtonNumber);

	UFUNCTION(Exec)
	void SaoMenuSubTouch(int32 SubNumber);

	UFUNCTION(Exec)
	void SaoMenuSub3Touch(int32 Sub3Number);

	UFUNCTION(Exec)
	void SaoMenuSub3Action(int32 Action);

	UFUNCTION(Exec)
	void SaoMenuSub4Touch(int32 Sub4Number);

	UFUNCTION(Exec)
	void SaoMenuDialogAction(int32 Action);

	UFUNCTION(Exec)
	void SaoMenuMapZoom(int32 BtnIndex);

	/** Debug/QA: нажать SKILL TREE в окне аватара (открыть меню прокачки). */
	UFUNCTION(Exec)
	void SaoMenuAvatarConfirm();

	/** Debug/QA: выбрать узел графа прокачки 0..8. */
	UFUNCTION(Exec)
	void SaoMenuProgNode(int32 NodeId = 1);

	/** Debug/QA: 0 — закрыть меню прокачки (X), 1 — Upgrade STR, 2 — Upgrade AGI. */
	UFUNCTION(Exec)
	void SaoMenuProgAction(int32 Action = 1);

	/** Debug/QA: подтвердить окно Appraisal и вернуться к инвентарю. */
	UFUNCTION(Exec)
	void SaoMenuAppraisalConfirm();

	/** Moves the menu distance in front of the eye (cm), e.g. 55 for arm's reach. */
	UFUNCTION(Exec)
	void SaoMenuDistance(float DistanceCm);

	/**
	 * Проверка свайпа меню без шлема: прогоняет синтетический свайп вниз 25 см
	 * через настоящий детектор (два кадра) и пишет PASS/FAIL в лог. Меню при этом
	 * открывается тем же путём, что и настоящим жестом — в точке старта свайпа.
	 */
	UFUNCTION(Exec)
	void SaoMenuSwipeTest();

	/** Отладка меню: видимость, поза свайпа, источник, дистанция и позиции пальцев. */
	UFUNCTION(Exec)
	void SaoMenuStatus();

	/** Debug/QA: состав инвентаря, последний результат укладки — для лога и подменю. */
	UFUNCTION(Exec)
	void SaoInventoryStatus();

	/** Debug/QA: полный цикл «предмет в руке -> меню -> инвентарь» с проверкой эффекта. */
	UFUNCTION(Exec)
	void SaoInventorySelfTest();

	/** Debug/QA: вернуть первый предмет из инвентаря перед открытым меню. */
	UFUNCTION(Exec)
	void SaoInventoryRetrieve();

	/** Порог закрытия «игрок отошёл»: SaoMenuCloseDistance <см> (по умолчанию 50). */
	UFUNCTION(Exec)
	void SaoMenuCloseDistance(float DistanceCm);

	/** Отладка: имитировать отход на 60 см и проверить, что меню закрылось. */
	UFUNCTION(Exec)
	void SaoMenuDistanceTest();

	// ------------------------------------------------------------ прогрессия
	/** Применить накопленные бонусы графа прокачки к здоровью, скорости, скиллам и HUD. */
	void ApplyProgressionBonuses(const FSaoProgressionBonuses& Bonuses, int32 NewLevel);

	UFUNCTION(Exec)
	void SaoProgStatus();

	UFUNCTION(Exec)
	void SaoProgGrantSP(int32 Amount = 1);

	UFUNCTION(Exec)
	void SaoProgUpgrade(int32 NodeId);

	UFUNCTION(Exec)
	void SaoProgReset();

	// ---------------------------------------------------------------- health
	/**
	 * Штатный путь урона UE: UGameplayStatics::ApplyDamage -> AActor::TakeDamage.
	 * Реальный урон после Super::TakeDamage уходит в UHealthComponent.
	 */
	virtual float TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent,
		AController* EventInstigator, AActor* DamageCauser) override;

	/** Debug/QA: HP в процентах (0..100). */
	UFUNCTION(Exec)
	void SaoHpSet(float Percent);

	UFUNCTION(Exec)
	void SaoHpDamage(float Amount);

	UFUNCTION(Exec)
	void SaoHpHeal(float Amount);

	/** Debug/QA: показать HUD, если он ещё не создан (например, после Live Coding). */
	UFUNCTION(Exec)
	void SaoHudShow();

	/** Debug/QA: «плавание» HUD на ходу — SaoHudFloat 0 (жёстко по глазам) | 1 (плавно). */
	UFUNCTION(Exec)
	void SaoHudFloat(int32 bEnable);

	/** Debug/QA: состояние HUD в лог — видимость, материал, отставание от шлема. */
	UFUNCTION(Exec)
	void SaoHudStatus();

	/** Debug/QA: показать карточку «Result» (Exp / Col / Items) перед глазами игрока. */
	UFUNCTION(Exec)
	void SaoKillResultTest(int32 Exp = 352, int32 Col = 180, int32 Items = 1);

	/** Debug/QA: скрыть карточку «Result». */
	UFUNCTION(Exec)
	void SaoKillResultHide();

	/** Debug/QA: состояние карточки «Result» в лог. */
	UFUNCTION(Exec)
	void SaoKillResultStatus();

	// ----------------------------------------------------------- руки (фасад)
	/** Подгонка кистей без пересборки: SaoHandsPose <pitch> <yaw> <roll> (обе руки). */
	UFUNCTION(Exec)
	void SaoHandsPose(float Pitch, float Yaw, float Roll);

	/** Подгонка только левой кисти: SaoHandsPoseLeft <pitch> <yaw> <roll>. */
	UFUNCTION(Exec)
	void SaoHandsPoseLeft(float Pitch, float Yaw, float Roll);

	/** Подгонка только правой кисти: SaoHandsPoseRight <pitch> <yaw> <roll>. */
	UFUNCTION(Exec)
	void SaoHandsPoseRight(float Pitch, float Yaw, float Roll);

	/**
	 * Проверка анимации кистей без шлема: SaoHandsCurl <grip 0..1> <trigger 0..1>.
	 * Grip — средний/безымянный/мизинец (PoseAlphaPoint), trigger — указательный
	 * (PoseAlphaIndexCurl). Кулак шаблона (PoseAlphaGrasp) не используется.
	 */
	UFUNCTION(Exec)
	void SaoHandsCurl(float Grip, float Trigger);

	/** Отладочный лог: какие переменные ABP кистей видны и что в них сейчас. */
	UFUNCTION(Exec)
	void SaoHandsStatus();

	/**
	 * Самопроверка анимации кистей без шлема: ставит кулак/сгиб указательного,
	 * заставляет AnimBP пересчитаться и сравнивает позиции костей до/после.
	 */
	UFUNCTION(Exec)
	void SaoHandsSelfTest();

	/** Прыжок: кнопка A правого контроллера (и Space — тот же путь для PIE без шлема). */
	void HandleJumpKey();

	/**
	 * Глушит/включает ввод игрока (смерть). При выключении заодно обнуляет
	 * накопленное состояние: оси стиков и флаги грипа/триггера, иначе после
	 * оживления пешка «едет сама» (Enhanced Input не пришлёт Completed).
	 */
	void SetPlayerInputEnabled(bool bEnabled);

	/** Инициализация «своего» вида (купол, пост, оружие) — только для локального игрока или standalone. */
	bool IsLocalViewerPawn() const;

protected:
	virtual void BeginPlay() override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void NotifyControllerChanged() override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	/** Корень VR: на полу под капсулой (поза HMD отсчитывается от пола). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
	TObjectPtr<USceneComponent> VROrigin;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
	TObjectPtr<UCameraComponent> VRCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
	TObjectPtr<UMotionControllerComponent> LeftController;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR")
	TObjectPtr<UMotionControllerComponent> RightController;

	// ------------------------------------------------------------ подсистемы
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR|Input")
	TObjectPtr<USaoVRInputComponent> VRInput;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR|Hands")
	TObjectPtr<USaoVRHandsComponent> HandsComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR|Menu")
	TObjectPtr<USaoVRMenuComponent> MenuComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="VR|Inventory")
	TObjectPtr<USaoInventoryComponent> InventoryComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HUD")
	TObjectPtr<USaoHealthHudComponent> HudComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HUD")
	TObjectPtr<USaoKillResultComponent> KillResultComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR|Effects")
	TObjectPtr<USaoPlayerDeathComponent> DeathComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR|Effects")
	TObjectPtr<USaoSkyDomeComponent> SkyDomeComponent;

	// ------------------------------------------------------------ skills (GAS)
	/** AbilitySystemComponent пешки — владелец способностей скиллов. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skills")
	TObjectPtr<UAbilitySystemComponent> AbilitySystem;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skills")
	TObjectPtr<USaoSkillComponent> SkillComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skills")
	TObjectPtr<USaoMotionSlotComponent> MotionSlots;

	/** Инициализация ASC/скиллов выполняется один раз (BeginPlay, PossessedBy или NotifyControllerChanged). */
	bool bSkillsInitialized = false;

	/** Инициализировать ASC и систему скиллов (идемпотентно). */
	void InitializeSkills();

	/**
	 * Инициализировать скиллы, если это ещё не сделано: BeginPlay может отработать
	 * раньше possession, поэтому «свой» пешке оружие выдаётся и из хуков контроллера.
	 */
	void EnsureSkillsInitialized();

	/** Одноразовая сборка «своего» вида (кисти, меню, купол, пост-процесс, ветер). */
	bool bLocalViewInitialized = false;

	/**
	 * Собрать «свой» вид, если это ещё не сделано. Вызывается из BeginPlay и из
	 * хуков контроллера: на клиенте BeginPlay может прийти до possession, и тогда
	 * без повторного захода игрок остался бы без кистей, купола и пост-процесса.
	 */
	void EnsureLocalViewInitialized();

	// ---------------------------------------------------------- health / effects
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Health")
	TObjectPtr<UHealthComponent> HealthComponent;

	/**
	 * Ветер в лицо при ходьбе/выпаде. Висит на VRCamera, поэтому локальные оси
	 * компонента — это оси взгляда; создан в конструкторе, чтобы быть
	 * зарегистрированным (и видимым) с первого кадра.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR|Effects")
	TObjectPtr<USaoWindEffectComponent> WindEffect;

	/**
	 * Пост-процесс для аниме-стиля (cel shading + outline + bloom).
	 * Создаётся в конструкторе, инициализируется в BeginPlay.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VR|Effects")
	TObjectPtr<USaoPostProcessComponent> PostProcessComponent;

	// ------------------------------------------------------------------- сеть
	/**
	 * Сетевая поза рига: голова и обе кисти. Компонент создаётся в конструкторе
	 * (попадает в CDO, править ассеты пешки не нужно), но фича выключена по
	 * умолчанию: CaptureFromRig зовётся только при Sao.Net.PoseSend=1.
	 * Репликация пешки при этом НЕ включается (bReplicates остаётся false) —
	 * это отдельный, отдельно проверяемый шаг.
	 */
	UPROPERTY(VisibleAnywhere, Category = "Sao|Net")
	TObjectPtr<USaoVRPoseComponent> PoseComponent;

	/** Модульный аватар на Mutable: тело/голова/одежда, внешность из подсистемы. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Avatar")
	TObjectPtr<USaoAvatarComponent> AvatarComponent;

	/** Зеркало кастомизации у спавна (создаётся кодом, если в уровне нет). */
	UPROPERTY(Transient)
	TObjectPtr<ASaoMirrorActor> MirrorActor;

	/** Спавн зеркала у PlayerStart, если его нет в уровне (флаг [SaoVR.Mirror]). */
	void EnsureMirrorActor();

	/** Создаёт/прицепляет ветер к VRCamera — идемпотентно (страховка на BeginPlay). */
	void EnsureWindEffect();

	/** Ветер: цель интенсивности из фактической скорости пешки (зовётся из Tick). */
	void UpdateWindEffect();

	/**
	 * Шаги: копит пройденный путь и играет шаг на каждый «шаг» (см).
	 * Только локальный игрок и только на земле; в воздухе аккумулятор молчит.
	 */
	void UpdateFootstepAudio(float DeltaSeconds);

	/**
	 * Низкое HP (<= 10%): сердцебиение и очень слабая тёмно-красная виньетка.
	 * Гаснет плавно, чтобы при лечении не было щелчка картинки и звука.
	 */
	void UpdateLowHealthFeedback(float DeltaSeconds);

	/** Снять позу рига в PoseComponent (только при Sao.Net.PoseSend=1). */
	void CapturePoseForNetwork();

	// -------------------------------------------------------------- локомоция
	/** Скорость бега, см/с (ходьбы нет — только бег). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VR|Locomotion", meta = (ClampMin = "0.0"))
	float MoveSpeed = 600.0f;

	/** Скорость плавного поворота, градусов/с при полном отклонении стика. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VR|Locomotion", meta = (ClampMin = "0.0"))
	float TurnRateDegPerSec = 90.0f;

	/** Аккумулятор диагностического лога локомоции (раз в секунду). */
	float LocomotionLogAccumulator = 0.0f;

	/**
	 * Prev-состояние для диагностики прыжка (airborne/landed). Поле, а не static:
	 * два клиента в одной PIE-сессии живут в одном процессе, и общий static
	 * «перемигивал» бы состояние между игроками.
	 */
	bool bWasAirborneLogged = false;

	/** Накопленный путь для шагов, см. */
	float StepDistanceAccumCm = 0.0f;

	/** Длина шага на скорости ходьбы, см (на бегу растягивается до 1.25x). */
	UPROPERTY(EditDefaultsOnly, Category = "VR|Audio", meta = (ClampMin = "40.0"))
	float StepStrideCm = 78.0f;

	/** Вертикальная скорость последнего падения — громкость приземления, см/с. */
	float LastFallSpeedCmS = 0.0f;

	/** Сердцебиение: собственный 2D-цикл пешки (создаётся лениво, только локально). */
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> HeartbeatAudio;

	/** 0..1 — насколько проявлена виньетка низкого HP (сглаживание). */
	float LowHealthVignetteAlpha = 0.0f;

	/** Базовое макс. HP до бонусов графа прокачки (запоминается в BeginPlay). */
	float BaseMaxHealth = 250.0f;
	bool bBaseMaxHealthCaptured = false;

	/** Боль игрока: звук на любой урон через HealthComponent (укус, меч, консоль). */
	UFUNCTION()
	void HandlePlayerDamaged(float DamageAmount, AActor* DamageCauser, AController* InstigatorController);

	/** Лечение игрока: звон восстановления (подписка на OnHealed). */
	UFUNCTION()
	void HandlePlayerHealed(float HealAmount, float NewHealth);

	/** Z/X/C в dev-сборке: HP 100 / 35 / 10% для проверки цветов HUD. */
	void HandleDebugHealthKey(FKey Key);
};