// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoSkillSelfTestComponent.h"

#include "AbilitySystemComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Skills/SaoBladeTrailComponent.h"
#include "Skills/SaoMotionSlotComponent.h"
#include "Skills/SaoSkillComponent.h"
#include "Skills/SaoSkillTags.h"
#include "Skills/SaoSkillTypes.h"
#include "Skills/SaoWeaponActor.h"
#include "VR/SaoVRHandsComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoSkillsTest, Log, All);

namespace
{
	constexpr float GSetupDelay = 0.3f;
	constexpr float GArmedTimeout = 3.0f;
	constexpr float GSlowExitDuration = 0.65f;
	constexpr float GSlowExitSpeed = 90.0f;
	constexpr float GFastSwingJumpCm = 80.0f;
	constexpr float GDashTimeout = 1.5f;
	constexpr float GDashProbeDistance = 600.0f;
	constexpr float GSlotDwellTime = 0.15f;
	constexpr float GSlotParkForwardCm = 120.0f;
	constexpr float GSlotParkHeightCm = 135.0f;
	constexpr float GSlotToleranceCm = 0.15f;
}

USaoSkillSelfTestComponent::USaoSkillSelfTestComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void USaoSkillSelfTestComponent::Start()
{
	AActor* Owner = GetOwner();
	Skills = Owner ? Owner->FindComponentByClass<USaoSkillComponent>() : nullptr;
	Slots = Owner ? Owner->FindComponentByClass<USaoMotionSlotComponent>() : nullptr;
	Character = Cast<ACharacter>(Owner);
	Weapon = Skills.IsValid() ? Skills->GetWeapon() : nullptr;

	UE_LOG(LogSaoSkillsTest, Log, TEXT("[SELFTEST] ===== старт: скиллы %s, слоты %s, оружие %s ====="),
		Skills.IsValid() ? TEXT("ok") : TEXT("НЕТ"),
		Slots.IsValid() ? TEXT("ok") : TEXT("НЕТ"),
		Weapon.IsValid() ? TEXT("ok") : TEXT("НЕТ"));

	if (!Skills.IsValid() || !Slots.IsValid() || !Weapon.IsValid() || !Character.IsValid())
	{
		Check(false, TEXT("все компоненты на месте"), TEXT("нет скиллов/слотов/оружия/персонажа"));
		Finish();
		return;
	}

	SetStep(ESaoSelfTestStep::WaitSetup);

	if (!Weapon->IsHeld())
	{
		const bool bGrabbed = Weapon->TryGrabWith(
			Skills->GetHandController(EControllerHand::Right), EControllerHand::Right);
		Check(bGrabbed, TEXT("меч взят в руку для теста"));
	}
}

void USaoSkillSelfTestComponent::SetStep(ESaoSelfTestStep NewStep)
{
	Step = NewStep;
	StepTime = 0.0f;
}

void USaoSkillSelfTestComponent::SetSyntheticTrigger(bool bPressed)
{
	const float Alpha = bPressed ? 1.0f : 0.0f;
	if (AActor* Owner = GetOwner())
	{
		if (USaoVRHandsComponent* Hands = Owner->FindComponentByClass<USaoVRHandsComponent>())
		{
			const EControllerHand Hand = (Weapon.IsValid() && Weapon->IsHeld())
				? Weapon->GetHeldHand()
				: EControllerHand::Right;
			Hands->SetIndexCurl(Hand, Alpha);
			return;
		}
	}

	if (USaoMotionSlotComponent* SlotComp = Slots.Get())
	{
		SlotComp->SetTriggerOverride(true, Alpha);
	}
}

int32 USaoSkillSelfTestComponent::FindSlotIndexBySkill(uint8 SkillEnumValue) const
{
	const USaoMotionSlotComponent* SlotComp = Slots.Get();
	if (!SlotComp)
	{
		return 0;
	}

	for (int32 Index = 0; Index < SlotComp->Slots.Num(); ++Index)
	{
		if (static_cast<uint8>(SlotComp->Slots[Index].Skill) == SkillEnumValue)
		{
			return Index;
		}
	}
	return 0;
}

void USaoSkillSelfTestComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (Step == ESaoSelfTestStep::Done)
	{
		return;
	}

	StepTime += DeltaTime;

	USaoMotionSlotComponent* SlotComp = Slots.Get();
	ASaoWeaponActor* WeaponActor = Weapon.Get();

	if (!SlotComp || !WeaponActor || !Character.IsValid())
	{
		Check(false, TEXT("система жива"), TEXT("компонент/оружие/персонаж пропали по ходу теста"));
		Finish();
		return;
	}

	switch (Step)
	{
	case ESaoSelfTestStep::WaitSetup:
	{
		if (StepTime < GSetupDelay)
		{
			break;
		}

		WeaponRestLocation = WeaponActor->GetWeaponMesh()->GetRelativeLocation();
		CheckSlotsGeometry();

		if (SlotComp->Slots.Num() == 0)
		{
			Check(false, TEXT("есть хотя бы один motion-слот"));
			Finish();
			break;
		}

		LungeTestSlotIndex = FindSlotIndexBySkill(static_cast<uint8>(ESaoSlotSkill::Lunge));
		CrossTestSlotIndex = FindSlotIndexBySkill(static_cast<uint8>(ESaoSlotSkill::CrossStrike));

		// Проверка 1: вход в слот БЕЗ зажатого курка не должен начинать заряд.
		SetSyntheticTrigger(false);
		RecomputeSlotCenter(LungeTestSlotIndex);
		MoveWeaponAnchorTo(SlotCenterWorld);
		SetStep(ESaoSelfTestStep::TriggerGateBlockedCheck);
		break;
	}

	case ESaoSelfTestStep::TriggerGateBlockedCheck:
	{
		if (StepTime < GSlotDwellTime)
		{
			break;
		}

		const FSaoMotionSlotState& State = SlotComp->GetState();
		Check(State.bPendingTriggerGate && !State.bInside && !IsCharging(),
			TEXT("без зажатого курка заряд в слоте НЕ начинается"),
			FString::Printf(TEXT("pending=%d inside=%d charging=%d trigger=%.2f"),
				State.bPendingTriggerGate ? 1 : 0, State.bInside ? 1 : 0, IsCharging() ? 1 : 0, State.TriggerAlpha));

		// Проверка 2: дожим курка внутри слота немедленно активирует слот и заряд.
		SetSyntheticTrigger(true);
		SetStep(ESaoSelfTestStep::TriggerGateUnblockCheck);
		break;
	}

	case ESaoSelfTestStep::TriggerGateUnblockCheck:
	{
		if (StepTime < GSlotDwellTime)
		{
			break;
		}

		const FSaoMotionSlotState& State = SlotComp->GetState();
		Check(State.bInside && !State.bPendingTriggerGate && IsCharging(),
			TEXT("дожим курка внутри слота запускает заряд"),
			FString::Printf(TEXT("inside=%d pending=%d charging=%d trigger=%.2f"),
				State.bInside ? 1 : 0, State.bPendingTriggerGate ? 1 : 0, IsCharging() ? 1 : 0, State.TriggerAlpha));

		// Паркуем и обходим все 4 слота по очереди.
		TourSlotIndex = 0;
		MoveWeaponAnchorTo(GetSlotParkPointWorld());
		SetStep(ESaoSelfTestStep::SlotsTourMoveIn);
		break;
	}

	case ESaoSelfTestStep::SlotsTourMoveIn:
	{
		if (StepTime < GSlotDwellTime)
		{
			break;
		}

		RecomputeSlotCenter(TourSlotIndex);
		MoveWeaponAnchorTo(SlotCenterWorld);
		SetStep(ESaoSelfTestStep::SlotsTourCheckIn);
		break;
	}

	case ESaoSelfTestStep::SlotsTourCheckIn:
	{
		if (StepTime < GSlotDwellTime)
		{
			break;
		}

		const FSaoMotionSlotState& State = SlotComp->GetState();
		const FName SlotName = SlotComp->Slots[TourSlotIndex].SlotName;

		Check(State.bInside && State.SlotIndex == TourSlotIndex,
			FString::Printf(TEXT("слот '%s': вход с зажатым курком"), *SlotName.ToString()),
			FString::Printf(TEXT("bInside=%d, SlotIndex=%d, имя='%s'"),
				State.bInside ? 1 : 0, State.SlotIndex, *State.SlotName.ToString()));

		MoveWeaponAnchorTo(GetSlotParkPointWorld());
		SetStep(ESaoSelfTestStep::SlotsTourCheckOut);
		break;
	}

	case ESaoSelfTestStep::SlotsTourCheckOut:
	{
		if (StepTime < GSlotDwellTime)
		{
			break;
		}

		const FSaoMotionSlotState& State = SlotComp->GetState();
		const FName SlotName = SlotComp->Slots[TourSlotIndex].SlotName;

		Check(!State.bInside, FString::Printf(TEXT("слот '%s': выход зафиксирован"), *SlotName.ToString()),
			FString::Printf(TEXT("bInside=%d, SlotIndex=%d"), State.bInside ? 1 : 0, State.SlotIndex));

		++TourSlotIndex;
		if (TourSlotIndex < SlotComp->Slots.Num())
		{
			SetStep(ESaoSelfTestStep::SlotsTourMoveIn);
		}
		else
		{
			SetSyntheticTrigger(true);
			RecomputeSlotCenter(LungeTestSlotIndex);
			MoveWeaponAnchorTo(SlotCenterWorld);
			SetStep(ESaoSelfTestStep::MoveIntoSlot);
		}
		break;
	}

	case ESaoSelfTestStep::MoveIntoSlot:
	{
		if (SlotComp->GetState().bInside || StepTime > 0.1f)
		{
			Check(SlotComp->GetState().bInside, TEXT("оружие попало в слот Выпада"));
			SetStep(ESaoSelfTestStep::WaitArmedFirst);
		}
		break;
	}

	case ESaoSelfTestStep::WaitArmedFirst:
	{
		if (IsArmed())
		{
			IgnitionAtArmed = WeaponActor->GetIgnition();
			const float ExpectedCharge = Skills->GetSettings().ChargeDuration;
			Check(FMath::Abs(StepTime - ExpectedCharge) <= 0.25f, TEXT("заряд занял ровно ChargeDuration"),
				FString::Printf(TEXT("%.2f с при ожидании %.2f с"), StepTime, ExpectedCharge));
			Check(IgnitionAtArmed > 0.95f, TEXT("лезвие разгорелось на полную"),
				FString::Printf(TEXT("Ignition=%.2f"), IgnitionAtArmed));
			SlowExitStartLocation = Character->GetActorLocation();
			SetStep(ESaoSelfTestStep::SlowExit);
		}
		else if (StepTime > GArmedTimeout)
		{
			Check(false, TEXT("заряд дошёл до Armed"));
			Finish();
		}
		break;
	}

	case ESaoSelfTestStep::SlowExit:
	{
		if (StepTime < GSlowExitDuration)
		{
			const FVector Current = WeaponActor->GetSlotAnchorWorld(static_cast<uint8>(SlotComp->AnchorMode));
			const FVector PlayerForward = SlotComp->GetPlayerFrameTransform().GetUnitAxis(EAxis::X);
			MoveWeaponAnchorTo(Current - PlayerForward * (GSlowExitSpeed * DeltaTime));
			break;
		}

		Check(!SlotComp->GetState().bInside, TEXT("медленный выход увёл оружие из слота"));
		Check(!IsArmed(), TEXT("медленный выход снял тег Armed"));
		const float DriftCm = static_cast<float>(FVector::Dist2D(Character->GetActorLocation(), SlowExitStartLocation));
		Check(DriftCm < 5.0f, TEXT("медленный выход НЕ активировал выпад"),
			FString::Printf(TEXT("сдвиг %.1f см"), DriftCm));

		// Проверяем отпускание курка на полном заряде.
		SetSyntheticTrigger(true);
		RecomputeSlotCenter(LungeTestSlotIndex);
		MoveWeaponAnchorTo(SlotCenterWorld);
		SetStep(ESaoSelfTestStep::TriggerReleaseArmMoveIn);
		break;
	}

	case ESaoSelfTestStep::TriggerReleaseArmMoveIn:
	{
		if (SlotComp->GetState().bInside || StepTime > 0.1f)
		{
			SetStep(ESaoSelfTestStep::TriggerReleaseArmWait);
		}
		break;
	}

	case ESaoSelfTestStep::TriggerReleaseArmWait:
	{
		if (IsArmed())
		{
			SlowExitStartLocation = Character->GetActorLocation();
			SetSyntheticTrigger(false);
			SetStep(ESaoSelfTestStep::TriggerReleaseCheckCancel);
		}
		else if (StepTime > GArmedTimeout)
		{
			Check(false, TEXT("заряд для проверки отпускания курка"));
			Finish();
		}
		break;
	}

	case ESaoSelfTestStep::TriggerReleaseCheckCancel:
	{
		if (StepTime < 0.25f)
		{
			break;
		}

		Check(!IsArmed() && !IsCharging(), TEXT("отпускание курка отменило заряд/готовность без выпада"),
			FString::Printf(TEXT("armed=%d charging=%d"), IsArmed() ? 1 : 0, IsCharging() ? 1 : 0));

		// Полный выпад с зажатым курком.
		FaceMostOpenDirection();
		MoveWeaponAnchorTo(GetSlotParkPointWorld());
		SetSyntheticTrigger(true);
		RecomputeSlotCenter(LungeTestSlotIndex);
		MoveWeaponAnchorTo(SlotCenterWorld);
		SetStep(ESaoSelfTestStep::ReenterSlot);
		break;
	}

	case ESaoSelfTestStep::ReenterSlot:
	{
		if (SlotComp->GetState().bInside || StepTime > 0.15f)
		{
			Check(SlotComp->GetState().bInside, TEXT("повторный вход в слот Выпада"));
			SetStep(ESaoSelfTestStep::WaitArmedSecond);
		}
		break;
	}

	case ESaoSelfTestStep::WaitArmedSecond:
	{
		if (IsArmed())
		{
			DashStartLocation = Character->GetActorLocation();
			TrailSamplesAtSwing = WeaponActor->GetTrail() ? WeaponActor->GetTrail()->GetNumSamples() : 0;

			const FVector Current = WeaponActor->GetSlotAnchorWorld(static_cast<uint8>(SlotComp->AnchorMode));
			const FVector PlayerRight = SlotComp->GetPlayerFrameTransform().GetUnitAxis(EAxis::Y);
			MoveWeaponAnchorTo(Current + PlayerRight * GFastSwingJumpCm);
			SetStep(ESaoSelfTestStep::CheckDashRunning);
		}
		else if (StepTime > GArmedTimeout)
		{
			Check(false, TEXT("повторный заряд дошёл до Armed"));
			Finish();
		}
		break;
	}

	case ESaoSelfTestStep::CheckDashRunning:
	{
		if (StepTime < 0.05f)
		{
			break;
		}

		HitboxScaleAtSwing = WeaponActor->GetHitboxWidthScale();
		Check(HitboxScaleAtSwing >= 1.99f, TEXT("хитбокс расширен вдвое на выпаде"),
			FString::Printf(TEXT("x%.2f"), HitboxScaleAtSwing));

		DashElapsed = 0.0f;
		MaxDashSpeed = 0.0f;
		SetStep(ESaoSelfTestStep::WaitDashEnd);
		break;
	}

	case ESaoSelfTestStep::WaitDashEnd:
	{
		DashElapsed += DeltaTime;

		if (USaoBladeTrailComponent* Trail = WeaponActor->GetTrail())
		{
			TrailSamplesAtSwing = FMath::Max(TrailSamplesAtSwing, Trail->GetNumSamples());
			TrailVertexCountAtSwing = FMath::Max(TrailVertexCountAtSwing, Trail->GetTrailVertexCount());
			TrailTriangleCountAtSwing = FMath::Max(TrailTriangleCountAtSwing, Trail->GetTrailTriangleCount());
		}

		const float Speed = Character->GetVelocity().Size2D();
		MaxDashSpeed = FMath::Max(MaxDashSpeed, Speed);

		const FSaoSkillSettings& SkillSettings = Skills->GetSettings();
		const bool bSettled = DashElapsed > 0.15f && Speed < 25.0f;
		const bool bTimeout = DashElapsed > GDashTimeout;

		if (!bSettled && !bTimeout)
		{
			break;
		}

		Check(MaxDashSpeed > SkillSettings.LungeSpeed * 0.75f, TEXT("выпад разогнал игрока"),
			FString::Printf(TEXT("пик %.0f см/с из %.0f"), MaxDashSpeed, SkillSettings.LungeSpeed));

		const float Travelled = static_cast<float>(FVector::Dist2D(Character->GetActorLocation(), DashStartLocation));
		if (LastProbeClearance + 10.0f >= SkillSettings.LungeDistance)
		{
			Check(Travelled >= SkillSettings.LungeDistance * 0.9f, TEXT("выпад прошёл дистанцию 10 м"),
				FString::Printf(TEXT("%.1f см из %.0f"), Travelled, SkillSettings.LungeDistance));
		}

		Check(Character->GetVelocity().Size2D() < 25.0f, TEXT("мгновенный стоп после выпада"));
		Check(WeaponActor->GetHitboxWidthScale() <= 1.01f, TEXT("хитбокс вернулся к x1"));
		Check(TrailSamplesAtSwing > 0, TEXT("шлейф появился во время взмаха"));

		// Скилл 2 (Двойной удар): заряжаем левый слот и делаем 2 отзеркаленных диагональных взмаха >= 0.7 м.
		MoveWeaponAnchorTo(GetSlotParkPointWorld());
		SetSyntheticTrigger(true);
		SetStep(ESaoSelfTestStep::CrossChargeMoveIn);
		break;
	}

	case ESaoSelfTestStep::CrossChargeMoveIn:
	{
		if (StepTime < 0.08f)
		{
			break;
		}
		RecomputeSlotCenter(CrossTestSlotIndex);
		MoveWeaponAnchorTo(SlotCenterWorld);
		SetStep(ESaoSelfTestStep::CrossChargeWaitArmed);
		break;
	}

	case ESaoSelfTestStep::CrossChargeWaitArmed:
	{
		if (Skills->IsCrossStrikeArmed())
		{
			Check(true, TEXT("2-й скилл взведён в левом слоте (State_CrossArmed)"));
			const bool bBlue = WeaponActor->GetIgnitionColor().Equals(Skills->GetSettings().CrossGlowColor, 0.05f);
			Check(bBlue, TEXT("лезвие при взводе 2-го скилла синее"));
			MoveWeaponAnchorInPlayerFrame(FVector(55.0, 60.0, 180.0));
			CrossSwingStepIndex = 0;
			SetStep(ESaoSelfTestStep::CrossWindup1);
		}
		else if (StepTime > GArmedTimeout)
		{
			Check(false, TEXT("2-й скилл дошёл до State_CrossArmed"));
			Finish();
		}
		break;
	}

	case ESaoSelfTestStep::CrossWindup1:
	{
		if (StepTime >= 0.06f)
		{
			CrossSwingStepIndex = 1;
			SetStep(ESaoSelfTestStep::CrossSwing1);
		}
		break;
	}

	case ESaoSelfTestStep::CrossSwing1:
	{
		// Диагональ 1 сверху-справа (60, +60, 180) -> вниз-влево (60, -60, 95): дуга > 1.4 м >= 0.7 м.
		const float Alpha = FMath::Clamp(StepTime / 0.14f, 0.0f, 1.0f);
		const FVector P = FMath::Lerp(FVector(55.0, 60.0, 180.0), FVector(55.0, -60.0, 95.0), Alpha);
		MoveWeaponAnchorInPlayerFrame(P);
		if (Alpha >= 1.0f)
		{
			SetStep(ESaoSelfTestStep::CrossRechamber);
		}
		break;
	}

	case ESaoSelfTestStep::CrossRechamber:
	{
		// Возврат вверх к левому верхнему замаху (55, -60, 180).
		const float Alpha = FMath::Clamp(StepTime / 0.10f, 0.0f, 1.0f);
		const FVector P = FMath::Lerp(FVector(55.0, -60.0, 95.0), FVector(55.0, -60.0, 180.0), Alpha);
		MoveWeaponAnchorInPlayerFrame(P);
		if (Alpha >= 1.0f)
		{
			SetStep(ESaoSelfTestStep::CrossSwing2);
		}
		break;
	}

	case ESaoSelfTestStep::CrossSwing2:
	{
		// Отзеркаленная диагональ 2: сверху-слева (55, -60, 180) -> вниз-вправо (55, +60, 95), > 1.4 м >= 0.7 м.
		const float Alpha = FMath::Clamp(StepTime / 0.14f, 0.0f, 1.0f);
		const FVector P = FMath::Lerp(FVector(55.0, -60.0, 180.0), FVector(55.0, 60.0, 95.0), Alpha);
		MoveWeaponAnchorInPlayerFrame(P);
		if (Alpha >= 1.0f || Skills->GetCrossStrikeWavesLaunched() >= 1)
		{
			Check(Skills->GetCrossStrikeWavesLaunched() >= 1,
				TEXT("полоска 1 вылетела сразу после 2-го отзеркаленного взмаха"),
				FString::Printf(TEXT("waves=%d"), Skills->GetCrossStrikeWavesLaunched()));
			SetStep(ESaoSelfTestStep::CrossWaitWaves);
		}
		break;
	}

	case ESaoSelfTestStep::CrossWaitWaves:
	{
		const float DelayExpected = Skills->GetSettings().CrossWaveSecondDelaySec;
		if (StepTime >= DelayExpected + 0.18f)
		{
			Check(Skills->GetCrossStrikeWavesLaunched() >= 2,
				TEXT("полоска 2 вылетела через +300 мс после первой"),
				FString::Printf(TEXT("waves=%d (delay=%.2f с)"), Skills->GetCrossStrikeWavesLaunched(), DelayExpected));
			SetSyntheticTrigger(false);
			SetStep(ESaoSelfTestStep::Showcase);
		}
		break;
	}

	case ESaoSelfTestStep::Showcase:
	{
		WeaponActor->SetIgnition(1.0f);
		if (const UCameraComponent* Camera = GetOwner()->FindComponentByClass<UCameraComponent>())
		{
			const FVector CamLocation = Camera->GetComponentLocation();
			const FVector Forward = Camera->GetForwardVector();
			const FVector Right = Camera->GetRightVector();
			const float Swing = FMath::Sin(StepTime * 7.0f) * 20.0f;
			const FVector Target = CamLocation + Forward * 110.0f + Right * Swing - FVector(0.0f, 0.0f, 25.0f);
			MoveWeaponAnchorTo(Target);
		}

		if (StepTime > 1.0f)
		{
			Finish();
		}
		break;
	}

	default:
		break;
	}
}

