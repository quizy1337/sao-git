// Copyright Epic Games, Inc. All Rights Reserved.

#include "Avatar/SaoAvatarSubsystem.h"

#include "Avatar/SaoAvatarSaveGame.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Logging/SaoLogMacros.h"
#include "Misc/ConfigCacheIni.h"
#include "SaoVRLog.h"

namespace
{
	constexpr const TCHAR* GAvatarIniSection = TEXT("SaoVR.Avatar");
}

void USaoAvatarSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// Пул-счётчики читаем один раз: они задают диапазоны случайной одежды и меню.
	if (GConfig != nullptr)
	{
		GConfig->GetInt(GAvatarIniSection, TEXT("UpperCount"), UpperCount, GGameIni);
		GConfig->GetInt(GAvatarIniSection, TEXT("LowerCount"), LowerCount, GGameIni);
		GConfig->GetInt(GAvatarIniSection, TEXT("FootwearCount"), FootwearCount, GGameIni);
		GConfig->GetInt(GAvatarIniSection, TEXT("HairStyleCount"), HairStyleCount, GGameIni);
	}
	UpperCount = FMath::Max(1, UpperCount);
	LowerCount = FMath::Max(1, LowerCount);
	FootwearCount = FMath::Max(1, FootwearCount);
	HairStyleCount = FMath::Max(1, HairStyleCount);

	LoadOrCreate();
}

void USaoAvatarSubsystem::Deinitialize()
{
	// Внештатный выход тоже не должен терять выбор игрока.
	Save();
	Super::Deinitialize();
}

void USaoAvatarSubsystem::LoadOrCreate()
{
	const TCHAR* Slot = USaoAvatarSaveGame::SlotName();
	const int32 User = USaoAvatarSaveGame::UserIndex();

	if (UGameplayStatics::DoesSaveGameExist(Slot, User))
	{
		if (USaoAvatarSaveGame* Save = Cast<USaoAvatarSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, User)))
		{
			Appearance = Save->Appearance;
			Appearance.Sanitize();
			bLoaded = true;
			SAO_LOG(LogSaoVR, Log, TEXT("avatar: профиль загружен (%s)"), *Appearance.ToDebugString());
		}
	}

	if (!bLoaded)
	{
		// Первый запуск: тело и лицо — дефолт, одежда — случайная.
		FRandomStream Stream(static_cast<int32>(FPlatformTime::Cycles()));
		Appearance.RandomizeOutfit(Stream, UpperCount, LowerCount, FootwearCount);
		Appearance.Sanitize();
		bLoaded = true;
		SAO_LOG(LogSaoVR, Log, TEXT("avatar: профиль создан (%s)"), *Appearance.ToDebugString());
		Save();
	}

	OnAppearanceChanged.Broadcast();
}

void USaoAvatarSubsystem::SetAppearance(const FSaoAvatarAppearance& InAppearance)
{
	Appearance = InAppearance;
	Appearance.Sanitize();
	OnAppearanceChanged.Broadcast();
	Save();
	SAO_LOG(LogSaoVR, Log, TEXT("avatar: внешность изменена (%s)"), *Appearance.ToDebugString());
}

void USaoAvatarSubsystem::RandomizeOutfit()
{
	FRandomStream Stream(static_cast<int32>(FPlatformTime::Cycles()));
	Appearance.RandomizeOutfit(Stream, UpperCount, LowerCount, FootwearCount);
	OnAppearanceChanged.Broadcast();
	Save();
	SAO_LOG(LogSaoVR, Log, TEXT("avatar: случайная одежда (%s)"), *Appearance.ToDebugString());
}

void USaoAvatarSubsystem::Save()
{
	if (!bLoaded)
	{
		return;
	}

	USaoAvatarSaveGame* Save = Cast<USaoAvatarSaveGame>(
		UGameplayStatics::CreateSaveGameObject(USaoAvatarSaveGame::StaticClass()));
	if (!Save)
	{
		SAO_LOG(LogSaoVR, Warning, TEXT("avatar: не удалось создать SaveGame"));
		return;
	}

	Save->Appearance = Appearance;
	if (!UGameplayStatics::SaveGameToSlot(Save, USaoAvatarSaveGame::SlotName(), USaoAvatarSaveGame::UserIndex()))
	{
		SAO_LOG(LogSaoVR, Warning, TEXT("avatar: SaveGameToSlot вернул false (диск/права?)"));
	}
}

int32 USaoAvatarSubsystem::GetUpperCount() const { return UpperCount; }
int32 USaoAvatarSubsystem::GetLowerCount() const { return LowerCount; }
int32 USaoAvatarSubsystem::GetFootwearCount() const { return FootwearCount; }
int32 USaoAvatarSubsystem::GetHairStyleCount() const { return HairStyleCount; }

FString USaoAvatarSubsystem::GetStatusString() const
{
	return FString::Printf(TEXT("loaded=%d %s | pools upper=%d lower=%d shoes=%d hair=%d"),
		bLoaded ? 1 : 0, *Appearance.ToDebugString(),
		UpperCount, LowerCount, FootwearCount, HairStyleCount);
}