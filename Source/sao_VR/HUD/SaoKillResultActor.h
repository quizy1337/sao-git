// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HUD/SaoKillResultTypes.h"
#include "SaoKillResultActor.generated.h"

class USceneComponent;
class USoundBase;
class UWidgetComponent;
class USaoKillResultWidget;

/**
 * Мировая карточка «Result» при убийстве моба.
 *
 * Спавнится перед глазами игрока на комфортной дистанции (с проверкой стен),
 * плавно раскрывается с лёгким покачиванием и исчезает через DisplayDurationSeconds.
 * Тик актора активен только пока карточка показана — в покое стоимость нулевая.
 */
UCLASS()
class SAO_VR_API ASaoKillResultActor : public AActor
{
	GENERATED_BODY()

public:
	ASaoKillResultActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Показать карточку результата перед глазами игрока и запустить анимацию. */
	void ShowResult(const FTransform& EyeTransform, const FSaoMobKillReward& Reward,
		const FSaoKillResultSettings& InSettings, const AActor* IgnoreTraceActor = nullptr);

	/** Немедленно скрыть карточку и выключить тик. */
	void HideResult();

	bool IsResultVisible() const { return bShowing; }
	float GetRemainingSeconds() const;
	const FSaoMobKillReward& GetLastReward() const { return LastReward; }

private:
	void EnsureWidgetInitialized();

	UPROPERTY(VisibleAnywhere, Category = "Sao|KillResult")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, Category = "Sao|KillResult")
	TObjectPtr<UWidgetComponent> WidgetComponent = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USaoKillResultWidget> ResultWidget = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> OpenSound = nullptr;

	FSaoKillResultSettings Settings;
	FSaoMobKillReward LastReward;
	FString LoadedSoundPath;

	FVector BaseLocation = FVector::ZeroVector;
	float Elapsed = 0.0f;
	bool bShowing = false;
};