void USaoSkillSelfTestComponent::MoveWeaponAnchorTo(const FVector& WorldPoint)
{
	USaoMotionSlotComponent* SlotComp = Slots.Get();
	ASaoWeaponActor* WeaponActor = Weapon.Get();
	if (!SlotComp || !WeaponActor)
	{
		return;
	}

	const FVector Anchor = WeaponActor->GetSlotAnchorWorld(static_cast<uint8>(SlotComp->AnchorMode));
	const FVector Delta = WorldPoint - Anchor;
	const FVector DesiredActorLocation = WeaponActor->GetSamplingLocation() + Delta;

	USceneComponent* Root = WeaponActor->GetRootComponent();
	USceneComponent* Parent = Root ? Root->GetAttachParent() : nullptr;
	if (Parent)
	{
		const FVector NewRelative = Parent->GetComponentTransform().InverseTransformPosition(DesiredActorLocation);
		WeaponActor->SetMeshBaseRelativeLocation(NewRelative);
	}
	else
	{
		WeaponActor->SetActorLocation(DesiredActorLocation);
	}
}

void USaoSkillSelfTestComponent::MoveWeaponAnchorInPlayerFrame(const FVector& PlayerPoint)
{
	if (const USaoMotionSlotComponent* SlotComp = Slots.Get())
	{
		MoveWeaponAnchorTo(SlotComp->GetPlayerFrameTransform().TransformPosition(PlayerPoint));
	}
}

