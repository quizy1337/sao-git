// Copyright Epic Games, Inc. All Rights Reserved.

#include "Skills/SaoMotionSlotComponent.h"

#include "Abilities/GameplayAbilityTypes.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Skills/SaoSkillTags.h"
#include "Skills/SaoWeaponActor.h"
#include "VR/SaoVRHandsComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoMotionSlot, Log, All);

USaoMotionSlotComponent::USaoMotionSlotComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// Поза контроллеров/камеры в VR обновляется поздно, поэтому слоты проверяем после физики.
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void USaoMotionSlotComponent::BeginPlay()
{
	Super::BeginPlay();

	if (Slots.Num() == 0)
	{
		Slots = FSaoMotionSlot::MakeDefaultSet();
	}

	bBroadcastEnabled = true;

	FString SlotNames;
	for (const FSaoMotionSlot& Slot : Slots)
	{
		SlotNames += FString::Printf(TEXT("%s(%.0f) "), *Slot.SlotName.ToString(), Slot.GetHalfSizeCm());
	}

	UE_LOG(LogSaoMotionSlot, Log, TEXT("Motion slots: %u slot(s) [%s], anchor mode %d, trigger %.2f/%.2f"),
		static_cast<uint32>(Slots.Num()), *SlotNames, static_cast<int32>(AnchorMode),
		TriggerActivationThreshold, TriggerReleaseThreshold);
}

void USaoMotionSlotComponent::SetWeapon(ASaoWeaponActor* InWeapon)
{
	Weapon = InWeapon;
	bHasPrevAnchor = false;
	SmoothedSpeed = 0.0f;
	bTriggerHeldLatched = false;
	LastRawSlotIndex = INDEX_NONE;
}

ASaoWeaponActor* USaoMotionSlotComponent::GetWeapon() const
{
	return Weapon.Get();
}

void USaoMotionSlotComponent::SetPlayerFrame(USceneComponent* InOrigin, USceneComponent* InFacing)
{
	FrameOrigin = InOrigin;
	FrameFacing = InFacing;
}

void USaoMotionSlotComponent::SetTriggerThresholds(float InActivationThreshold, float InReleaseThreshold)
{
	TriggerActivationThreshold = FMath::Clamp(InActivationThreshold, 0.05f, 1.0f);
	TriggerReleaseThreshold = FMath::Clamp(InReleaseThreshold, 0.01f, TriggerActivationThreshold);
}

void USaoMotionSlotComponent::SetTriggerOverride(bool bEnabled, float InAlpha)
{
	bUseTriggerOverride = bEnabled;
	TriggerOverrideAlpha = FMath::Clamp(InAlpha, 0.0f, 1.0f);
}

const FSaoMotionSlot* USaoMotionSlotComponent::FindSlotByIndex(int32 Index) const
{
	return Slots.IsValidIndex(Index) ? &Slots[Index] : nullptr;
}

const FSaoMotionSlot* USaoMotionSlotComponent::FindSlotByName(FName SlotName) const
{
	if (SlotName.IsNone())
	{
		return nullptr;
	}

	return Slots.FindByPredicate([SlotName](const FSaoMotionSlot& Candidate)
	{
		return Candidate.SlotName == SlotName;
	});
}

FTransform USaoMotionSlotComponent::GetPlayerFrameTransform() const
{
	const AActor* Owner = GetOwner();

	FVector Origin = Owner ? Owner->GetActorLocation() : FVector::ZeroVector;
	FRotator Rotation = Owner ? Owner->GetActorRotation() : FRotator::ZeroRotator;

	if (const USceneComponent* OriginComp = FrameOrigin.Get())
	{
		Origin = OriginComp->GetComponentLocation();
	}

	// Берём только Yaw взгляда: слоты не зависят от наклона/кивков головы, но поворачиваются с телом.
	if (const USceneComponent* FacingComp = FrameFacing.Get())
	{
		const FRotator FacingRotation = FacingComp->GetComponentRotation();
		Rotation = FRotator(0.0f, FacingRotation.Yaw, 0.0f);
	}

	return FTransform(Rotation, Origin);
}

