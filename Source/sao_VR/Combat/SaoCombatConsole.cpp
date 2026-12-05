// Copyright Epic Games, Inc. All Rights Reserved.
//
// Консольные команды боевой модели и визуала меча (требование quizy: тесты без шлема).
//
// Почему FAutoConsoleCommand, а не UFUNCTION(Exec) на пешке: exec-команды на пешке
// зависят от того, кто именно обрабатывает строку (GEngine->Exec или
// Pawn->ProcessConsoleExec), и в PlaytestRig уже был случай, когда часть команд
// «молча не находилась». Зарегистрированная команда работает всегда.
//
// Формат строк намеренно машинно-читаемый: тесты PlaytestRig ищут подстроки
// [SaoCombat.SelfTest], [SaoCombat.TestHit], [SaoTrail.Status].

#include "Combat/SaoDamageModel.h"

#include "Combat/SaoBladeHitComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Health/HealthComponent.h"
#include "Misc/ConfigCacheIni.h"
#include "Net/SaoNet.h"
#include "Skills/SaoBladeTrailComponent.h"
#include "Skills/SaoScabbardActor.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoWeaponActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoCombatConsole, Log, All);

namespace
{
	UWorld* SaoGetGameWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}

		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if ((Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE) && Context.World())
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	ASaoWeaponActor* SaoGetPlayerWeapon()
	{
		UWorld* World = SaoGetGameWorld();
		if (!World)
		{
			return nullptr;
		}

		APlayerController* PC = SaoNet::GetLocalPlayerController(World);
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		USaoSkillComponent* Skills = Pawn ? Pawn->FindComponentByClass<USaoSkillComponent>() : nullptr;
		return Skills ? Skills->GetWeapon() : nullptr;
	}

	float SaoReadFloat(const TArray<FString>& Args, int32 Index, float Default)
	{
		return Args.IsValidIndex(Index) ? FCString::Atof(*Args[Index]) : Default;
	}

	void SaoCombatTestHit(const TArray<FString>& Args, UWorld* /*World*/)
	{
		if (Args.Num() < 3)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoCombat.TestHit] usage: SaoCombat.TestHit <speedMps> <coverageCm> <heightFraction> [baseDamage]"));
			return;
		}

		const float SpeedMps = SaoReadFloat(Args, 0, 0.0f);
		const float CoverageCm = SaoReadFloat(Args, 1, 0.0f);
		const float HeightFraction = SaoReadFloat(Args, 2, 0.5f);

		ASaoWeaponActor* Weapon = SaoGetPlayerWeapon();
		const float Base = Args.Num() >= 4 ? SaoReadFloat(Args, 3, 25.0f) : (Weapon ? Weapon->GetDamagePerHit() : 25.0f);

		// Диаметр тела тренировочной мишени по умолчанию: капсула r=30 см.
		const FSaoDamageBreakdown Breakdown = USaoDamageModel::Evaluate(Base, SpeedMps, CoverageCm, 60.0f, HeightFraction);

		UE_LOG(LogSaoCombatConsole, Display,
			TEXT("[SaoCombat.TestHit] requested=%.2f/%.2f/%.2f speed=%.2f coverage=%.2f zone=%s zoneMul=%.2f final=%.3f | %s"),
			SpeedMps,
			CoverageCm,
			HeightFraction,
			Breakdown.SpeedMultiplier,
			Breakdown.CoverageMultiplier,
			USaoDamageModel::ZoneToString(Breakdown.Zone),
			Breakdown.ZoneMultiplier,
			Breakdown.FinalDamage,
			*Breakdown.ToString());
	}

	bool SplitWeaponPreset(const FString& Value, FString& OutMeshPath, float& OutDamage)
	{
		FString Path;
		FString DamageText;
		if (!Value.Split(TEXT("|"), &Path, &DamageText))
		{
			return false;
		}
		OutMeshPath = Path.TrimStartAndEnd();
		OutDamage = FCString::Atof(*DamageText);
		return !OutMeshPath.IsEmpty();
	}

	void SaoWeaponsList(const TArray<FString>& /*Args*/, UWorld* /*World*/)
	{
		TArray<FString> Lines;
		GConfig->GetSection(TEXT("SaoVR.Weapons"), Lines, GGameIni);
		int32 Count = 0;
		for (const FString& Line : Lines)
		{
			FString Key;
			FString Value;
			if (!Line.Split(TEXT("="), &Key, &Value))
			{
				continue;
			}
			FString MeshPath;
			float Damage = 0.0f;
			if (SplitWeaponPreset(Value, MeshPath, Damage))
			{
				++Count;
				UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoWeapons] %s damage=%.1f mesh=%s"), *Key.TrimStartAndEnd(), Damage, *MeshPath);
			}
		}
		UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoWeapons.List] count=%d"), Count);
	}

	void SaoWeaponsEquip(const TArray<FString>& Args, UWorld* /*World*/)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoWeapons.Equip] usage: SaoWeapons.Equip <Name> (см. SaoWeapons.List)"));
			return;
		}

		TArray<FString> Lines;
		GConfig->GetSection(TEXT("SaoVR.Weapons"), Lines, GGameIni);

		const FString Wanted = Args[0];
		FString FoundValue;
		FString FoundName;
		for (const FString& Line : Lines)
		{
			FString Key;
			FString Value;
			if (!Line.Split(TEXT("="), &Key, &Value))
			{
				continue;
			}
			if (Key.TrimStartAndEnd().Equals(Wanted, ESearchCase::IgnoreCase))
			{
				FoundName = Key.TrimStartAndEnd();
				FoundValue = Value;
				break;
			}
		}

		if (FoundName.IsEmpty())
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoWeapons.Equip] name=%s ok=0 reason=not-found"), *Wanted);
			return;
		}

		FString MeshPath;
		float Damage = 0.0f;
		if (!SplitWeaponPreset(FoundValue, MeshPath, Damage))
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoWeapons.Equip] name=%s ok=0 reason=bad-preset"), *FoundName);
			return;
		}

		ASaoWeaponActor* Weapon = SaoGetPlayerWeapon();
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *MeshPath);
		if (!Weapon || !Mesh)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoWeapons.Equip] name=%s ok=0 reason=%s"),
				*FoundName, Weapon ? TEXT("mesh-not-found") : TEXT("weapon-none"));
			return;
		}

		Weapon->SetWeaponMesh(Mesh);
		Weapon->SetDamagePerHit(Damage);
		UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoWeapons.Equip] name=%s damage=%.1f mesh=%s ok=1"),
			*FoundName, Weapon->GetDamagePerHit(), *MeshPath);
	}

	void SaoTravelTo(const TArray<FString>& Args, UWorld* /*World*/)
	{
		if (Args.Num() < 3)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoTravel.To] usage: SaoTravel.To <X> <Y> <GroundZ> [yaw]"));
			return;
		}

		UWorld* World = SaoGetGameWorld();
		APlayerController* PC = SaoNet::GetLocalPlayerController(World);
		APawn* Player = PC ? PC->GetPawn() : nullptr;
		if (!Player)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoTravel.To] no-player"));
			return;
		}

		const float X = FCString::Atof(*Args[0]);
		const float Y = FCString::Atof(*Args[1]);
		const float GroundZ = FCString::Atof(*Args[2]);
		const float Yaw = Args.Num() >= 4 ? FCString::Atof(*Args[3]) : Player->GetActorRotation().Yaw;

		FVector Target(X, Y, GroundZ + Player->GetSimpleCollisionHalfHeight() + 4.0f);
		const FRotator Rotation(0.0f, Yaw, 0.0f);
		Player->SetActorLocationAndRotation(Target, Rotation, false, nullptr, ETeleportType::TeleportPhysics);

		UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoTravel.To] loc=(%.0f %.0f %.0f) yaw=%.0f"),
			Player->GetActorLocation().X, Player->GetActorLocation().Y, Player->GetActorLocation().Z,
			Player->GetActorRotation().Yaw);
	}

	void SaoCombatEquip(const TArray<FString>& Args, UWorld* /*World*/)
	{
		UWorld* World = SaoGetGameWorld();
		APlayerController* PC = SaoNet::GetLocalPlayerController(World);
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		USaoSkillComponent* Skills = Pawn ? Pawn->FindComponentByClass<USaoSkillComponent>() : nullptr;
		ASaoWeaponActor* Weapon = Skills ? Skills->GetWeapon() : nullptr;
		if (!Skills || !Weapon)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoCombat.Equip] weapon=none"));
			return;
		}

		if (Weapon->IsHeld())
		{
			// Перехват в другую руку: сначала отпускаем текущую (иначе Equip L
			// молча ничего не делает, когда меч уже в правой — проверено тестом).
			Weapon->ReleaseGrab();
		}
		if (ASaoScabbardActor* Scabbard = Skills->GetScabbard())
		{
			if (Scabbard->IsOccupied() || Scabbard->IsSheathing())
			{
				Scabbard->UnsheathWeapon(/*bPlaySound=*/false);
			}
		}

		const EControllerHand Hand = (Args.Num() > 0 && Args[0].StartsWith(TEXT("L"))) ? EControllerHand::Left : EControllerHand::Right;
		USceneComponent* HandComponent = Skills->GetHandController(Hand);
		const bool bGrabbed = HandComponent && Weapon->TryGrabWith(HandComponent, Hand);
		UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoCombat.Equip] hand=%s grabbed=%d"),
			Hand == EControllerHand::Left ? TEXT("Left") : TEXT("Right"), bGrabbed ? 1 : 0);
	}

	void SaoCombatStatus(const TArray<FString>& /*Args*/, UWorld* /*World*/)
	{
		const FSaoCombatSettings& Settings = USaoDamageModel::GetSettings();
		ASaoWeaponActor* Weapon = SaoGetPlayerWeapon();

		UE_LOG(LogSaoCombatConsole, Display,
			TEXT("[SaoCombat.Status] maxSpeed=%.1f m/s legs=%.2f body=%.2f head=%.2f legsTop=%.2f bodyTop=%.2f minCoverage=%.2f"),
			Settings.MaxSpeedMps, Settings.LegsMultiplier, Settings.BodyMultiplier, Settings.HeadMultiplier,
			Settings.LegsTopFraction, Settings.BodyTopFraction, Settings.MinCoverageMultiplier);

		if (!Weapon)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoCombat.Status] weapon=none"));
			return;
		}

		UE_LOG(LogSaoCombatConsole, Display,
			TEXT("[SaoCombat.Status] weapon=%s held=%d hand=%s baseDamage=%.1f ignition=%.2f color=(%.2f %.2f %.2f) tipSpeed=%.0f"),
			*GetNameSafe(Weapon), Weapon->IsHeld() ? 1 : 0,
			Weapon->GetHeldHand() == EControllerHand::Left ? TEXT("Left") : TEXT("Right"),
			Weapon->GetDamagePerHit(), Weapon->GetIgnition(),
			Weapon->GetIgnitionColor().R, Weapon->GetIgnitionColor().G, Weapon->GetIgnitionColor().B,
			Weapon->GetTipSpeed());

		if (const USaoBladeHitComponent* Hit = Weapon->GetBladeHit())
		{
			if (Hit->HasLastBreakdown())
			{
				UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoCombat.Status] lastHit=%s"), *Hit->GetLastBreakdown().ToString());
			}
			else
			{
				UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoCombat.Status] lastHit=none"));
			}
		}
	}

	void SaoCombatSelfTest(const TArray<FString>& /*Args*/, UWorld* /*World*/)
	{
		USaoDamageModel::ResetSettings();
		const FSaoCombatSettings& Settings = USaoDamageModel::GetSettings();

		int32 Pass = 0;
		int32 Fail = 0;
		auto Check = [&Pass, &Fail](const TCHAR* Name, bool bCondition, const FString& Detail)
		{
			if (bCondition)
			{
				++Pass;
				UE_LOG(LogSaoCombatConsole, Display, TEXT("  PASS  %s — %s"), Name, *Detail);
			}
			else
			{
				++Fail;
				UE_LOG(LogSaoCombatConsole, Error, TEXT("  FAIL  %s — %s"), Name, *Detail);
			}
		};

		const float Diameter = 60.0f;

		Check(TEXT("скорость 15 м/с = 1.0"), FMath::IsNearlyEqual(USaoDamageModel::ComputeSpeedMultiplier(15.0f, Settings), 1.0f, 0.001f),
			FString::Printf(TEXT("%.3f"), USaoDamageModel::ComputeSpeedMultiplier(15.0f, Settings)));
		Check(TEXT("скорость 7.5 м/с = 0.5"), FMath::IsNearlyEqual(USaoDamageModel::ComputeSpeedMultiplier(7.5f, Settings), 0.5f, 0.001f),
			FString::Printf(TEXT("%.3f"), USaoDamageModel::ComputeSpeedMultiplier(7.5f, Settings)));
		Check(TEXT("скорость 0 м/с = 0"), FMath::IsNearlyEqual(USaoDamageModel::ComputeSpeedMultiplier(0.0f, Settings), 0.0f, 0.001f),
			FString::Printf(TEXT("%.3f"), USaoDamageModel::ComputeSpeedMultiplier(0.0f, Settings)));
		Check(TEXT("выше 15 м/с не больше 1.0"), USaoDamageModel::ComputeSpeedMultiplier(30.0f, Settings) <= 1.0f,
			FString::Printf(TEXT("%.3f"), USaoDamageModel::ComputeSpeedMultiplier(30.0f, Settings)));

		Check(TEXT("ноги = 0.5"), FMath::IsNearlyEqual(USaoDamageModel::ZoneMultiplier(ESaoHitZone::Legs, Settings), 0.5f, 0.001f),
			FString::Printf(TEXT("%.3f"), USaoDamageModel::ZoneMultiplier(ESaoHitZone::Legs, Settings)));
		Check(TEXT("тело = 0.85"), FMath::IsNearlyEqual(USaoDamageModel::ZoneMultiplier(ESaoHitZone::Body, Settings), 0.85f, 0.001f),
			FString::Printf(TEXT("%.3f"), USaoDamageModel::ZoneMultiplier(ESaoHitZone::Body, Settings)));
		Check(TEXT("голова/шея/предплечье = 1.0"), FMath::IsNearlyEqual(USaoDamageModel::ZoneMultiplier(ESaoHitZone::Head, Settings), 1.0f, 0.001f),
			FString::Printf(TEXT("%.3f"), USaoDamageModel::ZoneMultiplier(ESaoHitZone::Head, Settings)));

		Check(TEXT("зона по высоте 0.2 = ноги"), USaoDamageModel::ZoneFromHeightFraction(0.2f, Settings) == ESaoHitZone::Legs,
			USaoDamageModel::ZoneToString(USaoDamageModel::ZoneFromHeightFraction(0.2f, Settings)));
		Check(TEXT("зона по высоте 0.6 = тело"), USaoDamageModel::ZoneFromHeightFraction(0.6f, Settings) == ESaoHitZone::Body,
			USaoDamageModel::ZoneToString(USaoDamageModel::ZoneFromHeightFraction(0.6f, Settings)));
		Check(TEXT("зона по высоте 0.95 = голова"), USaoDamageModel::ZoneFromHeightFraction(0.95f, Settings) == ESaoHitZone::Head,
			USaoDamageModel::ZoneToString(USaoDamageModel::ZoneFromHeightFraction(0.95f, Settings)));

		Check(TEXT("покрытие край-в-край = 1.0"), FMath::IsNearlyEqual(USaoDamageModel::ComputeCoverageMultiplier(Diameter, Diameter, Settings), 1.0f, 0.001f),
			FString::Printf(TEXT("%.3f"), USaoDamageModel::ComputeCoverageMultiplier(Diameter, Diameter, Settings)));
		Check(TEXT("нулевое покрытие = минимум"), FMath::IsNearlyEqual(USaoDamageModel::ComputeCoverageMultiplier(0.0f, Diameter, Settings), Settings.MinCoverageMultiplier, 0.001f),
			FString::Printf(TEXT("%.3f"), USaoDamageModel::ComputeCoverageMultiplier(0.0f, Diameter, Settings)));

		const FSaoDamageBreakdown Full = USaoDamageModel::Evaluate(25.0f, 15.0f, Diameter, Diameter, 0.95f);
		Check(TEXT("25 * 1 * 1 * 1 = 25"), FMath::IsNearlyEqual(Full.FinalDamage, 25.0f, 0.01f),
			FString::Printf(TEXT("%.3f"), Full.FinalDamage));

		const FSaoDamageBreakdown Half = USaoDamageModel::Evaluate(25.0f, 7.5f, Diameter * 0.5f, Diameter, 0.6f);
		Check(TEXT("25 * 0.5 * 0.5 * 0.85 = 5.3125"), FMath::IsNearlyEqual(Half.FinalDamage, 5.3125f, 0.01f),
			FString::Printf(TEXT("%.3f"), Half.FinalDamage));

		UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoCombat.SelfTest] PASS %d FAIL %d"), Pass, Fail);
	}

	void SaoTrailStatus(const TArray<FString>& /*Args*/, UWorld* /*World*/)
	{
		ASaoWeaponActor* Weapon = SaoGetPlayerWeapon();
		if (!Weapon || !Weapon->GetTrail())
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoTrail.Status] trail=none"));
			return;
		}

		USaoBladeTrailComponent* Trail = Weapon->GetTrail();
		UE_LOG(LogSaoCombatConsole, Display,
			TEXT("[SaoTrail.Status] samples=%d speed=%.0f threshold=%.0f lengthFraction=%.3f innerAlpha=%.3f emitting=%d vertices=%d bladeLength=%.1f"),
			Trail->GetNumSamples(), Trail->GetLastTipSpeed(), Trail->MinTipSpeed, Trail->LengthFraction,
			Trail->InnerEdgeAlpha, Trail->IsEmitting() ? 1 : 0, Trail->GetTrailVertexCount(),
			Weapon->GetBladeLength());
	}

	float TrailLengthFractionForLog(const ASaoWeaponActor* Weapon);

	void SaoTrailExtent(const TArray<FString>& /*Args*/, UWorld* /*World*/)
	{
		ASaoWeaponActor* Weapon = SaoGetPlayerWeapon();
		if (!Weapon || !Weapon->GetTrail())
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoTrail.Extent] trail=none"));
			return;
		}

		TArray<FVector> Vertices;
		Weapon->GetTrail()->GetTrailVerticesWorld(Vertices);

		const FVector Base = Weapon->GetBladeBaseWorld();
		const FVector Tip = Weapon->GetBladeTipWorld();
		const float BladeLength = static_cast<float>(FVector::Dist(Base, Tip));
		float NearestCm = -1.0f;
		float FarthestCm = -1.0f;
		for (const FVector& Vertex : Vertices)
		{
			if (Vertex.IsNearlyZero())
			{
				continue;
			}
			const float Distance = static_cast<float>(FVector::Dist(Base, Vertex));
			NearestCm = (NearestCm < 0.0f) ? Distance : FMath::Min(NearestCm, Distance);
			FarthestCm = FMath::Max(FarthestCm, Distance);
		}

		UE_LOG(LogSaoCombatConsole, Display,
			TEXT("[SaoTrail.Extent] blade=%.1f nearestCm=%.1f farthestCm=%.1f expectedNearest=%.1f fraction=%.3f"),
			BladeLength, NearestCm, FarthestCm, BladeLength * (1.0f - TrailLengthFractionForLog(Weapon)), TrailLengthFractionForLog(Weapon));
	}

	float TrailLengthFractionForLog(const ASaoWeaponActor* Weapon)
	{
		return Weapon && Weapon->GetTrail() ? Weapon->GetTrail()->LengthFraction : 0.0f;
	}

	void SaoLodStatus(const TArray<FString>& /*Args*/, UWorld* /*World*/)
	{
		float Scale = 1.0f;
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.StaticMeshLODDistanceScale")))
		{
			Scale = CVar->GetFloat();
		}
		UE_LOG(LogSaoCombatConsole, Display,
			TEXT("[SaoLod.Status] r.StaticMeshLODDistanceScale=%.4f baselineDistanceM=20.0 expectedDistanceM=%.2f"),
			Scale, Scale > 0.001f ? 20.0f / Scale : -1.0f);
	}

	void SaoCombatGlowSet(const TArray<FString>& Args, UWorld* /*World*/)
	{
		ASaoWeaponActor* Weapon = SaoGetPlayerWeapon();
		if (!Weapon)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoCombat.GlowSet] weapon=none"));
			return;
		}

		const FString Mode = Args.Num() > 0 ? Args[0].ToLower() : TEXT("off");
		if (Mode == TEXT("yellow"))
		{
			Weapon->SetIgnitionColor(FLinearColor(1.0f, 0.85f, 0.15f, 1.0f));
			Weapon->SetIgnition(1.0f);
		}
		else if (Mode == TEXT("blue"))
		{
			Weapon->SetIgnitionColor(FLinearColor(0.20f, 0.55f, 1.0f, 1.0f));
			Weapon->SetIgnition(1.0f);
		}
		else
		{
			Weapon->FadeIgnitionOut(1.0f);
		}

		const FLinearColor Color = Weapon->GetIgnitionColor();
		UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoCombat.GlowSet] mode=%s ignition=%.3f color=(%.3f %.3f %.3f)"),
			*Mode, Weapon->GetIgnition(), Color.R, Color.G, Color.B);
	}

	void SaoCombatGlow(const TArray<FString>& /*Args*/, UWorld* /*World*/)
	{
		ASaoWeaponActor* Weapon = SaoGetPlayerWeapon();
		if (!Weapon)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoCombat.Glow] weapon=none"));
			return;
		}

		const FLinearColor Color = Weapon->GetIgnitionColor();
		UE_LOG(LogSaoCombatConsole, Display,
			TEXT("[SaoCombat.Glow] ignition=%.3f color=(%.3f %.3f %.3f) hand=%s mesh=%s"),
			Weapon->GetIgnition(), Color.R, Color.G, Color.B,
			Weapon->GetHeldHand() == EControllerHand::Left ? TEXT("Left") : TEXT("Right"),
			Weapon->GetIgnition() > 0.001f ? TEXT("on") : TEXT("off"));
	}

	FAutoConsoleCommandWithWorldAndArgs GSaoWeaponsListCommand(
		TEXT("SaoWeapons.List"),
		TEXT("Список мечей из [SaoVR.Weapons]: имя, урон, путь меша"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoWeaponsList));

	FAutoConsoleCommandWithWorldAndArgs GSaoWeaponsEquipCommand(
		TEXT("SaoWeapons.Equip"),
		TEXT("Сменить меч по имени из [SaoVR.Weapons]: SaoWeapons.Equip <Name>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoWeaponsEquip));

	FAutoConsoleCommandWithWorldAndArgs GSaoTravelToCommand(
		TEXT("SaoTravel.To"),
		TEXT("Телепорт пешки для осмотра локации: SaoTravel.To <X> <Y> <GroundZ> [yaw]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoTravelTo));

	FAutoConsoleCommandWithWorldAndArgs GSaoCombatEquipCommand(
		TEXT("SaoCombat.Equip"),
		TEXT("Взять меч в руку без проверки дистанции (для тестов): SaoCombat.Equip [L|R]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoCombatEquip));

	FAutoConsoleCommandWithWorldAndArgs GSaoCombatTestHitCommand(
		TEXT("SaoCombat.TestHit"),
		TEXT("Посчитать урон модели: SaoCombat.TestHit <speedMps> <coverageCm> <heightFraction> [baseDamage]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoCombatTestHit));

	FAutoConsoleCommandWithWorldAndArgs GSaoCombatStatusCommand(
		TEXT("SaoCombat.Status"),
		TEXT("Показать настройки урона, оружие и последнее попадание"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoCombatStatus));

	FAutoConsoleCommandWithWorldAndArgs GSaoCombatSelfTestCommand(
		TEXT("SaoCombat.SelfTest"),
		TEXT("Самотест математики урона (скорость/покрытие/зоны)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoCombatSelfTest));

	FAutoConsoleCommandWithWorldAndArgs GSaoCombatGlowSetCommand(
		TEXT("SaoCombat.GlowSet"),
		TEXT("Включить свечение лезвия для проверки: SaoCombat.GlowSet yellow|blue|off"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoCombatGlowSet));

	FAutoConsoleCommandWithWorldAndArgs GSaoCombatGlowCommand(
		TEXT("SaoCombat.Glow"),
		TEXT("Состояние свечения лезвия (цвет/альфа/рука)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoCombatGlow));

	FAutoConsoleCommandWithWorldAndArgs GSaoTrailStatusCommand(
		TEXT("SaoTrail.Status"),
		TEXT("Состояние шлейфа меча (сэмплы/скорость/порог/доля клинка)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoTrailStatus));

	FAutoConsoleCommandWithWorldAndArgs GSaoTrailExtentCommand(
		TEXT("SaoTrail.Extent"),
		TEXT("Геометрия шлейфа относительно пятки и кончика клинка"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoTrailExtent));

	void SaoScabbardStatus(const TArray<FString>& /*Args*/, UWorld* /*World*/)
	{
		UWorld* World = SaoGetGameWorld();
		APlayerController* PC = SaoNet::GetLocalPlayerController(World);
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		USaoSkillComponent* Skills = Pawn ? Pawn->FindComponentByClass<USaoSkillComponent>() : nullptr;
		ASaoScabbardActor* Scabbard = Skills ? Skills->GetScabbard() : nullptr;
		ASaoWeaponActor* Weapon = Skills ? Skills->GetWeapon() : nullptr;
		if (!Scabbard)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoScabbard.Status] scabbard=none"));
			return;
		}

		const bool bInFunnel = Weapon && Scabbard->IsWeaponInFunnel(Weapon);
		const bool bHeld = Weapon && Weapon->IsHeld();
		UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoScabbard.Status] %s inFunnel=%d held=%d"),
			*Scabbard->GetStatusString(), bInFunnel ? 1 : 0, bHeld ? 1 : 0);
	}

	void SaoScabbardSheath(const TArray<FString>& Args, UWorld* /*World*/)
	{
		UWorld* World = SaoGetGameWorld();
		APlayerController* PC = SaoNet::GetLocalPlayerController(World);
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		USaoSkillComponent* Skills = Pawn ? Pawn->FindComponentByClass<USaoSkillComponent>() : nullptr;
		if (!Skills)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoScabbard.Sheath] ok=0 reason=no-skills"));
			return;
		}

		const bool bForce = Args.Num() > 0 && Args[0].Equals(TEXT("force"), ESearchCase::IgnoreCase);
		const bool bOk = Skills->TrySheathWeapon(bForce);
		UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoScabbard.Sheath] ok=%d force=%d"), bOk ? 1 : 0, bForce ? 1 : 0);
	}

	void SaoScabbardUnsheath(const TArray<FString>& Args, UWorld* /*World*/)
	{
		UWorld* World = SaoGetGameWorld();
		APlayerController* PC = SaoNet::GetLocalPlayerController(World);
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		USaoSkillComponent* Skills = Pawn ? Pawn->FindComponentByClass<USaoSkillComponent>() : nullptr;
		ASaoWeaponActor* Weapon = Skills ? Skills->GetWeapon() : nullptr;
		if (!Skills || !Weapon)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoScabbard.Unsheath] ok=0 reason=no-weapon"));
			return;
		}

		Skills->UnsheathWeapon(/*bPlaySound=*/true);
		const EControllerHand Hand = (Args.Num() > 0 && Args[0].StartsWith(TEXT("L"))) ? EControllerHand::Left : EControllerHand::Right;
		USceneComponent* HandComp = Skills->GetHandController(Hand);
		const bool bGrabbed = HandComp && Weapon->TryGrabWith(HandComp, Hand);
		UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoScabbard.Unsheath] ok=%d hand=%s"),
			bGrabbed ? 1 : 0, Hand == EControllerHand::Left ? TEXT("Left") : TEXT("Right"));
	}

	void SaoScabbardSelfTest(const TArray<FString>& /*Args*/, UWorld* /*World*/)
	{
		UWorld* World = SaoGetGameWorld();
		APlayerController* PC = SaoNet::GetLocalPlayerController(World);
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		USaoSkillComponent* Skills = Pawn ? Pawn->FindComponentByClass<USaoSkillComponent>() : nullptr;
		ASaoScabbardActor* Scabbard = Skills ? Skills->GetScabbard() : nullptr;
		ASaoWeaponActor* Weapon = Skills ? Skills->GetWeapon() : nullptr;

		int32 Pass = 0;
		int32 Fail = 0;
		auto Check = [&Pass, &Fail](const TCHAR* Name, bool bCond)
		{
			if (bCond)
			{
				++Pass;
				UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoScabbard.SelfTest] PASS: %s"), Name);
			}
			else
			{
				++Fail;
				UE_LOG(LogSaoCombatConsole, Error, TEXT("[SaoScabbard.SelfTest] FAIL: %s"), Name);
			}
		};

		Check(TEXT("scabbard-spawned"), Scabbard != nullptr && Weapon != nullptr);
		if (!Scabbard || !Weapon)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoScabbard.SelfTest] PASS %d FAIL %d"), Pass, Fail);
			return;
		}

		Check(TEXT("scabbard-mesh-loaded"), Scabbard->GetScabbardMesh() && Scabbard->GetScabbardMesh()->GetStaticMesh() != nullptr);
		Check(TEXT("scabbard-sound-loaded"), Scabbard->SheathSound != nullptr);

		Scabbard->UpdateBackAttachment();
		const FTransform PawnXform(FRotator(0.0f, Pawn->GetActorRotation().Yaw, 0.0f), Pawn->GetActorLocation());
		const FVector MouthLocal = PawnXform.InverseTransformPosition(Scabbard->GetMouthWorldLocation());
		Check(TEXT("scabbard-behind-right-shoulder"), MouthLocal.X < -5.0 && MouthLocal.Y > 5.0);

		// 1. Меч далеко спереди — воронка не должна принимать.
		if (Weapon->IsHeld())
		{
			Weapon->ReleaseGrab();
		}
		Scabbard->UnsheathWeapon(/*bPlaySound=*/false);
		const FVector FarFront = Pawn->GetActorLocation() + Pawn->GetActorForwardVector() * 150.0f;
		Weapon->PlaceAtRest(FTransform(FRotator::ZeroRotator, FarFront));
		Check(TEXT("funnel-rejects-far-sword"), !Scabbard->IsWeaponInFunnel(Weapon) && !Skills->TrySheathWeapon(false));

		// 2. Меч в воронке — принимается и идёт плавно (не телепорт).
		const FVector FunnelEntry = Scabbard->GetFunnelEntryWorldLocation();
		Weapon->PlaceAtRest(FTransform(FRotator(45.0f, 30.0f, 0.0f), FunnelEntry));
		Check(TEXT("funnel-accepts-near-mouth"), Scabbard->IsWeaponInFunnel(Weapon));

		const bool bStarted = Skills->TrySheathWeapon(false);
		Check(TEXT("sheath-started-smoothly"), bStarted && Scabbard->IsSheathing() && Scabbard->GetSheathProgress() < 0.5f);

		// 3. Шаг тика двигает меч по воронке, а не телепортирует мгновенно.
		Scabbard->Tick(0.15f);
		const float MidProgress = Scabbard->GetSheathProgress();
		Check(TEXT("sheath-interpolates-midway"), Scabbard->IsSheathing() && MidProgress > 0.1f && MidProgress < 0.95f);

		// 4. Завершение захода: меч прикреплён к ножнам, физика выключена.
		Scabbard->Tick(0.60f);
		Check(TEXT("sheath-finished-occupied"), !Scabbard->IsSheathing() && Scabbard->IsOccupied()
			&& Weapon->GetAttachParentActor() == Scabbard && !Weapon->IsFreePhysics());

		// 5. Зона хвата за правым плечом и доставание меча.
		Check(TEXT("grab-zone-covers-hilt"), Scabbard->IsHandInGrabZone(Scabbard->GetGrabAnchorWorldLocation()));
		Skills->UnsheathWeapon(/*bPlaySound=*/false);
		USceneComponent* RightHand = Skills->GetHandController(EControllerHand::Right);
		const bool bDrawn = RightHand && Weapon->TryGrabWith(RightHand, EControllerHand::Right);
		Check(TEXT("unsheath-and-grab-ok"), bDrawn && !Scabbard->IsOccupied() && Weapon->IsHeld());

		// Возвращаем меч на место после теста.
		if (Weapon->IsHeld())
		{
			Weapon->ReleaseGrab();
		}
		Skills->PlaceWeaponAtRest();

		UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoScabbard.SelfTest] PASS %d FAIL %d"), Pass, Fail);
	}

	void SaoWeaponStatus(const TArray<FString>& /*Args*/, UWorld* /*World*/)
	{
		ASaoWeaponActor* Weapon = SaoGetPlayerWeapon();
		if (!Weapon)
		{
			UE_LOG(LogSaoCombatConsole, Display, TEXT("[SaoWeapon.Status] weapon=none"));
			return;
		}

		const UStaticMeshComponent* MeshComp = Weapon->GetWeaponMesh();
		const UStaticMesh* Mesh = MeshComp ? MeshComp->GetStaticMesh() : nullptr;
		const FVector Base = Weapon->GetBladeBaseWorld();
		const FVector Tip = Weapon->GetBladeTipWorld();
		const FVector Loc = MeshComp ? MeshComp->GetComponentLocation() : Weapon->GetActorLocation();
		const FRotator Rot = MeshComp ? MeshComp->GetComponentRotation() : Weapon->GetActorRotation();

		UE_LOG(LogSaoCombatConsole, Display,
			TEXT("[SaoWeapon.Status] mesh=%s massKg=%.2f held=%d freePhysics=%d weight=%d lagCm=%.2f blockActor=%s blockCm=%.2f enemyActor=%s enemyDragCm=%.2f hitFeedback=%d vibrating=%d loc=(%.1f %.1f %.1f) rot=(%.1f %.1f %.1f) base=(%.1f %.1f %.1f) tip=(%.1f %.1f %.1f)"),
			Mesh ? *Mesh->GetName() : TEXT("none"),
			Weapon->GetHeldMassKg(),
			Weapon->IsHeld() ? 1 : 0,
			Weapon->IsFreePhysics() ? 1 : 0,
			Weapon->IsHeldWeightEnabled() ? 1 : 0,
			Weapon->GetHeldLagCm(),
			Weapon->GetLastHeldBlockActor().IsEmpty() ? TEXT("none") : *Weapon->GetLastHeldBlockActor(),
			Weapon->GetLastHeldBlockCm(),
			Weapon->GetLastHeldEnemyActor().IsEmpty() ? TEXT("none") : *Weapon->GetLastHeldEnemyActor(),
			Weapon->GetLastHeldEnemyDragCm(),
			Weapon->GetHitFeedbackCount(),
			Weapon->IsHitVibrating() ? 1 : 0,
			Loc.X, Loc.Y, Loc.Z,
			Rot.Pitch, Rot.Yaw, Rot.Roll,
			Base.X, Base.Y, Base.Z,
			Tip.X, Tip.Y, Tip.Z);
	}

	FAutoConsoleCommandWithWorldAndArgs GSaoLodStatusCommand(
		TEXT("SaoLod.Status"),
		TEXT("Дистанция переключения LOD1 (через r.StaticMeshLODDistanceScale)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoLodStatus));

	FAutoConsoleCommandWithWorldAndArgs GSaoScabbardStatusCommand(
		TEXT("SaoScabbard.Status"),
		TEXT("Состояние ножен на спине (занятость/воронка/позиция)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoScabbardStatus));

	FAutoConsoleCommandWithWorldAndArgs GSaoScabbardSheathCommand(
		TEXT("SaoScabbard.Sheath"),
		TEXT("Убрать меч в ножны (SaoScabbard.Sheath [force])"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoScabbardSheath));

	FAutoConsoleCommandWithWorldAndArgs GSaoScabbardUnsheathCommand(
		TEXT("SaoScabbard.Unsheath"),
		TEXT("Достать меч из ножен в руку: SaoScabbard.Unsheath [L|R]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoScabbardUnsheath));

	FAutoConsoleCommandWithWorldAndArgs GSaoScabbardSelfTestCommand(
		TEXT("SaoScabbard.SelfTest"),
		TEXT("Самотест ножен, воронки и плавного убирания/доставания меча"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoScabbardSelfTest));

	FAutoConsoleCommandWithWorldAndArgs GSaoWeaponStatusCommand(
		TEXT("SaoWeapon.Status"),
		TEXT("Состояние меча: меш, масса, вес в руке, столкновения с миром/врагами, вибрация"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoWeaponStatus));
}