// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HeadMountedDisplayTypes.h"
#include "SaoVRHandsComponent.generated.h"

class AVRPlayerPawn;
class ASaoVRMenuActor;
class ASaoWeaponActor;
class UAnimInstance;
class UPoseableMeshComponent;
class USaoMenuHandGestureComponent;
class USkeletalMeshComponent;
class USaoSkillComponent;
class UStaticMesh;

/**
 * Кисти игрока (VR Template, /Game/XRMannequins) — вся ответственность за руки.
 *
 * Вынесено из AVRPlayerPawn 1:1 (бывший God Object). Поведение не менялось:
 *  - меши шаблона цепляются к MotionController-компонентам пешки, позу ведёт
 *    ABP_MannequinsXR, поэтому своего скраббинга анимации в кадре нет;
 *  - видимая кисть — UPoseableMeshComponent: она копирует позу скрытого
 *    SkeletalMesh с AnimBP и гнёт средний/безымянный/мизинец процедурно по
 *    дельтам позы Grasp (указательный ведёт слой AnimBP PoseAlphaIndexCurl);
 *  - панель меню твёрдая: кончик указательного пальца упирается в неё и не
 *    проходит сквозь кнопки (ClampHandsToMenuPanel).
 *
 * Компонент НЕ тикает сам: PrimaryComponentTick.bCanEverTick = false, покадровую
 * работу зовёт пешка через TickHands(DeltaSeconds). Так порядок кадра остаётся
 * прежним: ensure анимации → видимость → посадка/поза → упор в панель → кончики.
 */
