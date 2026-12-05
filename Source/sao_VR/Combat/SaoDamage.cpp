// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/SaoDamage.h"

#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "Health/HealthComponent.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/Object.h"

#include "SaoVRLog.h"

namespace SaoDamage
{
	float Apply(AActor* Target, float Amount, AController* Instigator, AActor* Causer, const FHitResult* HitInfo)
	{
		// HitInfo пока не читаем: зарезервирован под серверную валидацию попадания.
		// Проверка живёт рядом с трассировкой и появится отдельной задачей.
		(void)HitInfo;

		if (!IsValid(Target) || Amount <= 0.0f)
		{
			return 0.0f;
		}

		// Урон наносит только сервер. Клиент вернёт 0 и дождётся репликации состояния.
		if (!Target->HasAuthority())
		{
			UE_LOG(LogSaoVR, Verbose, TEXT("SaoDamage::Apply: %s не на сервере — урон %.1f отклонён"),
				*GetNameSafe(Target), Amount);
			return 0.0f;
		}

		const float Applied = UGameplayStatics::ApplyDamage(Target, Amount, Instigator, Causer, nullptr);

		UE_LOG(LogSaoVR, Verbose, TEXT("SaoDamage::Apply: %s получил %.1f из %.1f (instigator=%s, causer=%s)"),
			*GetNameSafe(Target), Applied, Amount, *GetNameSafe(Instigator), *GetNameSafe(Causer));

		return Applied;
	}

	float ApplyToComponent(UHealthComponent* Health, float Amount, AActor* Causer, AController* Instigator)
	{
		if (!IsValid(Health) || Amount <= 0.0f)
		{
			return 0.0f;
		}

		// Компонент без владельца (тесты, инструменты) авторитет не проверяет —
		// так же, как UHealthComponent::HasAuthority().
		AActor* Owner = Health->GetOwner();
		if (Owner != nullptr && !Owner->HasAuthority())
		{
			UE_LOG(LogSaoVR, Verbose, TEXT("SaoDamage::ApplyToComponent: %s не на сервере — урон %.1f отклонён"),
				*GetNameSafe(Owner), Amount);
			return 0.0f;
		}

		const float Applied = Health->ApplyDamage(Amount, Causer, Instigator);

		UE_LOG(LogSaoVR, Verbose, TEXT("SaoDamage::ApplyToComponent: %s получил %.1f из %.1f (instigator=%s, causer=%s)"),
			*GetNameSafe(Owner), Applied, Amount, *GetNameSafe(Instigator), *GetNameSafe(Causer));

		return Applied;
	}

	float HealToComponent(UHealthComponent* Health, float Amount)
	{
		if (!IsValid(Health) || Amount <= 0.0f)
		{
			return 0.0f;
		}

		// Те же правила авторитета, что и у урона: лечение — серверное действие.
		AActor* Owner = Health->GetOwner();
		if (Owner != nullptr && !Owner->HasAuthority())
		{
			UE_LOG(LogSaoVR, Verbose, TEXT("SaoDamage::HealToComponent: %s не на сервере — лечение %.1f отклонено"),
				*GetNameSafe(Owner), Amount);
			return 0.0f;
		}

		const float Applied = Health->Heal(Amount);

		UE_LOG(LogSaoVR, Verbose, TEXT("SaoDamage::HealToComponent: %s восстановил %.1f из %.1f"),
			*GetNameSafe(Owner), Applied, Amount);

		return Applied;
	}
}