bool USaoSkillSelfTestComponent::IsArmed() const
{
	const USaoSkillComponent* SkillsComp = Skills.Get();
	const UAbilitySystemComponent* ASC = SkillsComp ? SkillsComp->GetAbilitySystem() : nullptr;
	return ASC && ASC->HasMatchingGameplayTag(SaoSkillTags::State_Armed);
}

bool USaoSkillSelfTestComponent::IsCharging() const
{
	const USaoSkillComponent* SkillsComp = Skills.Get();
	const UAbilitySystemComponent* ASC = SkillsComp ? SkillsComp->GetAbilitySystem() : nullptr;
	return ASC && ASC->HasMatchingGameplayTag(SaoSkillTags::State_Charging);
}

FVector USaoSkillSelfTestComponent::GetSlotCenterWorld(int32 SlotIndex) const
{
	const USaoMotionSlotComponent* SlotComp = Slots.Get();
	if (!SlotComp || !SlotComp->Slots.IsValidIndex(SlotIndex))
	{
		return FVector::ZeroVector;
	}

	return SlotComp->GetPlayerFrameTransform().TransformPosition(SlotComp->Slots[SlotIndex].Center);
}

void USaoSkillSelfTestComponent::RecomputeSlotCenter(int32 SlotIndex)
{
	SlotCenterWorld = GetSlotCenterWorld(SlotIndex);
}

