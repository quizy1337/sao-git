// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/SaoPlayerDeathComponent.h"

#include "Audio/SaoAudioSubsystem.h"
#include "Boar/SaoDeathShards.h"
#include "Combat/SaoBladeHitComponent.h"
#include "Components/CapsuleComponent.h"
#include "Effects/SaoWindEffectComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "Health/HealthComponent.h"
#include "Menu/SaoVRMenuComponent.h"
#include "SaoVRLog.h"
#include "Skills/SaoMotionSlotComponent.h"
#include "Skills/SaoScabbardActor.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoWeaponActor.h"
#include "VR/SaoVRHandsComponent.h"
#include "VRPlayerPawn.h"

USaoPlayerDeathComponent::USaoPlayerDeathComponent()
{
	// Кадровой работы у смерти нет: и смерть, и оживление — события здоровья,
	// а осколки тикают сами в ASaoDeathShards. Тик компонента был бы чистыми
	// накладными расходами в VR, где бюджет кадра важнее всего.
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void USaoPlayerDeathComponent::Init(AVRPlayerPawn* InPawn)
{
	// Идемпотентно: пешка зовёт Init из BeginPlay, но тот же Init может прийти
	// повторно (повторный BeginPlay после Live Coding, ручной вызов из QA-кода).
	if (!InPawn)
	{
		return;
	}
	Pawn = InPawn;

	// Прогреваем Niagara-ассет осколков заранее вне кадра смерти.
	ASaoDeathShards::PreloadSystem();

	// Подписка переехала из AVRPlayerPawn::BeginPlay (там она висела на пешке).
	// Смерть и оживление — ответственность этого компонента, значит и подписка
	// его: пешке больше не нужны HandleHealthDeath/HandleHealthChanged.
	// AddUniqueDynamic сам по себе идемпотентен, поэтому повторный Init дублей
	// подписки не создаст — ни в делегате, ни в логе.
	if (UHealthComponent* Health = Pawn->GetHealthComponent())
	{
		Health->OnDeath.AddUniqueDynamic(this, &USaoPlayerDeathComponent::HandleHealthDeath);
		// Оживление возвращает управление — иначе после отладочной смерти
		// (SaoHpDamage 200 -> SaoHpSet 100) игрок навсегда остался бы без ввода.
		Health->OnHealthChanged.AddUniqueDynamic(this, &USaoPlayerDeathComponent::HandleHealthChanged);
	}
	else
	{
		// Молчать нельзя: без подписки смерти не будет вообще, и «не работает»
		// потом ищут наугад по всей пешке.
		UE_LOG(LogSaoVR, Warning, TEXT("death: pawn has no UHealthComponent at Init - death/revive disabled"));
	}
}

void USaoPlayerDeathComponent::HandleHealthDeath(AActor* Killer, AController* KillerController)
{
	// РЈ РїРµС€РєРё РґРѕ СЌС‚РѕР№ Р·Р°РґР°С‡Рё СЃРјРµСЂС‚Рё РЅРµ Р±С‹Р»Рѕ вЂ” С‚РѕР»СЊРєРѕ Р»РѕРі. РўРµРїРµСЂСЊ OnDeath Р·Р°РїСѓСЃРєР°РµС‚
	// РїСЂРµР·РµРЅС‚Р°С†РёСЋ СЂР°СЃРїР°РґР° (РєР°Рє Сѓ РјРѕР±Р°), РЅРѕ Р±РµР· РґСѓР±Р»РµР№: СЃРѕР±С‹С‚РёРµ РјРѕР¶РµС‚ РїСЂРёР№С‚Рё
	// Рё СЃ СЃРµС‚РµРІС‹Рј OnRep, Рё РѕС‚ РїРѕРІС‚РѕСЂРЅРѕРіРѕ ApplyDamage.
	UE_LOG(LogSaoVR, Warning, TEXT("VR pawn: player died (killer=%s, controller=%s)"),
		*GetNameSafe(Killer), *GetNameSafe(KillerController));

	ApplyPlayerDeath(Killer);
}

void USaoPlayerDeathComponent::HandleHealthChanged(float NewHealth, float /*MaxHealth*/, float /*Delta*/)
{
	// РћР¶РёРІР»РµРЅРёРµ (Revive/ResetHealth/SaoHpSet) РІРѕР·РІСЂР°С‰Р°РµС‚ СѓРїСЂР°РІР»РµРЅРёРµ. РЎР°РјР° СЃРјРµСЂС‚СЊ
	// РѕР±СЂР°Р±Р°С‚С‹РІР°РµС‚СЃСЏ РІ HandleHealthDeath, Р·РґРµСЃСЊ вЂ” С‚РѕР»СЊРєРѕ РѕР±СЂР°С‚РЅС‹Р№ РїСѓС‚СЊ.
	if (bPlayerDead && NewHealth > 0.0f)
	{
		RestoreAfterDeath();
	}
}

void USaoPlayerDeathComponent::ApplyPlayerDeath(AActor* Killer)
{
	// Публичный вход могут позвать до Init (отладка из консоли, чужой актор) —
	// тогда пешки ещё нет, и делать нечего.
	if (!Pawn)
	{
		return;
	}

	// РРґРµРјРїРѕС‚РµРЅС‚РЅРѕ: OnDeath РјРѕР¶РµС‚ РїСЂРёР№С‚Рё РїРѕРІС‚РѕСЂРЅРѕ (СЃРµС‚СЊ/РїРѕРІС‚РѕСЂРЅС‹Р№ СѓСЂРѕРЅ).
	if (bPlayerDead)
	{
		return;
	}
	bPlayerDead = true;

	// Р’РµС‚РµСЂ Р±РѕР»СЊС€Рµ РЅРµ В«РґСѓРµС‚В»: С†РµР»СЊ 0, РіР°СЃРЅРµС‚ Р·Р° FadeSeconds, Р±РµР· РјРіРЅРѕРІРµРЅРЅРѕРіРѕ С‰РµР»С‡РєР°.
	if (USaoWindEffectComponent* Wind = Pawn->GetWindEffect())
	{
		Wind->SetWindIntensity(0.0f);
	}

	// 1) РћСЃРєРѕР»РєРё вЂ” РІ РѕР±СЉС‘РјРµ РєР°РїСЃСѓР»С‹ Рё Р”Рћ СЃРєСЂС‹С‚РёСЏ СЂСѓРє: РѕР±СЉС‘Рј Р±РµСЂС‘Рј РїРѕ РєРѕРјРїРѕРЅРµРЅС‚Сѓ
	//    РєР°РїСЃСѓР»С‹, Р° РЅРµ РїРѕ bounds Р°РєС‚РѕСЂР° (РІ bounds РїРѕРїР°Р»Рё Р±С‹ РјРµС€Рё РєРёСЃС‚РµР№, Рё РѕР±Р»Р°РєРѕ
	//    РѕСЃРєРѕР»РєРѕРІ СѓРµС…Р°Р»Рѕ Р±С‹ РІ СЃС‚РѕСЂРѕРЅСѓ РѕС‚ С‚РµР»Р°).
	if (UWorld* World = GetWorld())
	{
		// Капсула и мировая позиция — публичный API пешки (ACharacter), а не её
		// внутренние поля: компонент смерти не знает, как пешка устроена внутри.
		const UCapsuleComponent* Capsule = Pawn->GetCapsuleComponent();
		// Р¦РµРЅС‚СЂ РѕР±Р»Р°РєР° СЃРјРµС‰С‘РЅ РЅР° 20 СЃРј РІРЅРёР·, РІС‹СЃРѕС‚Р° РѕРіСЂР°РЅРёС‡РµРЅР° 60 СЃРј: РѕСЃРєРѕР»РєРё РЅРµ
		// СЂРѕР¶РґР°СЋС‚СЃСЏ Сѓ СЃР°РјС‹С… РіР»Р°Р· (РєСЂРёС‚РёРє РєРѕРјС„РѕСЂС‚Р°: 9-СЃРј РѕСЃРєРѕР»РєРё РІ 10-30 СЃРј РѕС‚ Р»РёС†Р°).
		const FVector Center = Capsule
			? Capsule->GetComponentLocation() - FVector(0.0f, 0.0f, 20.0f)
			: Pawn->GetActorLocation() - FVector(0.0f, 0.0f, 20.0f);
		const FVector Extent = Capsule
			? FVector(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleRadius(),
				FMath::Min(Capsule->GetScaledCapsuleHalfHeight(), 60.0f))
			: FVector(34.0f, 34.0f, 60.0f);
		const FBox Bounds = FBox::BuildAABB(Center, Extent);

		FActorSpawnParameters SpawnParams;
		// Owner — пешка, а не компонент: в пешке здесь стоял this (то есть пешка),
		// и цепочка владельцев осколков не должна измениться от переноса кода.
		SpawnParams.Owner = Pawn;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		ASaoDeathShards* Shards = World->SpawnActor<ASaoDeathShards>(
			ASaoDeathShards::StaticClass(), Center, FRotator::ZeroRotator, SpawnParams);
		if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
		{
			Audio->PlaySfx(ESaoSound::PlayerShatter, 1.0f, 0.03f);
		}
		if (Shards)
		{
			// Р¦РІРµС‚ С‡РёС‚Р°РµС‚СЃСЏ РІ InitShards РїСЂРё СЃРѕР·РґР°РЅРёРё MID вЂ” Р·Р°РґР°С‘Рј Р”Рћ РёРЅРёС†РёР°Р»РёР·Р°С†РёРё.
			Shards->ShardColor = PlayerDeathShardColor;
			Shards->ShardEdgeColor = PlayerDeathShardEdgeColor;
			Shards->InitShards(Bounds, PlayerDeathShardCount, PlayerDeathShardLifeSeconds);

			UE_LOG(LogSaoVR, Log, TEXT("effects: player death shards spawned (count=%d, life=%.2f s, killer=%s)"),
				PlayerDeathShardCount, PlayerDeathShardLifeSeconds, *GetNameSafe(Killer));
		}
		else
		{
			UE_LOG(LogSaoVR, Warning, TEXT("effects: РЅРµ СѓРґР°Р»РѕСЃСЊ Р·Р°СЃРїР°РІРЅРёС‚СЊ ASaoDeathShards РґР»СЏ РёРіСЂРѕРєР°"));
		}
	}

	// Скиллы нужны дважды: оружие (спрятать) и тик сенсора слотов (заглушить).
	USaoSkillComponent* Skills = Pawn->GetSkillComponent();

	// 2) Р СѓРєРё Рё РѕСЂСѓР¶РёРµ РёСЃС‡РµР·Р°СЋС‚ РІРјРµСЃС‚Рµ СЃ С‚РµР»РѕРј (РІ SAO РёРіСЂРѕРє/РјРѕР± СЂР°СЃСЃС‹РїР°РµС‚СЃСЏ С†РµР»РёРєРѕРј).
	// Две кисти теперь за видимость рук: пропагация на детей (кисть +
	// PoseableMesh) остаётся у него — раньше здесь было SetVisibility(false, true) на каждый меш.
	if (USaoVRHandsComponent* Hands = Pawn->GetHands())
	{
		Hands->SetHandsVisible(false);
	}

	if (Skills)
	{
		if (ASaoWeaponActor* Weapon = Skills->GetWeapon())
		{
			Weapon->SetActorHiddenInGame(true);
			Weapon->SetActorTickEnabled(false);
			// РЎРІРёРї-РєРѕРјРїРѕРЅРµРЅС‚ С‚РёРєР°РµС‚ СЃР°Рј: Р±РµР· СЌС‚РѕРіРѕ РјС‘СЂС‚РІС‹Р№ РёРіСЂРѕРє РЅРµРІРёРґРёРјС‹Рј РјРµС‡РѕРј
			// РїСЂРѕРґРѕР»Р¶Р°Р» Р±С‹ РЅР°РЅРѕСЃРёС‚СЊ СѓСЂРѕРЅ (РЅР°С€С‘Р» СЂРµРІСЊСЋРµСЂ, HIGH).
			if (USaoBladeHitComponent* BladeHit = Weapon->GetBladeHit())
			{
				BladeHit->SetComponentTickEnabled(false);
			}
		}
		if (ASaoScabbardActor* Scabbard = Skills->GetScabbard())
		{
			Scabbard->SetActorHiddenInGame(true);
			Scabbard->SetActorTickEnabled(false);
		}
	}

	// 3) Р’РІРѕРґ Рё РґРІРёР¶РµРЅРёРµ: РЅРё С…РѕРґСЊР±С‹, РЅРё РјРµРЅСЋ, РЅРё СЃРєРёР»Р»РѕРІ. РљР°РјРµСЂСѓ РЅРµ С‚СЂРѕРіР°РµРј вЂ”
	//    HMD РѕСЃС‚Р°С‘С‚СЃСЏ Сѓ РёРіСЂРѕРєР°, РёРЅР°С‡Рµ СЃРјРµСЂС‚СЊ РІ VR С‡РёС‚Р°РµС‚СЃСЏ РєР°Рє РїРѕР»РѕРјРєР° С‚СЂРµРєРёРЅРіР°.
	// Вместо DisableInput(PlayerController) у актора ввод глушит сама пешка:
	// SetPlayerInputEnabled — её публичный способ снять ввод, не глуша актор целиком.
	// РЎС‚РёРє РјРѕРі РѕСЃС‚Р°С‚СЊСЃСЏ РѕС‚РєР»РѕРЅС‘РЅРЅС‹Рј РІ РјРѕРјРµРЅС‚ СЃРјРµСЂС‚Рё: Enhanced Input Р±РѕР»СЊС€Рµ РЅРµ РїСЂРёРґС‘С‚
	// (InputComponent СЃРЅСЏС‚), Рё Р±РµР· СЃР±СЂРѕСЃР° РїРµС€РєР° РїРѕСЃР»Рµ РѕР¶РёРІР»РµРЅРёСЏ РїРѕРµС…Р°Р»Р° Р±С‹ СЃР°РјР°.
	// Сброс трёх осей стиков и флагов грип/триггера меню живёт внутри
	// Pawn->SetPlayerInputEnabled(false) (значения стиков теперь в USaoVRInputComponent).
	Pawn->SetPlayerInputEnabled(false);

	// РЎРµРЅСЃРѕСЂ СЃР»РѕС‚РѕРІ Рё РІС‹РґР°С‡Сѓ СЃРїРѕСЃРѕР±РЅРѕСЃС‚РµР№ РіР»СѓС€РёРј РѕС‚РґРµР»СЊРЅРѕ: РѕРЅРё С‚РёРєР°СЋС‚ СЃР°РјРё Рё
	// С„РёР·РёС‡РµСЃРєРёРј РІР·РјР°С…РѕРј РєР»РёРЅРєР° РјРѕРіР»Рё Р±С‹ Р·Р°РїСѓСЃС‚РёС‚СЊ РІС‹РїР°Рґ СѓР¶Рµ РїРѕСЃР»Рµ СЃРјРµСЂС‚Рё.
	if (Skills)
	{
		Skills->SetComponentTickEnabled(false);
	}
	// Сенсор слотов берём у самой пешки, как в оригинале: Skills->GetMotionSlots()
	// пуст, пока InitializeSkills не прошла, и тогда сенсор не заглох бы.
	if (USaoMotionSlotComponent* Slots = Pawn->GetMotionSlots())
	{
		Slots->SetComponentTickEnabled(false);
	}
	if (UCharacterMovementComponent* Move = Pawn->GetCharacterMovement())
	{
		Move->StopMovementImmediately();
		Move->DisableMovement();
	}

	if (USaoVRMenuComponent* Menu = Pawn->GetMenu())
	{
		if (Menu->IsMenuVisible())
		{
			Menu->CloseMenu(TEXT("player death"));
		}
	}

	UE_LOG(LogSaoVR, Warning, TEXT("effects: player death presentation applied (dead=1)"));
}

void USaoPlayerDeathComponent::RestoreAfterDeath()
{
	if (!Pawn)
	{
		return;
	}

	if (!bPlayerDead)
	{
		return;
	}
	bPlayerDead = false;

	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(this))
	{
		Audio->PlaySfx(ESaoSound::Revive, 0.9f, 0.02f);
	}

	if (USaoVRHandsComponent* Hands = Pawn->GetHands())
	{
		Hands->SetHandsVisible(true);
	}

	USaoSkillComponent* Skills = Pawn->GetSkillComponent();
	if (Skills)
	{
		if (ASaoWeaponActor* Weapon = Skills->GetWeapon())
		{
			Weapon->SetActorHiddenInGame(false);
			Weapon->SetActorTickEnabled(true);
			if (USaoBladeHitComponent* BladeHit = Weapon->GetBladeHit())
			{
				BladeHit->SetComponentTickEnabled(true);
			}
		}
		if (ASaoScabbardActor* Scabbard = Skills->GetScabbard())
		{
			Scabbard->SetActorHiddenInGame(false);
			Scabbard->SetActorTickEnabled(true);
		}
	}

	Pawn->SetPlayerInputEnabled(true);

	if (Skills)
	{
		Skills->SetComponentTickEnabled(true);
	}
	if (USaoMotionSlotComponent* Slots = Pawn->GetMotionSlots())
	{
		Slots->SetComponentTickEnabled(true);
	}
	if (UCharacterMovementComponent* Move = Pawn->GetCharacterMovement())
	{
		Move->SetMovementMode(MOVE_Walking);
	}

	UE_LOG(LogSaoVR, Log, TEXT("effects: player restored after death (dead=0)"));
}