// Copyright Epic Games, Inc. All Rights Reserved.

#include "Avatar/SaoAvatarComponent.h"

#include "Avatar/SaoAvatarSubsystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Logging/SaoLogMacros.h"
#include "Misc/ConfigCacheIni.h"
#include "MuCO/CustomizableObject.h"
#include "MuCO/CustomizableObjectInstance.h"
#include "MuCO/CustomizableSkeletalComponent.h"
#include "SaoVRLog.h"
#include "VRPlayerPawn.h"

USaoAvatarComponent::USaoAvatarComponent()
{
	// Аватар не тикает: всё делает Mutable async + события ввода/зеркала.
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void USaoAvatarComponent::Init(AVRPlayerPawn* InPawn)
{
	if (!InPawn)
	{
		return;
	}

	// Идемпотентно: BeginPlay может прийти второй раз (респавн/пересоздание пешки).
	if (bRigBuilt && Pawn == InPawn)
	{
		return;
	}

	Pawn = InPawn;

	// Путь к CO — из [SaoVR.Avatar]: правится без пересборки, ассета может ещё не быть.
	if (AvatarObject.IsNull() && GConfig != nullptr)
	{
		FString Path;
		if (GConfig->GetString(TEXT("SaoVR.Avatar"), TEXT("AvatarObject"), Path, GGameIni) && !Path.IsEmpty())
		{
			AvatarObject = TSoftObjectPtr<UCustomizableObject>(FSoftObjectPath(Path));
		}
	}

	BuildAvatarRig();
	RefreshFromSubsystem();
}

void USaoAvatarComponent::BuildAvatarRig()
{
	if (bRigBuilt || !Pawn)
	{
		return;
	}

	USkeletalMeshComponent* BodyMesh = Pawn->GetMesh();
	if (!BodyMesh)
	{
		SAO_LOG(LogSaoVR, Warning, TEXT("avatar: у пешки нет GetMesh(), аватар не собрать"));
		return;
	}

	// Тело и голова — обычные скелетные меши; Mutable подменит им ассет после генерации.
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyMesh->SetGenerateOverlapEvents(false);

	HeadMesh = NewObject<USkeletalMeshComponent>(Pawn, TEXT("SaoAvatarHead"));
	HeadMesh->SetMobility(EComponentMobility::Movable);
	HeadMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeadMesh->SetGenerateOverlapEvents(false);
	HeadMesh->SetCastShadow(true);
	HeadMesh->ComponentTags.Add(FName(TEXT("SaoAvatarHead")));
	Pawn->AddInstanceComponent(HeadMesh);
	HeadMesh->RegisterComponent();
	HeadMesh->AttachToComponent(BodyMesh, FAttachmentTransformRules::KeepRelativeTransform);
	// Поза головы приходит от тела: один скелет, один AnimBP-контекст.
	HeadMesh->SetLeaderPoseComponent(BodyMesh);

	bRigBuilt = true;
	SAO_LOG(LogSaoVR, Log, TEXT("avatar: риг собран (body=%s head=%s)"),
		*GetNameSafe(BodyMesh), *GetNameSafe(HeadMesh));
}

void USaoAvatarComponent::EnsureInstance()
{
	if (bInstanceReady || !Pawn)
	{
		return;
	}

	UCustomizableObject* Object = AvatarObject.LoadSynchronous();
	if (!Object)
	{
		// Ассета ещё нет — это ожидаемое состояние на этапе генерации контента.
		// Аватар просто не появляется, шаблонные кисти продолжают работать.
		SAO_LOG(LogSaoVR, Warning,
			TEXT("avatar: CO не найден (%s) — тело не собрано, работают шаблонные кисти"),
			*AvatarObject.ToString());
		return;
	}

	AvatarInstance = Object->CreateInstance();
	if (!AvatarInstance)
	{
		SAO_LOG(LogSaoVR, Warning, TEXT("avatar: CreateInstance вернул nullptr"));
		return;
	}

	USkeletalMeshComponent* BodyMesh = Pawn->GetMesh();
	if (!BodyMesh)
	{
		return;
	}

	// Тело: Mutable подменит меш у GetMesh(), туда же цепляется VR IK.
	BodyCustomizable = NewObject<UCustomizableSkeletalComponent>(Pawn, TEXT("SaoAvatarBodyCO"));
	BodyCustomizable->SetMobility(EComponentMobility::Movable);
	Pawn->AddInstanceComponent(BodyCustomizable);
	BodyCustomizable->RegisterComponent();
	BodyCustomizable->AttachToComponent(BodyMesh, FAttachmentTransformRules::KeepRelativeTransform);
	BodyCustomizable->SetComponentName(BodyComponentName);
	BodyCustomizable->SetCustomizableObjectInstance(AvatarInstance);

	if (HeadMesh)
	{
		HeadCustomizable = NewObject<UCustomizableSkeletalComponent>(Pawn, TEXT("SaoAvatarHeadCO"));
		HeadCustomizable->SetMobility(EComponentMobility::Movable);
		Pawn->AddInstanceComponent(HeadCustomizable);
		HeadCustomizable->RegisterComponent();
		HeadCustomizable->AttachToComponent(HeadMesh, FAttachmentTransformRules::KeepRelativeTransform);
		HeadCustomizable->SetComponentName(HeadComponentName);
		HeadCustomizable->SetCustomizableObjectInstance(AvatarInstance);
	}

	bInstanceReady = true;
	SAO_LOG(LogSaoVR, Log, TEXT("avatar: инстанс Mutable создан (CO=%s, body=%s head=%s)"),
		*GetNameSafe(Object), *BodyComponentName.ToString(), *HeadComponentName.ToString());
}

void USaoAvatarComponent::ApplyAppearance(const FSaoAvatarAppearance& InAppearance)
{
	CurrentAppearance = InAppearance;
	CurrentAppearance.Sanitize();

	EnsureInstance();
	if (!bInstanceReady)
	{
		return;
	}

	PushParametersToInstance();
	RequestMeshUpdate();
	ApplyHeadVisibilityForViewer();
}

void USaoAvatarComponent::RefreshFromSubsystem()
{
	if (!Pawn)
	{
		return;
	}

	UGameInstance* GameInstance = Pawn->GetGameInstance();
	USaoAvatarSubsystem* Subsystem = GameInstance ? GameInstance->GetSubsystem<USaoAvatarSubsystem>() : nullptr;
	if (!Subsystem)
	{
		SAO_LOG(LogSaoVR, Warning, TEXT("avatar: подсистема внешности недоступна"));
		return;
	}

	ApplyAppearance(Subsystem->GetAppearance());
}

void USaoAvatarComponent::PushParametersToInstance()
{
	UCustomizableObject* Object = AvatarObject.LoadSynchronous();
	if (!Object || !AvatarInstance)
	{
		return;
	}

	// Enum-параметры задаются ИМЕНЕМ значения, а не индексом. Имена берём из самого CO,
	// чтобы не расходиться с графом при переименовании опций.
	auto SetEnumOption = [Object, this](const TCHAR* Param, int32 Index)
	{
		const FString ParamName(Param);
		if (!Object->ContainsParameter(ParamName))
		{
			return;
		}

		const int32 NumValues = Object->GetEnumParameterNumValues(ParamName);
		if (NumValues <= 0)
		{
			return;
		}

		const int32 Clamped = FMath::Clamp(Index, 0, NumValues - 1);
		const FString OptionName = Object->GetEnumParameterValue(ParamName, Clamped);
		if (!OptionName.IsEmpty())
		{
			AvatarInstance->SetIntParameterSelectedOption(ParamName, OptionName);
		}
	};

	SetEnumOption(TEXT("Gender"), CurrentAppearance.Gender == ESaoAvatarGender::Female ? 1 : 0);
	SetEnumOption(TEXT("Body"), CurrentAppearance.BodyId);
	SetEnumOption(TEXT("HairStyle"), CurrentAppearance.HairStyleId);
	SetEnumOption(TEXT("UpperBody"), CurrentAppearance.UpperId);
	SetEnumOption(TEXT("LowerBody"), CurrentAppearance.LowerId);
	SetEnumOption(TEXT("Footwear"), CurrentAppearance.FootwearId);

	auto SetColorOption = [Object, this](const TCHAR* Param, const FLinearColor& Color)
	{
		const FString ParamName(Param);
		if (Object->ContainsParameter(ParamName))
		{
			AvatarInstance->SetColorParameterSelectedOption(ParamName, Color);
		}
	};

	SetColorOption(TEXT("SkinColor"), CurrentAppearance.SkinColor);
	SetColorOption(TEXT("HairColor"), CurrentAppearance.HairColor);
	SetColorOption(TEXT("EyeColor"), CurrentAppearance.EyeColor);

	SAO_LOG(LogSaoVR, Log, TEXT("avatar: параметры применены (%s)"), *CurrentAppearance.ToDebugString());
}

void USaoAvatarComponent::RequestMeshUpdate()
{
	if (BodyCustomizable)
	{
		BodyCustomizable->UpdateSkeletalMeshAsync(false);
	}
	if (HeadCustomizable)
	{
		HeadCustomizable->UpdateSkeletalMeshAsync(false);
	}
}

void USaoAvatarComponent::ApplyHeadVisibilityForViewer()
{
	if (!HeadMesh || !Pawn)
	{
		return;
	}

	// Своя голова не должна попадать в кадр HMD (камера внутри неё), но зеркало
	// и чужие игроки обязаны её видеть: bOwnerNoSee прячет меш только от видов,
	// чей владелец — эта пешка.
	const bool bLocal = Pawn->IsLocalViewerPawn();
	HeadMesh->SetOwnerNoSee(bLocal);
	HeadMesh->SetCastHiddenShadow(true);
}

bool USaoAvatarComponent::IsAvatarReady() const
{
	if (!bInstanceReady || !AvatarInstance)
	{
		return false;
	}

	return AvatarInstance->GetSkeletalMeshComponentSkeletalMesh(BodyComponentName) != nullptr;
}

FString USaoAvatarComponent::GetStatusString() const
{
	FString BodyMeshName = TEXT("none");
	if (AvatarInstance)
	{
		if (const USkeletalMesh* Mesh = AvatarInstance->GetSkeletalMeshComponentSkeletalMesh(BodyComponentName))
		{
			BodyMeshName = Mesh->GetName();
		}
	}

	return FString::Printf(
		TEXT("rig=%d instance=%d ready=%d body=%s headMesh=%s co=%s | %s"),
		bRigBuilt ? 1 : 0, bInstanceReady ? 1 : 0, IsAvatarReady() ? 1 : 0,
		*BodyMeshName, *GetNameSafe(HeadMesh), *AvatarObject.ToString(),
		*CurrentAppearance.ToDebugString());
}

void USaoAvatarComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Ссылки на детей пешки не держим: они уничтожаются вместе с ней.
	BodyCustomizable = nullptr;
	HeadCustomizable = nullptr;
	HeadMesh = nullptr;
	Super::EndPlay(EndPlayReason);
}