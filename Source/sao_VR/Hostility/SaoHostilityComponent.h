// Copyright Epic Games, Inc. All Rights Reserved.
//
// Враждебность одного актора: роль (человек/моб), текущий цвет и переходы.
//
// Человек: цвет — производная от репутации в USaoHostilitySubsystem (убийства
// людей). Урон и смерть цвет не меняют; убийство человека — меняет.
// Моб: цвет задаётся при спавне (InitialMobColor). Жёлтый при получении урона
// краснеет и мстит обидчику (см. ASaoMobCharacter::OnEscalatedToRed). Зелёный
// остаётся зелёным, красный — красным.
//
// Здоровье и смерть — общий UHealthComponent проекта (Source/sao_VR/Health),
// собственного дубликата нет: HUD, мобы и враждебность видят один и тот же пул HP.
// Смерть человека от человека регистрируется здесь.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Hostility/HostilityTypes.h"
#include "SaoHostilityComponent.generated.h"

class AController;
class UHealthComponent;
class USaoHostilityMarkerComponent;

/** Цвет изменился (для меню/звука/виджетов). */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSaoHostilityColorChangedSignature, ESaoHostilityColor, OldColor, ESaoHostilityColor, NewColor);

/** Владелец компонента умер. Killer — источник урона (может быть null). */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSaoHostilityOwnerDiedSignature, AActor*, Killer);

UCLASS(ClassGroup = (Sao), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoHostilityComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoHostilityComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Правила, по которым живёт цвет: человек считается по убийствам, моб — по спавну/урону. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hostility")
	ESaoHostilityRole Role = ESaoHostilityRole::Person;

	/** Стабильный идентификатор человека (пусто — берётся имя PlayerState, затем имя актора). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hostility")
	FString PersonId;

	/** Цвет моба на спавне: зелёный — мирный, жёлтый — мстит за урон, красный — нападает сам. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hostility")
	ESaoHostilityColor InitialMobColor = ESaoHostilityColor::Green;

	/** Жёлтый моб краснеет от урона. Выключено — моб никогда не отвечает. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hostility")
	bool bEscalateWhenDamaged = true;

	/** Как часто человек переспрашивает репутацию у подсистемы, секунды. */
	UPROPERTY(EditAnywhere, Category = "Hostility", meta = (ClampMin = "0.0"))
	float ColorPollInterval = 0.2f;

	UPROPERTY(BlueprintAssignable, Category = "Hostility")
	FSaoHostilityColorChangedSignature OnColorChanged;

	UPROPERTY(BlueprintAssignable, Category = "Hostility")
	FSaoHostilityOwnerDiedSignature OnOwnerDied;

	/** Текущий цвет по правилам (у человека — живой запрос в подсистему). */
	UFUNCTION(BlueprintPure, Category = "Hostility")
	ESaoHostilityColor GetColor() const;

	UFUNCTION(BlueprintPure, Category = "Hostility")
	ESaoHostilityRole GetRole() const { return Role; }

	/** Сменить роль (используется бутстрапом игрока и демо-спавнером). */
	UFUNCTION(BlueprintCallable, Category = "Hostility")
	void SetRole(ESaoHostilityRole NewRole);

	/** Задать цвет моба извне (спавнер демо-мобов). */
	UFUNCTION(BlueprintCallable, Category = "Hostility")
	void SetMobColor(ESaoHostilityColor NewColor);

	UFUNCTION(BlueprintCallable, Category = "Hostility")
	void SetPersonId(const FString& NewId);

	UFUNCTION(BlueprintPure, Category = "Hostility")
	FString GetPersonId() const;

	/** Красный = нападает сам. */
	UFUNCTION(BlueprintPure, Category = "Hostility")
	bool IsHostile() const;

	/** Синхронно перечитать цвет у подсистемы и обновить ромб (нужно тестам и UI). */
	UFUNCTION(BlueprintCallable, Category = "Hostility")
	void RefreshFromAuthority();

	UFUNCTION(BlueprintPure, Category = "Hostility")
	UHealthComponent* GetHealth() const { return Health; }

	UFUNCTION(BlueprintPure, Category = "Hostility")
	USaoHostilityMarkerComponent* GetMarker() const { return Marker; }

	/** Кто последним нанёс урон (для мести моба). */
	UFUNCTION(BlueprintPure, Category = "Hostility")
	AActor* GetLastAttacker() const { return LastAttacker.Get(); }

protected:
	/** Применить цвет: закешировать, разослать событие, обновить ромб. */
	void ApplyColor(ESaoHostilityColor NewColor);

	/** Синхронизировать ромб с текущим цветом. */
	void SyncMarker();

	/** Вычислить PersonId по PlayerState/имени актора, если он не задан. */
	void ResolvePersonId();

	/** Урон дошёл до владельца (через общий UHealthComponent). */
	UFUNCTION()
	void HandleHealthDamaged(float Damage, AActor* DamageCauser, AController* InstigatorController);

	/** Владелец умер (через общий UHealthComponent). */
	UFUNCTION()
	void HandleHealthDied(AActor* Killer, AController* KillerController);

	/** Общий компонент здоровья проекта (не создаём свой). */
	UPROPERTY()
	TObjectPtr<UHealthComponent> Health = nullptr;

	UPROPERTY()
	TObjectPtr<USaoHostilityMarkerComponent> Marker = nullptr;

	/** Последний применённый цвет (для события изменения). */
	UPROPERTY(BlueprintReadOnly, Category = "Hostility", meta = (AllowPrivateAccess = "true"))
	ESaoHostilityColor CachedColor = ESaoHostilityColor::Green;

	/** Цвет моба (у людей не используется). */
	UPROPERTY(BlueprintReadOnly, Category = "Hostility", meta = (AllowPrivateAccess = "true"))
	ESaoHostilityColor MobColor = ESaoHostilityColor::Green;

	TWeakObjectPtr<AActor> LastAttacker;

	double NextPollTime = 0.0;
};