// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HUD/SaoKillResultTypes.h"
#include "SaoKillResultComponent.generated.h"

class AActor;
class AController;
class ASaoKillResultActor;
class AVRPlayerPawn;

/**
 * Уведомление игрока о результате убийства моба («Result»: Exp / Col / Items).
 *
 * Компонент живёт на AVRPlayerPawn и не тикает (PrimaryComponentTick.bCanEverTick = false).
 * При убийстве моба (в момент распада на осколки) спавнит/обновляет ASaoKillResultActor
 * перед глазами локального игрока.
 */
UCLASS(ClassGroup=(SaoVR), meta=(BlueprintSpawnableComponent))
class SAO_VR_API USaoKillResultComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoKillResultComponent();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Инициализация на пешке; читает [SaoVR.KillResult] из DefaultGame.ini. */
	void Init(AVRPlayerPawn* InPawn);

	/** Показать уведомление Result перед глазами игрока. */
	void ShowKillResult(const FSaoMobKillReward& Reward);

	/** Скрыть уведомление немедленно. */
	void HideKillResult();

	/** Перечитать [SaoVR.KillResult] из DefaultGame.ini. */
	void LoadSettings();

	/** Лог состояния (консоль SaoKillResultStatus). */
	void LogStatus() const;

	/** Прочитать дефолтную награду для типа моба из [SaoVR.KillResult] (или передать DefaultReward). */
	static FSaoMobKillReward ResolveRewardConfig(const TCHAR* Prefix, const FSaoMobKillReward& DefaultReward);

	/**
	 * Найти пешку-убийцу (с фолбэком на локального игрока в standalone, если Killer == nullptr,
	 * например при SaoBoar.Dead) и показать ей карточку результата.
	 */
	static bool NotifyMobKilled(UObject* WorldContext, AActor* Killer, AController* KillerController,
		const FSaoMobKillReward& Reward);

	ASaoKillResultActor* GetResultActor() const { return ResultActor; }

private:
	static AVRPlayerPawn* ResolveKillerPawn(UObject* WorldContext, AActor* Killer, AController* KillerController);

	UPROPERTY(Transient)
	TObjectPtr<AVRPlayerPawn> Pawn = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<ASaoKillResultActor> ResultActor = nullptr;

	FSaoKillResultSettings Settings;
	bool bSettingsLoaded = false;
};