FVector USaoMotionSlotComponent::GetSlotAnchorPointWorld() const
{
	const ASaoWeaponActor* WeaponActor = Weapon.Get();
	if (!WeaponActor)
	{
		return GetPlayerFrameTransform().GetLocation();
	}

	return WeaponActor->GetSlotAnchorWorld(static_cast<uint8>(AnchorMode));
}

FVector USaoMotionSlotComponent::GetWeaponBladeTipInPlayerFrame() const
{
	const FTransform PlayerFrame = GetPlayerFrameTransform();
	const ASaoWeaponActor* WeaponActor = Weapon.Get();
	if (!WeaponActor)
	{
		return FVector::ZeroVector;
	}

	// Берём кончик клинка без дрожи (GetSlotAnchorWorld(BladeTip)): работает одинаково
	// и для реального движения контроллера, и для программных шагов в тестах.
	const FVector TipWorld = WeaponActor->GetSlotAnchorWorld(static_cast<uint8>(ESaoWeaponSlotAnchor::BladeTip));
	return PlayerFrame.InverseTransformPosition(TipWorld);
}

int32 USaoMotionSlotComponent::GetNumEnabledSlots() const
{
	int32 Count = 0;
	for (const FSaoMotionSlot& Slot : Slots)
	{
		if (Slot.bEnabled)
		{
			++Count;
		}
	}
	return Count;
}

USaoVRHandsComponent* USaoMotionSlotComponent::ResolveHands() const
{
	if (CachedHands.IsValid())
	{
		return CachedHands.Get();
	}

	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return nullptr;
	}

	CachedHands = Owner->FindComponentByClass<USaoVRHandsComponent>();
	return CachedHands.Get();
}

float USaoMotionSlotComponent::ReadWeaponTriggerAlpha() const
{
	if (bUseTriggerOverride)
	{
		return TriggerOverrideAlpha;
	}

	const ASaoWeaponActor* WeaponActor = Weapon.Get();
	const USaoVRHandsComponent* Hands = ResolveHands();
	if (!WeaponActor || !WeaponActor->IsHeld() || !Hands)
	{
		return 0.0f;
	}

	return Hands->GetIndexTriggerAlpha(WeaponActor->GetHeldHand());
}

void USaoMotionSlotComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bBroadcastEnabled || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	if (!Weapon.IsValid())
	{
		State = FSaoMotionSlotState();
		bHasPrevAnchor = false;
		bTriggerHeldLatched = false;
		LastRawSlotIndex = INDEX_NONE;
		return;
	}

	// Меч отпущен — все активные слоты и предохранитель курка сбрасываются.
	if (!Weapon->IsHeld())
	{
		if (State.SlotIndex != INDEX_NONE)
		{
			BroadcastSlotEvent(SaoSkillTags::Event_SlotExited, 0.0f, State.SlotName);
		}

		State = FSaoMotionSlotState();
		bHasPrevAnchor = false;
		SmoothedSpeed = 0.0f;
		bTriggerHeldLatched = false;
		LastRawSlotIndex = INDEX_NONE;
		return;
	}

	const float TriggerAlpha = ReadWeaponTriggerAlpha();
	const bool bTriggerHeldNow = bTriggerHeldLatched
		? (TriggerAlpha >= TriggerReleaseThreshold)
		: (TriggerAlpha >= TriggerActivationThreshold);
	bTriggerHeldLatched = bTriggerHeldNow;

	State.TriggerAlpha = TriggerAlpha;
	State.bTriggerHeld = bTriggerHeldNow;

	const FVector AnchorWorld = GetSlotAnchorPointWorld();
	const FTransform PlayerFrame = GetPlayerFrameTransform();
	const FVector FrameLocation = PlayerFrame.GetLocation();

	float InstantSpeed = 0.0f;
	if (bHasPrevAnchor)
	{
		const FVector AnchorDelta = AnchorWorld - PrevAnchorPoint;
		const FVector FrameDelta = FrameLocation - PrevFrameLocation;
		InstantSpeed = static_cast<float>(FVector::Dist(AnchorDelta, FrameDelta) / DeltaTime);
	}
	PrevAnchorPoint = AnchorWorld;
	PrevFrameLocation = FrameLocation;
	bHasPrevAnchor = true;

	const float Alpha = FMath::Clamp(static_cast<float>(DeltaTime / FMath::Max(SpeedSmoothingWindow, 0.001f)), 0.0f, 1.0f);
	SmoothedSpeed = FMath::Lerp(SmoothedSpeed, InstantSpeed, Alpha);

	State.WeaponSpeed = SmoothedSpeed;
	State.TipSpeed = Weapon->GetTipSpeed();

	const FVector PlayerPoint = PlayerFrame.InverseTransformPosition(AnchorWorld);

	int32 GeometricIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		const FSaoMotionSlot& Slot = Slots[Index];
		if (Slot.bEnabled && Slot.ContainsPlayerPoint(PlayerPoint))
		{
			GeometricIndex = Index;
			break;
		}
	}

	const bool bNeedsTrigger = (GeometricIndex != INDEX_NONE)
		&& (Slots[GeometricIndex].TriggerMode == ESaoSlotTriggerMode::RequireTrigger);
	const bool bBlockedByTrigger = bNeedsTrigger && !bTriggerHeldNow;
	State.bPendingTriggerGate = bBlockedByTrigger;

	if (bBlockedByTrigger && GeometricIndex != LastRawSlotIndex)
	{
		UE_LOG(LogSaoMotionSlot, Log, TEXT("Slot '%s': weapon inside, trigger gate waiting (trigger=%.2f < %.2f)"),
			*Slots[GeometricIndex].SlotName.ToString(), TriggerAlpha, TriggerActivationThreshold);
	}
	LastRawSlotIndex = GeometricIndex;

	const int32 EffectiveIndex = bBlockedByTrigger ? INDEX_NONE : GeometricIndex;

	if (EffectiveIndex != State.SlotIndex)
	{
		if (State.SlotIndex != INDEX_NONE)
		{
			BroadcastSlotEvent(SaoSkillTags::Event_SlotExited, SmoothedSpeed, State.SlotName);
		}

		State.SlotIndex = EffectiveIndex;
		State.TimeInside = 0.0f;
		State.SlotName = (EffectiveIndex != INDEX_NONE) ? Slots[EffectiveIndex].SlotName : NAME_None;
		State.Skill = (EffectiveIndex != INDEX_NONE) ? Slots[EffectiveIndex].Skill : ESaoSlotSkill::None;

		if (EffectiveIndex != INDEX_NONE)
		{
			BroadcastSlotEvent(SaoSkillTags::Event_SlotEntered, 0.0f, State.SlotName);
		}
	}
	else if (EffectiveIndex != INDEX_NONE)
	{
		State.TimeInside += DeltaTime;
	}

	State.bInside = (EffectiveIndex != INDEX_NONE);
}

void USaoMotionSlotComponent::BroadcastSlotEvent(const FGameplayTag& Tag, float Magnitude, FName SlotName) const
{
	AActor* Owner = GetOwner();
	if (!Owner || !Tag.IsValid())
	{
		return;
	}

	IAbilitySystemInterface* AbilityOwner = Cast<IAbilitySystemInterface>(Owner);
	UAbilitySystemComponent* ASC = AbilityOwner ? AbilityOwner->GetAbilitySystemComponent() : nullptr;
	if (!ASC)
	{
		return;
	}

	FGameplayEventData Payload;
	Payload.EventTag = Tag;
	Payload.Instigator = Owner;
	Payload.Target = Owner;
	Payload.EventMagnitude = Magnitude;
	Payload.OptionalObject = Weapon.Get();

	const int32 Reacted = ASC->HandleGameplayEvent(Tag, &Payload);

	UE_LOG(LogSaoMotionSlot, Log, TEXT("Slot event %s (slot '%s', trigger %.2f, magnitude %.1f): %d ability reaction(s)"),
		*Tag.ToString(), *SlotName.ToString(), State.TriggerAlpha, Magnitude, Reacted);
}