UCLASS(ClassGroup=(SaoVR), meta=(BlueprintSpawnableComponent))
class SAO_VR_API USaoVRHandsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoVRHandsComponent();

	// ------------------------------------------------------------- жизненный цикл

	/**
	 * Связать компонент с пешкой и собрать кисти. Зовётся из BeginPlay пешки.
	 * Идемпотентно: повторный вызов не создаёт вторую пару кистей.
	 */
	void Init(AVRPlayerPawn* InPawn);

	/**
	 * Всё, что раньше делал Tick пешки для рук (строки 1438–1450 оригинала,
	 * плюс сбор кончиков пальцев): ensure анимации → видимость → посадка и поза
	 * AnimBP с процедурным грипом → упор в панель меню → буфер кончиков.
	 */
	void TickHands(float DeltaSeconds);

	// --------------------------------------------------------------- пальцы (ввод)

	/** Ось грипа 0..1: копит сгиб трёх пальцев и берёт меч на пороге 0.6. */
	void SetGripAlpha(EControllerHand Hand, float Alpha);

	/** Ось триггера 0..1: только указательный (PoseAlphaIndexCurl), сырое значение хранится и с мечом в руке. */
	void SetIndexCurl(EControllerHand Hand, float Alpha);

	/** Текущее зажатие курка 0..1 для указанной руки (используется в т.ч. как предохранитель скиллов). */
	float GetIndexTriggerAlpha(EControllerHand Hand) const;

	/** «Большой палец вверх»: 0 при касании кнопки/стика, 1 после отпускания. */
	void SetThumbUp(EControllerHand Hand, float Alpha);

	// ------------------------------------------------------------- доступ к мешам

	/** Меш-источник кисти с AnimBP (скрытый): генерирует позу Idle + IndexCurl. */
	USkeletalMeshComponent* GetSourceMesh(EControllerHand Hand) const;

	/** Видимая кисть (PoseableMesh): по ней меню читает кончик указательного пальца. */
	UPoseableMeshComponent* GetPoseMesh(EControllerHand Hand) const;

	/** AnimInstance источника (nullptr, пока движок его не создал). */
	UAnimInstance* GetHandAnimInstance(EControllerHand Hand) const;

	/**
	 * Кончики пальцев текущего кадра (TickHands): сначала левая кисть, потом правая;
	 * неизвестный кончик пропускается — пустой список тоже допустим.
	 */
	const TArray<FVector>& GetFingertips() const { return MenuFingertipsBuffer; }

	/**
	 * Показать/скрыть ВИДИМЫЕ кисти (смерть игрока). Ровно как в ApplyPlayerDeath
	 * оригинала: SetVisibility(bVisible, bPropagateToChildren=true) на обеих
	 * PoseableMesh — иначе скрытая кисть оставила бы видимые дочерние меши.
	 */
	void SetHandsVisible(bool bVisible);

	/**
	 * Панель меню — твёрдая: кончик указательного пальца упирается в её плоскость
	 * и не проходит сквозь кнопки (quizy). Кисть визуально отодвигается назад
	 * вдоль нормали панели, логика нажатия видит уже упёршийся кончик.
	 */
	void ClampHandsToMenuPanel();

	/**
	 * Сдвиг удерживаемого меча в мире от упора в преграду (щит, стол, стена) и отскока:
	 * видимая кисть двигается вместе с рукоятью, чтобы меч не выходил из ладони и не висел в воздухе.
	 */
	void SetHeldWeaponClampOffsetWorld(EControllerHand Hand, const FVector& WorldOffset);

	// ------------------------------------- бывшие exec-функции пешки (Exec-фасад у неё)

	/** Подгонка кистей без пересборки: SaoHandsPose <pitch> <yaw> <roll> (обе руки). */
	void SaoHandsPose(float Pitch, float Yaw, float Roll);

	/** Подгонка только левой кисти: SaoHandsPoseLeft <pitch> <yaw> <roll>. */
	void SaoHandsPoseLeft(float Pitch, float Yaw, float Roll);

	/** Подгонка только правой кисти: SaoHandsPoseRight <pitch> <yaw> <roll>. */
	void SaoHandsPoseRight(float Pitch, float Yaw, float Roll);

	/** Отладочный лог: какие переменные ABP кистей видны и что в них сейчас. */
	void SaoHandsStatus();

	/**
	 * Самопроверка анимации кистей без шлема: ставит кулак/сгиб указательного,
	 * заставляет AnimBP пересчитаться и сравнивает позиции костей до/после.
	 */
	void SaoHandsSelfTest();

	/**
	 * SaoHandsCurl <grip 0..1> <trigger 0..1>. Grip — средний/безымянный/мизинец,
	 * trigger — указательный (PoseAlphaIndexCurl). Кулак шаблона не используется.
	 */
	void SaoHandsCurl(float Grip, float Trigger);

	/** Пешка, за которой закреплены кисти (валиден после Init). */
	UPROPERTY(Transient)
	TObjectPtr<AVRPlayerPawn> Pawn;

	// ------------------------------------------------------- посадка кисти (настройка)
	/** Посадка кисти относительно MotionController-позы (см. SKM_MannyXR_*). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VR|Hands")
	FVector HandOffsetLocation = FVector::ZeroVector;

	/** Доворот ЛЕВОЙ кисти — значения взяты из шаблонного BP_XRPawn (HandLeft). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VR|Hands")
	FRotator HandOffsetRotationLeft = FRotator(-25.0f, -180.0f, 90.0f);

	/** Доворот ПРАВОЙ кисти — значения взяты из шаблонного BP_XRPawn (HandRight). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VR|Hands")
	FRotator HandOffsetRotationRight = FRotator(25.0f, 0.0f, 90.0f);

private:
	/**
	 * Локальный поворот одного сустава, снятый с позы Grasp (кулак шаблона).
	 * Применяется только к среднему/безымянному/мизинцу — указательный ведёт
	 * отдельный слой AnimBP (PoseAlphaIndexCurl).
	 */
	struct FSaoHandGripBone
	{
		FName BoneName;
		FQuat DeltaRotation = FQuat::Identity;
		FVector Axis = FVector::ZAxisVector;
		float AngleRad = 0.0f;
		float AngleDeg = 0.0f;
	};

	/** Один палец (01 -> 02 -> 03) с цепочкой предков в Idle для без-аллокационного IK. */
	struct FSaoHandFingerSpec
	{
		TArray<FName> AncestorBones;
		TArray<FTransform> AncestorIdleLocal;
		FTransform IdleLocal[3];
		FSaoHandGripBone Joints[3];
		FVector DistalDirLocal = FVector::ForwardVector;
		float DistalLengthCm = 1.8f;
		float PhalanxRadiusCm[3] = { 0.85f, 0.78f, 0.65f };
		bool bValid = false;
	};

	/** Закэшированное решение обхвата рукояти меча (5 пальцев + подстройка ладони). */
	struct FSaoHandWeaponGripCache
	{
		bool bSolved = false;
		TWeakObjectPtr<const UStaticMesh> WeaponMesh;
		FVector GripPointLocal = FVector::ZeroVector;
		FVector HandleStartLocal = FVector::ZeroVector;
		FVector HandleEndLocal = FVector::ZeroVector;
		float HandleRadiusCm = 0.0f;
		bool bTwoHanded = false;

		FVector TargetPalmOffsetRel = FVector::ZeroVector;
		FVector CurrentPalmOffsetRel = FVector::ZeroVector;
		float GripBlendAlpha = 0.0f;
		bool bWasHeldLastTick = false;

		/** 0:index, 1:middle, 2:ring, 3:pinky, 4:thumb. */
		float FingerAlphas[5][3] = {};
	};

	// ------------------------------------------------------------- построение кистей
	/** Кисти из VR Template: два SkeletalMeshComponent на MotionController-ах. */
	void AttachTemplateHands();

	/** Переставить кисти по HandOffsetLocation/Rotation (после подгонки из ini/консоли). */
	void ApplyHandPose();

	/** Кисть видна, только когда её контроллер трекается (в плоском режиме — всегда). */
	void UpdateHandVisibility();

	/** Меш-источник кисти с AnimBP (скрытый): генерирует позу Idle + IndexCurl. */
	USkeletalMeshComponent* FindHandSourceMesh(EControllerHand Hand) const;

	/** Видимая кисть (PoseableMesh): копия позы источника + процедурный сгиб пальцев. */
	UPoseableMeshComponent* FindHandPoseMesh(EControllerHand Hand) const;

	/** Ставит float-переменную AnimBP кисти (PoseAlphaIndexCurl и т.п.). */
	void SetHandPoseProperty(EControllerHand Hand, FName PropertyName, float Value);

	/**
	 * Выставляет кистям то, что делал шаблонный BP_XRPawn: bMirror для левой руки
	 * и проверку переменных ABP. Вызывается из Init и из TickHands, пока AnimInstance
	 * ещё не создан (меш регистрируется в BeginPlay, анимировать его начинает движок).
	 */
	void EnsureHandAnimationSetup();

	/**
	 * Один раз снимает с позы Grasp (кулак шаблона) локальные повороты среднего,
	 * безымянного и мизинца относительно позы Idle. Потом эти дельты применяются
	 * к видимой кисти пропорционально грипу — указательный при этом не гнётся.
	 */
	void BuildHandGripDeltas(EControllerHand Hand, USkeletalMeshComponent* SourceMesh, UAnimInstance* AnimInstance);

	/** Строит цепочки и дельты для всех 5 пальцев (процедурный обхват меча). */
	void BuildSwordFingerSpecs(EControllerHand Hand, USkeletalMeshComponent* SourceMesh, UAnimInstance* AnimInstance);

	/** Копирует позу с AnimBP-источника на видимые кисти и гнёт три пальца по грипу. */
	void UpdateHandGripPose();

	/** Сгибает три пальца на видимой кисти (component space, дельты из Grasp-позы). */
	void ApplyHandGripCurl(UPoseableMeshComponent* PoseMesh, const TArray<FSaoHandGripBone>& Bones, float Alpha) const;

	/** Возвращает меч, который сейчас удерживается именно этой рукой (или nullptr). */
	const ASaoWeaponActor* GetHeldWeaponForHand(EControllerHand Hand) const;

	/** Обновляет состояние полного хвата меча: отключение триггера, решение IK и плавный довод. */
	void UpdateSwordGripState(float DeltaSeconds);

	/** Решает углы 5 пальцев до касания цилиндра рукояти и смещение ладони PoseMesh. */
	void SolveSwordGripForHand(
		EControllerHand Hand,
		const ASaoWeaponActor* Weapon,
		const USkeletalMeshComponent* Source,
		const UPoseableMeshComponent* PoseMesh,
		FSaoHandWeaponGripCache& OutCache) const;

	/** Применяет решённый 5-пальцевый хват к видимой PoseMesh. */
	void ApplySolvedWeaponGrip(
		UPoseableMeshComponent* PoseMesh,
		const FSaoHandFingerSpec (&Fingers)[5],
		const FSaoHandWeaponGripCache& Cache,
		float BaseGripAlpha) const;

	/** Базовая + ладонная посадка + сдвиг упора удерживаемого оружия в координатах родителя кисти. */
	FVector GetRestingRelativeLocation(EControllerHand Hand) const;

	/** Выставляет базовое + ладонное смещение PoseMesh до упора в панель меню. */
	void ApplyHandPalmOffsets();

	// --------------------------------------------- бывшие обработчики Enhanced Input
	/** Ось грипа: копит сгиб трёх пальцев и берёт меч на пороге 0.6. */
	void OnHandGripAxis(float Alpha, EControllerHand Hand);

	/** Грип отпущен → пальцы в покой и ReleaseGrab. */
	void OnHandGripReset(EControllerHand Hand);

	/** Ось позы → PoseAlphaIndexCurl (0..1). */
	void OnHandPoseAxis(float Value, EControllerHand Hand, FName PropertyName);

	/** Постоянное значение позы (ThumbUp: 0 при касании, 1 после отпускания). */
	void OnHandPoseConstant(float Value, EControllerHand Hand, FName PropertyName, float Constant);

	// ----------------------------------------------------------------- помощники пешки
	/** Актор меню (может быть nullptr — меню ещё не создано или уже снесено). */
	ASaoVRMenuActor* GetMenuActor() const;

	/** Детектор свайпа/кончика из меню (nullptr, пока меню не инициализировано). */
	USaoMenuHandGestureComponent* GetMenuGesture() const;

	/** Скиллы пешки: через них берётся/отпускается меч по грипу. */
	USaoSkillComponent* GetSkillComponent() const;

	/** Презентация смерти: кисти не должны всплывать обратно по трекингу. */
	bool IsPawnDead() const;

	// --------------------------------------------------------------------- состояние
	/** Скрытые меши с AnimBP: генерируют позу (Idle + IndexCurl) для копирования. */
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> HandLeftSourceMesh;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> HandRightSourceMesh;

	/** Видимые кисти: копия позы источника + процедурный сгиб трёх пальцев. */
	UPROPERTY(Transient)
	TObjectPtr<UPoseableMeshComponent> HandLeftMesh;

	UPROPERTY(Transient)
	TObjectPtr<UPoseableMeshComponent> HandRightMesh;

	/** AnimInstance источника, для которого уже выставлено зеркало и сняты дельты. */
	UPROPERTY(Transient)
	TObjectPtr<UAnimInstance> HandLeftAnimInstance;

	UPROPERTY(Transient)
	TObjectPtr<UAnimInstance> HandRightAnimInstance;

	/** Базовая локальная посадка кистей (до упора в панель меню) — из AttachTemplateHands. */
	FVector HandLeftBaseRel = FVector::ZeroVector;
	FVector HandRightBaseRel = FVector::ZeroVector;

	/** Мировой сдвиг удерживаемого меча от упора в преграду (синхронизируется из ASaoWeaponActor). */
	FVector HeldWeaponClampOffsetWorldLeft = FVector::ZeroVector;
	FVector HeldWeaponClampOffsetWorldRight = FVector::ZeroVector;

	/** Был ли кадр с упором в панель: тогда при закрытии меню посадку надо вернуть один раз. */
	bool bHandsClampedToPanel = false;

	/** Переиспользуемый буфер кончиков для меню: не аллоцируем TArray каждый кадр. */
	TArray<FVector> MenuFingertipsBuffer;

	/** Дельты Grasp-позы по трём пальцам (построены один раз на AnimInstance). */
	TArray<FSaoHandGripBone> HandGripBonesLeft;
	TArray<FSaoHandGripBone> HandGripBonesRight;

	/** Цепочки всех 5 пальцев для процедурного обхвата меча (index, middle, ring, pinky, thumb). */
	FSaoHandFingerSpec HandFingersLeft[5];
	FSaoHandFingerSpec HandFingersRight[5];

	/** Кэш решения обхвата рукояти на каждую руку. */
	FSaoHandWeaponGripCache WeaponGripCacheLeft;
	FSaoHandWeaponGripCache WeaponGripCacheRight;

	/** Текущие сгибы: грип гнёт средний/безымянный/мизинец, триггер — указательный (при пустой руке). */
	float HandGripAlphaLeft = 0.0f;
	float HandGripAlphaRight = 0.0f;
	float HandIndexTriggerLeft = 0.0f;
	float HandIndexTriggerRight = 0.0f;
	float HandThumbUpLeft = 0.0f;
	float HandThumbUpRight = 0.0f;

	/** Кисти уже собраны: защита Init от второго AttachTemplateHands. */
	bool bHandsAttached = false;
};