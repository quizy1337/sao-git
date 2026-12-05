// Copyright Epic Games, Inc. All Rights Reserved.
//
// Базовый "носитель враждебности": капсула + простое тело + здоровье + компонент
// враждебности + ромб. Годится и для демо-человека (роль Person), и как база для
// моба (см. ASaoMobCharacter). Никаких ассетов: тело — процедурный примитив движка.
//
// Здоровье — общий UHealthComponent проекта (Source/sao_VR/Health): урон приходит
// штатным путём через TakeDamage, HUD/враждебность слушают одни и те же события.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "GameFramework/Character.h"
#include "Hostility/HostilityTypes.h"
#include "SaoHostilityCharacter.generated.h"

class UHealthComponent;
class USaoHostilityComponent;
class USaoHostilityMarkerComponent;
class UStaticMeshComponent;

UCLASS()
class SAO_VR_API ASaoHostilityCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ASaoHostilityCharacter();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Штатная точка входа урона: Super (OnTakeAnyDamage) + общий компонент здоровья. */
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent,
		class AController* EventInstigator, AActor* DamageCauser) override;

	UFUNCTION(BlueprintPure, Category = "Hostility")
	UHealthComponent* GetHealthComponent() const { return HealthComponent; }

	UFUNCTION(BlueprintPure, Category = "Hostility")
	USaoHostilityComponent* GetHostilityComponent() const { return Hostility; }

	UFUNCTION(BlueprintPure, Category = "Hostility")
	USaoHostilityMarkerComponent* GetMarkerComponent() const { return Marker; }

	/** Спавнер/дизайнер задаёт цвет моба; для человека это no-op (цвет решает репутация). */
	UFUNCTION(BlueprintCallable, Category = "Hostility")
	void SetInitialColor(ESaoHostilityColor NewColor);

	/** Автоматический респавн после смерти — удобно на демо-стенде. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hostility|Demo")
	bool bAutoRespawn = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hostility|Demo", meta = (ClampMin = "0.5"))
	float RespawnDelaySeconds = 6.0f;

	/**
	 * Границы зон урона по доле роста (0 — ступни, 1 — макушка).
	 * У гуманоида голова — верхние 15%, у кабана голова начинается с ~55%:
	 * без профиля удар по морде считался бы «телом» (85% вместо 100%).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Combat")
	float ZoneLegsMaxFraction = 0.40f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sao|Combat")
	float ZoneHeadMinFraction = 0.85f;

protected:
	UFUNCTION()
	virtual void HandleDied(AActor* Killer, AController* KillerController);

	virtual void Respawn();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hostility")
	TObjectPtr<UHealthComponent> HealthComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hostility")
	TObjectPtr<USaoHostilityComponent> Hostility = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hostility")
	TObjectPtr<USaoHostilityMarkerComponent> Marker = nullptr;

	/** Тело-заглушка (примитив движка), чтобы персонажа/моба было видно. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Hostility")
	TObjectPtr<UStaticMeshComponent> BodyMesh = nullptr;

	FTimerHandle RespawnTimer;
};