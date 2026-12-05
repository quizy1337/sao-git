// Copyright Epic Games, Inc. All Rights Reserved.

#include "Health/HealthComponent.h"

#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "Net/UnrealNetwork.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoHealth, Log, All);

UHealthComponent::UHealthComponent()
{
	// Событийная модель: компонент не тикает вообще.
	PrimaryComponentTick.bCanEverTick = false;

	// Урон и лечение применяются на сервере, клиенты получают состояние репликацией.
	SetIsReplicatedByDefault(true);
}

void UHealthComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!HasAuthority())
	{
		// Клиент получит актуальные значения репликацией и обновит HUD через OnRep.
		return;
	}

	MaxHealth = FMath::Max(1.0f, MaxHealth);

	if (bStartAtFullHealth)
	{
		CurrentHealth = MaxHealth;
		bIsDead = false;
	}
	else
	{
		CurrentHealth = FMath::Clamp(CurrentHealth, 0.0f, MaxHealth);
		bIsDead = CurrentHealth <= 0.0f;
	}

	BroadcastHealthChanged(0.0f);
}

void UHealthComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UHealthComponent, CurrentHealth);
	DOREPLIFETIME(UHealthComponent, MaxHealth);
	DOREPLIFETIME(UHealthComponent, bIsDead);
}

float UHealthComponent::ApplyDamage(float Amount, AActor* DamageCauser, AController* InstigatorController)
{
	if (!HasAuthority() || bIsDead || bInvulnerable || Amount <= 0.0f)
	{
		return 0.0f;
	}

	const float OldHealth = CurrentHealth;
	const float AppliedDamage = FMath::Min(Amount, OldHealth);
	if (AppliedDamage <= KINDA_SMALL_NUMBER)
	{
		return 0.0f;
	}

	CurrentHealth = FMath::Clamp(OldHealth - AppliedDamage, 0.0f, MaxHealth);
	BroadcastHealthChanged(CurrentHealth - OldHealth);
	OnDamaged.Broadcast(AppliedDamage, DamageCauser, InstigatorController);

	if (CurrentHealth <= 0.0f)
	{
		EnterDeath(DamageCauser, InstigatorController);
	}

	UE_LOG(LogSaoHealth, Verbose, TEXT("%s: damage %.1f -> %.1f/%.1f"),
		*GetNameSafe(GetOwner()), AppliedDamage, CurrentHealth, MaxHealth);

	return AppliedDamage;
}

float UHealthComponent::Heal(float Amount)
{
	if (!HasAuthority() || bIsDead || Amount <= 0.0f)
	{
		return 0.0f;
	}

	const float MissingHealth = FMath::Max(0.0f, MaxHealth - CurrentHealth);
	const float AppliedHeal = FMath::Min(Amount, MissingHealth);
	if (AppliedHeal <= KINDA_SMALL_NUMBER)
	{
		return 0.0f;
	}

	const float OldHealth = CurrentHealth;
	CurrentHealth = FMath::Clamp(OldHealth + AppliedHeal, 0.0f, MaxHealth);
	BroadcastHealthChanged(CurrentHealth - OldHealth);
	OnHealed.Broadcast(AppliedHeal, CurrentHealth);

	return AppliedHeal;
}

void UHealthComponent::SetHealth(float NewHealth)
{
	if (!HasAuthority())
	{
		return;
	}

	const float OldHealth = CurrentHealth;
	CurrentHealth = FMath::Clamp(NewHealth, 0.0f, MaxHealth);
	if (FMath::IsNearlyEqual(OldHealth, CurrentHealth))
	{
		return;
	}

	const bool bWasDead = bIsDead;
	const bool bNowDead = CurrentHealth <= 0.0f;

	if (!bWasDead && bNowDead)
	{
		// Сначала сообщаем новое HP, потом — смерть: подписчики успевают обновить HUD.
		BroadcastHealthChanged(CurrentHealth - OldHealth);
		EnterDeath(nullptr, nullptr);
		return;
	}

	bIsDead = bNowDead;
	BroadcastHealthChanged(CurrentHealth - OldHealth);
}

void UHealthComponent::SetMaxHealth(float NewMaxHealth, bool bHealToFull)
{
	if (!HasAuthority())
	{
		return;
	}

	const float OldMaxHealth = MaxHealth;
	const float OldHealth = CurrentHealth;
	const bool bWasDead = bIsDead;

	MaxHealth = FMath::Max(1.0f, NewMaxHealth);

	if (bHealToFull)
	{
		CurrentHealth = MaxHealth;
	}
	else
	{
		CurrentHealth = FMath::Clamp(CurrentHealth, 0.0f, MaxHealth);
	}

	const bool bNowDead = CurrentHealth <= 0.0f;

	// MaxHealth тоже реплицируется, поэтому на клиентах событие придёт из OnRep_MaxHealth.
	BroadcastHealthChanged(CurrentHealth - OldHealth);

	if (!bWasDead && bNowDead)
	{
		EnterDeath(nullptr, nullptr);
	}
	else
	{
		bIsDead = bNowDead;
	}

	UE_LOG(LogSaoHealth, Verbose, TEXT("%s: max health %.1f -> %.1f"), *GetNameSafe(GetOwner()), OldMaxHealth, MaxHealth);
}

void UHealthComponent::Revive(float NewHealth)
{
	if (!HasAuthority())
	{
		return;
	}

	const float TargetHealth = NewHealth < 0.0f ? MaxHealth : NewHealth;
	if (TargetHealth <= 0.0f)
	{
		return;
	}

	SetHealth(FMath::Clamp(TargetHealth, 0.0f, MaxHealth));
}

void UHealthComponent::ResetHealth()
{
	Revive(MaxHealth);
}

float UHealthComponent::GetHealthPercent() const
{
	return MaxHealth > KINDA_SMALL_NUMBER ? FMath::Clamp(CurrentHealth / MaxHealth, 0.0f, 1.0f) : 0.0f;
}

void UHealthComponent::OnRep_CurrentHealth()
{
	// Дельта на клиенте неизвестна (пришло только новое значение) — HUD она не нужна.
	BroadcastHealthChanged(0.0f);
}

void UHealthComponent::OnRep_MaxHealth()
{
	BroadcastHealthChanged(0.0f);
}

void UHealthComponent::OnRep_IsDead()
{
	if (bIsDead)
	{
		// На клиенте убийца не реплицируется вместе с HP; VFX/звук смерти получают nullptr.
		OnDeath.Broadcast(nullptr, nullptr);
	}
}

bool UHealthComponent::HasAuthority() const
{
	const AActor* Owner = GetOwner();
	return Owner == nullptr || Owner->HasAuthority();
}

void UHealthComponent::BroadcastHealthChanged(float Delta)
{
	OnHealthChanged.Broadcast(CurrentHealth, MaxHealth, Delta);
}

void UHealthComponent::EnterDeath(AActor* Killer, AController* KillerController)
{
	// Вызывается только при переходе «жив -> мёртв»; повторная смерть не рассылается.
	if (bIsDead)
	{
		return;
	}

	bIsDead = true;
	UE_LOG(LogSaoHealth, Log, TEXT("%s died (killer=%s)"), *GetNameSafe(GetOwner()), *GetNameSafe(Killer));
	OnDeath.Broadcast(Killer, KillerController);
}