FVector USaoSkillSelfTestComponent::GetSlotParkPointWorld() const
{
	const USaoMotionSlotComponent* SlotComp = Slots.Get();
	if (!SlotComp)
	{
		return FVector::ZeroVector;
	}

	return SlotComp->GetPlayerFrameTransform().TransformPosition(
		FVector(GSlotParkForwardCm, 0.0f, GSlotParkHeightCm));
}

void USaoSkillSelfTestComponent::CheckSlotsGeometry()
{
	USaoMotionSlotComponent* SlotComp = Slots.Get();
	const USaoSkillComponent* SkillsComp = Skills.Get();
	if (!SlotComp || !SkillsComp)
	{
		return;
	}

	const FSaoSkillSettings& Settings = SkillsComp->GetSettings();
	const TArray<FSaoMotionSlot>& SlotList = SlotComp->Slots;

	Check(SlotList.Num() == Settings.RequiredSlotCount,
		FString::Printf(TEXT("настроено ровно %d motion-слотов"), Settings.RequiredSlotCount),
		FString::Printf(TEXT("в конфиге %d"), SlotList.Num()));

	FString NamesLine;
	for (const FSaoMotionSlot& Slot : SlotList)
	{
		NamesLine += Slot.SlotName.ToString() + TEXT(" ");
	}
	UE_LOG(LogSaoSkillsTest, Log, TEXT("[SELFTEST] слоты (%d): %s"), SlotList.Num(), *NamesLine);

	if (SlotList.Num() == 0)
	{
		return;
	}

	FString CubeProblems;
	FString DiagProblems;
	FString TriggerProblems;
	int32 LungeCount = 0;
	int32 CrossCount = 0;

	for (int32 Index = 0; Index < SlotList.Num(); ++Index)
	{
		const FSaoMotionSlot& Slot = SlotList[Index];
		const float HalfSizeCm = Slot.GetHalfSizeCm();
		const bool bSizeOk = HalfSizeCm >= Settings.SlotCubeHalfSizeMinCm - GSlotToleranceCm
			&& HalfSizeCm <= Settings.SlotCubeHalfSizeMaxCm + GSlotToleranceCm;

		if (!Slot.IsCube() || !bSizeOk)
		{
			CubeProblems += FString::Printf(TEXT("\n  '%s': полуразмер %.1f см (норма %.1f–%.1f)"),
				*Slot.SlotName.ToString(), HalfSizeCm, Settings.SlotCubeHalfSizeMinCm, Settings.SlotCubeHalfSizeMaxCm);
		}

		const float RadiusCm = Slot.GetHorizontalRadiusCm();
		if (FMath::Abs(RadiusCm - Settings.SlotDiagonalDistCm) > Settings.SlotDiagonalToleranceCm || Slot.Center.X >= 0.0)
		{
			DiagProblems += FString::Printf(TEXT("\n  '%s': r_xy=%.2f см, X=%.1f (ожидается ~%.1f см назад-диагонально)"),
				*Slot.SlotName.ToString(), RadiusCm, Slot.Center.X, Settings.SlotDiagonalDistCm);
		}

		if (Slot.TriggerMode != ESaoSlotTriggerMode::RequireTrigger)
		{
			TriggerProblems += FString::Printf(TEXT("\n  '%s': TriggerMode!=RequireTrigger"), *Slot.SlotName.ToString());
		}

		if (Slot.Skill == ESaoSlotSkill::Lunge) ++LungeCount;
		if (Slot.Skill == ESaoSlotSkill::CrossStrike) ++CrossCount;
	}

	Check(CubeProblems.IsEmpty(), TEXT("все 4 слота — кубы 0.5×0.5×0.5 м"), CubeProblems);
	Check(DiagProblems.IsEmpty(), TEXT("диагональ 0.7 м назад-влево/вправо от вертикальной оси"), DiagProblems);
	Check(TriggerProblems.IsEmpty(), TEXT("все слоты защищены курком (RequireTrigger)"), TriggerProblems);
	Check(LungeCount == 2 && CrossCount == 2,
		TEXT("по 2 слота на каждый скилл (Lunge x2, CrossStrike x2)"),
		FString::Printf(TEXT("Lunge=%d CrossStrike=%d"), LungeCount, CrossCount));

	// Проверка зеркальной симметрии по Y и отсутствия внутреннего пересечения.
	FString SymmetryProblems;
	FString OverlapPairs;
	for (int32 A = 0; A < SlotList.Num(); ++A)
	{
		const FSaoMotionSlot& SlotA = SlotList[A];
		const bool bHasMirror = SlotList.ContainsByPredicate([&](const FSaoMotionSlot& SlotB)
		{
			return SlotA.SlotName != SlotB.SlotName
				&& FMath::Abs(SlotA.Center.X - SlotB.Center.X) <= Settings.SlotSymmetryToleranceCm
				&& FMath::Abs(SlotA.Center.Z - SlotB.Center.Z) <= Settings.SlotSymmetryToleranceCm
				&& FMath::Abs(SlotA.Center.Y + SlotB.Center.Y) <= Settings.SlotSymmetryToleranceCm;
		});
		if (!bHasMirror)
		{
			SymmetryProblems += FString::Printf(TEXT("\n  нет симметричной пары для '%s'"), *SlotA.SlotName.ToString());
		}

		for (int32 B = A + 1; B < SlotList.Num(); ++B)
		{
			if (SlotList[A].OverlapsPlayerBoxInterior(SlotList[B]))
			{
				OverlapPairs += FString::Printf(TEXT("\n  '%s' и '%s' перекрываются"),
					*SlotList[A].SlotName.ToString(), *SlotList[B].SlotName.ToString());
			}
		}
	}

	Check(SymmetryProblems.IsEmpty(), TEXT("левые и правые слоты полностью симметричны"), SymmetryProblems);
	Check(OverlapPairs.IsEmpty(), TEXT("объёмы кубов не пересекаются"), OverlapPairs);
}

