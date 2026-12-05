// Copyright Epic Games, Inc. All Rights Reserved.
//
// Единая точка входа урона и лечения (chokepoint).
//
// Зачем: вызовы урона были размазаны по оружию, мобам, кабану и пешке, и каждый
// сам решал, проверять ли авторитет и что делать с нулевым/отрицательным уроном.
// Теперь все пути идут через SaoDamage: правила авторитета и отсева живут здесь
// в одном месте, а поведение компонента здоровья не меняется.
//
// Сетевой контракт: урон/лечение применяются только на сервере. На клиенте
// функции просто возвращают 0 и ничего не делают — состояние приходит
// репликацией, как и раньше (см. UHealthComponent).

#pragma once

#include "CoreMinimal.h"

class AActor;
class AController;
class UHealthComponent;
struct FHitResult;

namespace SaoDamage
{
	/**
	 * Единственная точка входа урона. Порядок аргументов повторяет
	 * UGameplayStatics::ApplyDamage(DamagedActor, BaseDamage, EventInstigator, DamageCauser, DamageTypeClass):
	 * инстигатор третий, каузер четвёртый.
	 *
	 * Возвращает реально нанесённый урон (0, если вызов отклонён).
	 * HitInfo зарезервирован под будущую серверную валидацию попадания
	 * (сверка точки/нормали с серверной трассировкой) — сейчас не используется
	 * и на логику трассировки не влияет.
	 */
	SAO_VR_API float Apply(AActor* Target, float Amount, AController* Instigator = nullptr,
	                       AActor* Causer = nullptr, const FHitResult* HitInfo = nullptr);

	/**
	 * Урон напрямую в компонент (без AActor::TakeDamage). Сохраняет текущую
	 * семантику прямых вызовов: без хитмарок, VFX и прочих побочных эффектов
	 * TakeDamage. Авторитет проверяется, если у компонента есть владелец.
	 */
	SAO_VR_API float ApplyToComponent(UHealthComponent* Health, float Amount,
	                                  AActor* Causer = nullptr, AController* Instigator = nullptr);

	/** Лечение живого компонента. Возвращает реально восстановленное HP. */
	SAO_VR_API float HealToComponent(UHealthComponent* Health, float Amount);
}