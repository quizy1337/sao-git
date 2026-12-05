// Copyright Epic Games, Inc. All Rights Reserved.
//
// Визуальная копия УДАЛЁННОГО VR-игрока: голова-пивот и две кисти-скелетных меша.
//
// Откуда берутся координаты: USaoVRPoseComponent держит буфер принятых поз и отдаёт
// интерполированную позу на «сейчас минус задержка воспроизведения» (0.12 с).
// Здесь только применение: ни сети, ни репликации, ни геймплея в этом акторе нет.
//
// Почему актор не реплицируется (bReplicates = false): поза уже реплицируется
// компонентом. Второй реплицируемый актор на каждого игрока — лишний трафик и лишний
// объект в NetCull-логике; картинку каждый клиент строит сам из того, что приехало.
//
// Почему голова — только пивот: HMD-меша в проекте нет, полнотелого манекена в Content
// тоже нет (см. Perf/SaoMPAvatarProxy.h). Голова нужна как точка крепления, к которой
// позже можно повесить меш или индикатор; сейчас она не рисует ничего и ничего не стоит.
//
// Стоимость в кадре: один сэмпл буфера (линейный поиск по <=32 снимкам, без аллокаций)
// и три SetWorldLocationAndRotation. Скрытый аватар не делает и этого — Tick выходит
// на проверке IsHidden().

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "SaoRemoteAvatar.generated.h"

class USaoVRPoseComponent;
class USceneComponent;
class USkeletalMeshComponent;

/**
 * Невидимый для геймплея аватар чужого игрока: голова + кисти, поза из буфера.
 *
 * Сознательно минимален: нет коллизии, урона, навигации, теней, репликации и
 * жизненного цикла (никаких SetLifeSpan / скрытия по своей воле) — все решения
 * о том, когда аватар существует, принимает тот, кто его спавнит.
 */
UCLASS()
class SAO_VR_API ASaoRemoteAvatar : public AActor
{
	GENERATED_BODY()

public:
	ASaoRemoteAvatar();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/**
	 * Источник позы (компонент удалённого игрока). Слабый указатель: аватар не должен
	 * продлевать жизнь чужому компоненту и не должен падать, если тот уже уничтожен.
	 * nullptr допустим — тогда Tick ничего не делает.
	 */
	void SetPoseSource(USaoVRPoseComponent* InSource);

	/** Источник назначен и ещё жив. Для отладки и автотестов. */
	bool HasPoseSource() const { return PoseSource.IsValid(); }

private:
	/** Загрузить меши кистей. Вызывается из BeginPlay: в конструкторе LoadObject запрещён. */
	void LoadHandMeshes();

	/**
	 * Мировой поворот кисти: поворот контроллера, затем посадка кисти в его локальных осях.
	 * Порядок тот же, что у вложенных компонентов рига (MotionController -> меш кисти).
	 */
	static FRotator MakeHandWorldRotation(const FRotator& TrackerRotation, const FRotator& SeatRotation);

	UPROPERTY(VisibleAnywhere, Category = "Sao|RemoteAvatar")
	TObjectPtr<USceneComponent> Root;

	/** Пивот головы: меша нет, только точка в мире HMD. */
	UPROPERTY(VisibleAnywhere, Category = "Sao|RemoteAvatar")
	TObjectPtr<USceneComponent> Head;

	UPROPERTY(VisibleAnywhere, Category = "Sao|RemoteAvatar")
	TObjectPtr<USkeletalMeshComponent> LeftHand;

	UPROPERTY(VisibleAnywhere, Category = "Sao|RemoteAvatar")
	TObjectPtr<USkeletalMeshComponent> RightHand;

	/**
	 * Доворот ЛЕВОЙ кисти относительно позы контроллера. Значения взяты из шаблонного
	 * BP_XRPawn и повторяют посадку собственных кистей игрока (VR/SaoVRHandsComponent.h:141),
	 * иначе удалённые кисти висели бы под другим углом, чем свои.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|RemoteAvatar")
	FRotator HandSeatRotationLeft = FRotator(-25.0f, -180.0f, 90.0f);

	/** Доворот ПРАВОЙ кисти относительно позы контроллера (SaoVRHandsComponent.h:145). */
	UPROPERTY(EditDefaultsOnly, Category = "Sao|RemoteAvatar")
	FRotator HandSeatRotationRight = FRotator(25.0f, 0.0f, 90.0f);

	/** Слабый указатель намеренно без UPROPERTY: сильная ссылка держала бы чужой компонент живым. */
	TWeakObjectPtr<USaoVRPoseComponent> PoseSource;
};