void USaoSkillSelfTestComponent::FaceMostOpenDirection()
{
	UWorld* World = GetWorld();
	ACharacter* Pawn = Character.Get();
	if (!World || !Pawn)
	{
		return;
	}

	const FVector Origin = Pawn->GetActorLocation();
	FCollisionShape CapsuleShape = FCollisionShape::MakeSphere(60.0f);
	if (const UCapsuleComponent* Capsule = Pawn->GetCapsuleComponent())
	{
		CapsuleShape = FCollisionShape::MakeCapsule(
			Capsule->GetScaledCapsuleRadius() * 0.95f, Capsule->GetScaledCapsuleHalfHeight() * 0.95f);
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(SaoSkillSelfTest), /*bTraceComplex=*/false, Pawn);
	if (ASaoWeaponActor* WeaponActor = Weapon.Get())
	{
		Params.AddIgnoredActor(WeaponActor);
	}

	const float ProbeDistance = Skills.IsValid()
		? FMath::Max(GDashProbeDistance, Skills->GetSettings().LungeDistance + 100.0f)
		: GDashProbeDistance;

	float BestClearance = -1.0f;
	float BestYaw = Pawn->GetActorRotation().Yaw;

	for (int32 Index = 0; Index < 16; ++Index)
	{
		const float Yaw = Index * (360.0f / 16.0f);
		const FVector Direction = FRotator(0.0f, Yaw, 0.0f).Vector();

		FHitResult Hit;
		const bool bHit = World->SweepSingleByChannel(
			Hit, Origin, Origin + Direction * ProbeDistance, FQuat::Identity, ECC_Visibility, CapsuleShape, Params);
		const float Clearance = bHit ? static_cast<float>(Hit.Distance) : ProbeDistance;

		if (Clearance > BestClearance)
		{
			BestClearance = Clearance;
			BestYaw = Yaw;
		}
	}

	Pawn->SetActorRotation(FRotator(0.0f, BestYaw, 0.0f));
	LastProbeClearance = BestClearance;
}

void USaoSkillSelfTestComponent::Check(bool bCondition, const FString& What, const FString& Detail)
{
	if (bCondition)
	{
		++Passed;
		UE_LOG(LogSaoSkillsTest, Log, TEXT("[SELFTEST] PASS  %s%s%s"), *What,
			Detail.IsEmpty() ? TEXT("") : TEXT(" — "), *Detail);
	}
	else
	{
		++Failed;
		UE_LOG(LogSaoSkillsTest, Error, TEXT("[SELFTEST] FAIL  %s%s%s"), *What,
			Detail.IsEmpty() ? TEXT("") : TEXT(" — "), *Detail);
	}
}

void USaoSkillSelfTestComponent::Finish()
{
	SetSyntheticTrigger(false);
	if (USaoMotionSlotComponent* SlotComp = Slots.Get())
	{
		SlotComp->SetTriggerOverride(false, 0.0f);
	}

	if (ASaoWeaponActor* WeaponActor = Weapon.Get())
	{
		WeaponActor->SetMeshBaseRelativeLocation(WeaponRestLocation);
		WeaponActor->SetIgnition(0.0f);
		WeaponActor->SetHitboxWidthScale(1.0f);
	}

	UE_LOG(LogSaoSkillsTest, Log, TEXT("[SELFTEST] ===== ИТОГ: PASS %d, FAIL %d ====="), Passed, Failed);
	if (Failed == 0)
	{
		UE_LOG(LogSaoSkillsTest, Log, TEXT("[SELFTEST] RESULT: OK — 4-слотовая система скиллов работает"));
	}
	else
	{
		UE_LOG(LogSaoSkillsTest, Error, TEXT("[SELFTEST] RESULT: FAILED — %d проверок не прошло"), Failed);
	}

	SetStep(ESaoSelfTestStep::Done);
}
