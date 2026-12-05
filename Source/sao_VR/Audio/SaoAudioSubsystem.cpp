// Copyright Epic Games, Inc. All Rights Reserved.

#include "Audio/SaoAudioSubsystem.h"

#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoAudio, Log, All);

namespace
{
const TCHAR* const GAudioSection = TEXT("SaoVR.Audio");

/** Все варианты одного события: 8 слотов достаточно (максимум — 7 взмахов). */
#define SAO_AUDIO_PATH(Folder, Name) TEXT("/Game/SaoAssets/Audio/" Folder "/" Name "." Name)

const USaoAudioSubsystem::FSoundDefaults GDefaults[] = {
	// ------------------------------------------------------------- локомоция
	{ESaoSound::StepStone, TEXT("StepStone"), nullptr, {
		SAO_AUDIO_PATH("Locomotion", "S_Step_Stone_01"),
		SAO_AUDIO_PATH("Locomotion", "S_Step_Stone_02"),
		SAO_AUDIO_PATH("Locomotion", "S_Step_Stone_03"),
		SAO_AUDIO_PATH("Locomotion", "S_Step_Stone_04"),
		SAO_AUDIO_PATH("Locomotion", "S_Step_Stone_05"),
		SAO_AUDIO_PATH("Locomotion", "S_Step_Stone_06")}},
	{ESaoSound::Jump, TEXT("Jump"), nullptr, {
		SAO_AUDIO_PATH("Locomotion", "S_Jump_01"),
		SAO_AUDIO_PATH("Locomotion", "S_Jump_02")}},
	{ESaoSound::Land, TEXT("Land"), nullptr, {
		SAO_AUDIO_PATH("Locomotion", "S_Land_01"),
		SAO_AUDIO_PATH("Locomotion", "S_Land_02")}},
	{ESaoSound::WindLoop, TEXT("WindLoop"), nullptr, {
		SAO_AUDIO_PATH("Locomotion", "S_Wind_Loop")}},

	// ------------------------------------------------------------------- бой
	{ESaoSound::SwingBlade, TEXT("SwingBlade"), TEXT("combat"), {
		SAO_AUDIO_PATH("Combat", "S_Swing_01"),
		SAO_AUDIO_PATH("Combat", "S_Swing_02"),
		SAO_AUDIO_PATH("Combat", "S_Swing_03"),
		SAO_AUDIO_PATH("Combat", "S_Swing_04"),
		SAO_AUDIO_PATH("Combat", "S_Swing_05"),
		SAO_AUDIO_PATH("Combat", "S_Swing_06"),
		SAO_AUDIO_PATH("Combat", "S_Swing_07")}},
	{ESaoSound::HitFlesh, TEXT("HitFlesh"), TEXT("combat"), {
		SAO_AUDIO_PATH("Combat", "S_HitFlesh_01"),
		SAO_AUDIO_PATH("Combat", "S_HitFlesh_02"),
		SAO_AUDIO_PATH("Combat", "S_HitFlesh_03")}},
	{ESaoSound::HitWood, TEXT("HitWood"), TEXT("combat"), {
		SAO_AUDIO_PATH("Combat", "S_HitWood_01"),
		SAO_AUDIO_PATH("Combat", "S_HitWood_02"),
		SAO_AUDIO_PATH("Combat", "S_HitWood_03")}},
	{ESaoSound::ShieldBlock, TEXT("ShieldBlock"), TEXT("combat"), {
		SAO_AUDIO_PATH("Combat", "S_ShieldBlock_01"),
		SAO_AUDIO_PATH("Combat", "S_ShieldBlock_02"),
		SAO_AUDIO_PATH("Combat", "S_ShieldBlock_03"),
		SAO_AUDIO_PATH("Combat", "S_ShieldBlock_04"),
		SAO_AUDIO_PATH("Combat", "S_ShieldBlock_05")}},
	{ESaoSound::GrabWeapon, TEXT("GrabWeapon"), nullptr, {
		SAO_AUDIO_PATH("Combat", "S_Grab_01"),
		SAO_AUDIO_PATH("Combat", "S_Grab_02")}},
	{ESaoSound::WeaponDrop, TEXT("WeaponDrop"), TEXT("world"), {
		SAO_AUDIO_PATH("Combat", "S_WeaponDrop_01"),
		SAO_AUDIO_PATH("Combat", "S_WeaponDrop_02")}},
	{ESaoSound::BladeTap, TEXT("BladeTap"), TEXT("world"), {
		SAO_AUDIO_PATH("Combat", "S_BladeTap_01"),
		SAO_AUDIO_PATH("Combat", "S_BladeTap_02")}},

	// -------------------------------------------------------------- существа
	{ESaoSound::Hoof, TEXT("Hoof"), TEXT("creature"), {
		SAO_AUDIO_PATH("Creatures", "S_Hoof_01"),
		SAO_AUDIO_PATH("Creatures", "S_Hoof_02"),
		SAO_AUDIO_PATH("Creatures", "S_Hoof_03"),
		SAO_AUDIO_PATH("Creatures", "S_Hoof_04"),
		SAO_AUDIO_PATH("Creatures", "S_Hoof_05"),
		SAO_AUDIO_PATH("Creatures", "S_Hoof_06")}},
	{ESaoSound::BoarRoar, TEXT("BoarRoar"), TEXT("creature"), {
		SAO_AUDIO_PATH("Creatures", "S_Boar_Roar_01"),
		SAO_AUDIO_PATH("Creatures", "S_Boar_Roar_02")}},
	{ESaoSound::BoarSnarl, TEXT("BoarSnarl"), TEXT("creature"), {
		SAO_AUDIO_PATH("Creatures", "S_Boar_Snarl_01"),
		SAO_AUDIO_PATH("Creatures", "S_Boar_Snarl_02")}},
	{ESaoSound::BoarBite, TEXT("BoarBite"), TEXT("creature"), {
		SAO_AUDIO_PATH("Creatures", "S_Boar_Bite_01")}},
	{ESaoSound::BoarHurt, TEXT("BoarHurt"), TEXT("creature"), {
		SAO_AUDIO_PATH("Creatures", "S_Boar_Hurt_01"),
		SAO_AUDIO_PATH("Creatures", "S_Boar_Hurt_02")}},
	{ESaoSound::MobAttack, TEXT("MobAttack"), TEXT("creature"), {
		SAO_AUDIO_PATH("Creatures", "S_Mob_Attack_01")}},
	{ESaoSound::MobHurt, TEXT("MobHurt"), TEXT("creature"), {
		SAO_AUDIO_PATH("Creatures", "S_Mob_Hurt_01")}},

	// ------------------------------------------------------- игрок и смерть
	{ESaoSound::PlayerHurt, TEXT("PlayerHurt"), nullptr, {
		SAO_AUDIO_PATH("Player", "S_PlayerHurt_01"),
		SAO_AUDIO_PATH("Player", "S_PlayerHurt_02")}},
	{ESaoSound::Heartbeat, TEXT("Heartbeat"), nullptr, {
		SAO_AUDIO_PATH("Player", "S_Heartbeat_Loop")}},
	{ESaoSound::Heal, TEXT("Heal"), nullptr, {
		SAO_AUDIO_PATH("Player", "S_Heal_01")}},
	{ESaoSound::MobGlitch, TEXT("MobGlitch"), TEXT("combat"), {
		SAO_AUDIO_PATH("Player", "S_Mob_Glitch")}},
	{ESaoSound::MobShatter, TEXT("MobShatter"), TEXT("combat"), {
		SAO_AUDIO_PATH("Player", "S_Mob_Shatter")}},
	{ESaoSound::PlayerShatter, TEXT("PlayerShatter"), nullptr, {
		SAO_AUDIO_PATH("Player", "S_Player_Shatter")}},
	{ESaoSound::Revive, TEXT("Revive"), nullptr, {
		SAO_AUDIO_PATH("Player", "S_Revive_01")}},

	// ----------------------------------------------------------------- скиллы
	{ESaoSound::SkillCharge, TEXT("SkillCharge"), nullptr, {
		SAO_AUDIO_PATH("Skills", "S_Skill_Charge")}},
	{ESaoSound::SkillReady, TEXT("SkillReady"), nullptr, {
		SAO_AUDIO_PATH("Skills", "S_Skill_Ready")}},
	{ESaoSound::SkillDash, TEXT("SkillDash"), nullptr, {
		SAO_AUDIO_PATH("Skills", "S_Skill_Dash")}},
	{ESaoSound::CrossWaveLaunch, TEXT("CrossWaveLaunch"), TEXT("combat"), {
		SAO_AUDIO_PATH("Skills", "S_CrossWave_Launch")}},
	{ESaoSound::CrossWaveHit, TEXT("CrossWaveHit"), TEXT("combat"), {
		SAO_AUDIO_PATH("Skills", "S_CrossWave_Hit")}},

	// --------------------------------------------------------------------- UI
	{ESaoSound::MenuOpen, TEXT("MenuOpen"), nullptr, {
		SAO_AUDIO_PATH("UI", "S_UI_MenuOpen")}},
	{ESaoSound::MenuClose, TEXT("MenuClose"), nullptr, {
		SAO_AUDIO_PATH("UI", "S_UI_MenuClose")}},
	{ESaoSound::UiClick, TEXT("UiClick"), nullptr, {
		SAO_AUDIO_PATH("UI", "S_UI_Click")}},
	{ESaoSound::UiSelect, TEXT("UiSelect"), nullptr, {
		SAO_AUDIO_PATH("UI", "S_UI_Select")}},
	{ESaoSound::UiBack, TEXT("UiBack"), nullptr, {
		SAO_AUDIO_PATH("UI", "S_UI_Back")}},
};

#undef SAO_AUDIO_PATH

static_assert(UE_ARRAY_COUNT(GDefaults) == static_cast<int32>(ESaoSound::Count),
	"Таблица звуков должна покрывать все ESaoSound");

/** SaoAudio.Status [1] — сколько звуков загружено и сколько раз что играло. */
void SaoAudioStatusCommand(const TArray<FString>& Args, UWorld* World)
{
	const bool bVerbose = Args.Num() > 0 && Args[0] != TEXT("0");
	if (const USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(World))
	{
		UE_LOG(LogSaoAudio, Display, TEXT("[SaoAudio.Status] %s"), *Audio->GetStatusString(bVerbose));
		return;
	}
	UE_LOG(LogSaoAudio, Warning, TEXT("[SaoAudio.Status] подсистема не найдена"));
}

/** SaoAudio.Play <Event> [Volume] — проверка конкретного события плейтестом. */
void SaoAudioPlayCommand(const TArray<FString>& Args, UWorld* World)
{
	USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(World);
	if (!Audio)
	{
		UE_LOG(LogSaoAudio, Warning, TEXT("[SaoAudio.Play] подсистема не найдена"));
		return;
	}
	if (Args.Num() == 0)
	{
		FString All;
		for (int32 i = 0; i < static_cast<int32>(ESaoSound::Count); ++i)
		{
			All += USaoAudioSubsystem::SoundToString(static_cast<ESaoSound>(i));
			All += TEXT(" ");
		}
		UE_LOG(LogSaoAudio, Display, TEXT("[SaoAudio.Play] события: %s"), *All);
		return;
	}
	ESaoSound Sound;
	if (!USaoAudioSubsystem::SoundFromString(Args[0], Sound))
	{
		UE_LOG(LogSaoAudio, Warning, TEXT("[SaoAudio.Play] неизвестное событие '%s'"), *Args[0]);
		return;
	}
	const float Volume = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 1.0f;
	Audio->PlaySfx(Sound, Volume);
	UE_LOG(LogSaoAudio, Display, TEXT("[SaoAudio.Play] %s volume=%.2f variants=%d"),
		USaoAudioSubsystem::SoundToString(Sound), Volume, Audio->GetVariantCount(Sound));
}

/** SaoAudio.Reload — перечитать [SaoVR.Audio] и заново загрузить банк. */
void SaoAudioReloadCommand(const TArray<FString>& Args, UWorld* World)
{
	if (USaoAudioSubsystem* Audio = USaoAudioSubsystem::Get(World))
	{
		Audio->ReloadBank();
		UE_LOG(LogSaoAudio, Display, TEXT("[SaoAudio.Reload] %s"), *Audio->GetStatusString(false));
	}
}

FAutoConsoleCommandWithWorldAndArgs GSaoAudioStatusCmd(
	TEXT("SaoAudio.Status"),
	TEXT("SaoAudio.Status [1] — состояние звуковой подсистемы (1 — по событиям)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoAudioStatusCommand));

FAutoConsoleCommandWithWorldAndArgs GSaoAudioPlayCmd(
	TEXT("SaoAudio.Play"),
	TEXT("SaoAudio.Play <Event> [Volume] — проиграть событие (проверка звука)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoAudioPlayCommand));

FAutoConsoleCommandWithWorldAndArgs GSaoAudioReloadCmd(
	TEXT("SaoAudio.Reload"),
	TEXT("SaoAudio.Reload — перечитать [SaoVR.Audio] и перезагрузить банк."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SaoAudioReloadCommand));
} // namespace

void USaoAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	Random.Initialize(static_cast<int32>(FPlatformTime::Cycles()));
	LoadCategoryVolumes();

	// Затухание — рантайм-объекты, а не ассеты: меньше зависимостей и одна точка настройки.
	AttenCombat = MakeAttenuation(2800.0f, 140.0f);
	AttenCreature = MakeAttenuation(3500.0f, 220.0f);
	AttenWorld = MakeAttenuation(1600.0f, 60.0f);

	LoadBank();
}

void USaoAudioSubsystem::Deinitialize()
{
	Banks.Reset();
	AttenCombat = nullptr;
	AttenCreature = nullptr;
	AttenWorld = nullptr;
	bLoaded = false;
	Super::Deinitialize();
}

USaoAudioSubsystem* USaoAudioSubsystem::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}
	const UWorld* World = WorldContext->GetWorld();
	return World ? World->GetSubsystem<USaoAudioSubsystem>() : nullptr;
}

void USaoAudioSubsystem::LoadCategoryVolumes()
{
	GConfig->GetFloat(GAudioSection, TEXT("MasterVolume"), MasterVolume, GGameIni);
	GConfig->GetFloat(GAudioSection, TEXT("FootstepVolume"), FootstepVolume, GGameIni);
	GConfig->GetFloat(GAudioSection, TEXT("UiVolume"), UiVolume, GGameIni);
	MasterVolume = FMath::Clamp(MasterVolume, 0.0f, 2.0f);
	FootstepVolume = FMath::Clamp(FootstepVolume, 0.0f, 2.0f);
	UiVolume = FMath::Clamp(UiVolume, 0.0f, 2.0f);
}

USoundAttenuation* USaoAudioSubsystem::MakeAttenuation(float FalloffCm, float SphereRadiusCm)
{
	USoundAttenuation* Atten = NewObject<USoundAttenuation>(this);
	FSoundAttenuationSettings& S = Atten->Attenuation;
	S.bAttenuate = true;
	S.bSpatialize = true;
	S.bAttenuateWithLPF = true;
	S.bApplyNormalizationToStereoSounds = true;
	S.DistanceAlgorithm = EAttenuationDistanceModel::Linear;
	S.AttenuationShape = EAttenuationShape::Sphere;
	S.AttenuationShapeExtents = FVector(SphereRadiusCm, SphereRadiusCm, SphereRadiusCm);
	S.FalloffDistance = FalloffCm;
	return Atten;
}

void USaoAudioSubsystem::LoadBank()
{
	Banks.Reset();
	LoadedVariants = 0;
	ExpectedVariants = 0;
	PlayedTotal = 0;

	for (int32 Index = 0; Index < static_cast<int32>(ESaoSound::Count); ++Index)
	{
		const FSoundDefaults& Def = GDefaults[Index];
		FSaoSoundBank& Bank = Banks.Add(static_cast<uint8>(Def.Sound));

		if (Def.Attenuation && FCString::Stricmp(Def.Attenuation, TEXT("combat")) == 0)
		{
			Bank.Attenuation = AttenCombat;
		}
		else if (Def.Attenuation && FCString::Stricmp(Def.Attenuation, TEXT("creature")) == 0)
		{
			Bank.Attenuation = AttenCreature;
		}
		else if (Def.Attenuation && FCString::Stricmp(Def.Attenuation, TEXT("world")) == 0)
		{
			Bank.Attenuation = AttenWorld;
		}

		// Сначала пути по умолчанию, потом — переопределение из ini (через запятую).
		TArray<FString> Paths;
		for (const TCHAR* Path : Def.Paths)
		{
			if (Path && *Path)
			{
				Paths.Add(Path);
			}
		}

		FString Override;
		if (GConfig->GetString(GAudioSection, Def.Key, Override, GGameIni) && !Override.IsEmpty())
		{
			TArray<FString> Parts;
			Override.ParseIntoArray(Parts, TEXT(","), true);
			if (Parts.Num() > 0)
			{
				Paths = MoveTemp(Parts);
			}
		}

		ExpectedVariants += Paths.Num();
		for (const FString& Path : Paths)
		{
			USoundBase* Sound = LoadObject<USoundBase>(nullptr, *Path.TrimStartAndEnd());
			if (Sound)
			{
				Bank.Sounds.Add(Sound);
				++LoadedVariants;
			}
			else
			{
				UE_LOG(LogSaoAudio, Warning, TEXT("не найден звук %s (%s)"),
					*Path, SoundToString(Def.Sound));
			}
		}

		if (Bank.Sounds.Num() == 0)
		{
			UE_LOG(LogSaoAudio, Warning, TEXT("событие %s молчит: 0 вариантов"),
				SoundToString(Def.Sound));
		}
	}

	bLoaded = true;
	UE_LOG(LogSaoAudio, Log, TEXT("банк загружен: события=%d/%d варианты=%d/%d"),
		Banks.Num() - CountMissingEvents(), static_cast<int32>(ESaoSound::Count),
		LoadedVariants, ExpectedVariants);
}

void USaoAudioSubsystem::ReloadBank()
{
	LoadCategoryVolumes();
	LoadBank();
}

USoundBase* USaoAudioSubsystem::PickVariant(ESaoSound Sound)
{
	FSaoSoundBank* Bank = Banks.Find(static_cast<uint8>(Sound));
	if (!Bank || Bank->Sounds.Num() == 0)
	{
		return nullptr;
	}
	// Один вариант — без броска: так проще воспроизводить тесты.
	if (Bank->Sounds.Num() == 1)
	{
		return Bank->Sounds[0].Get();
	}
	const int32 Index = Random.RandRange(0, Bank->Sounds.Num() - 1);
	return Bank->Sounds[Index].Get();
}

float USaoAudioSubsystem::GetCategoryVolume(ESaoSound Sound) const
{
	switch (Sound)
	{
	case ESaoSound::StepStone:
	case ESaoSound::Jump:
	case ESaoSound::Land:
	case ESaoSound::WindLoop:
		return FootstepVolume;
	case ESaoSound::MenuOpen:
	case ESaoSound::MenuClose:
	case ESaoSound::UiClick:
	case ESaoSound::UiSelect:
	case ESaoSound::UiBack:
		return UiVolume;
	default:
		return 1.0f;
	}
}

void USaoAudioSubsystem::PlaySfx(ESaoSound Sound, float Volume, float PitchJitter)
{
	if (!bLoaded)
	{
		return;
	}
	USoundBase* Asset = PickVariant(Sound);
	FSaoSoundBank* Bank = Banks.Find(static_cast<uint8>(Sound));
	if (!Asset || !Bank)
	{
		return;
	}

	const float FinalVolume = FMath::Clamp(Volume * GetCategoryVolume(Sound) * MasterVolume, 0.0f, 2.0f);
	const float Pitch = FMath::Clamp(1.0f + Random.FRandRange(-PitchJitter, PitchJitter), 0.25f, 4.0f);
	UGameplayStatics::PlaySound2D(this, Asset, FinalVolume, Pitch);
	++Bank->PlayCount;
	++PlayedTotal;
}

void USaoAudioSubsystem::PlaySfxAt(ESaoSound Sound, const FVector& Location, float Volume,
	float PitchJitter)
{
	if (!bLoaded)
	{
		return;
	}
	USoundBase* Asset = PickVariant(Sound);
	FSaoSoundBank* Bank = Banks.Find(static_cast<uint8>(Sound));
	if (!Asset || !Bank)
	{
		return;
	}

	const float FinalVolume = FMath::Clamp(Volume * GetCategoryVolume(Sound) * MasterVolume, 0.0f, 2.0f);
	const float Pitch = FMath::Clamp(1.0f + Random.FRandRange(-PitchJitter, PitchJitter), 0.25f, 4.0f);
	UGameplayStatics::PlaySoundAtLocation(this, Asset, Location, FRotator::ZeroRotator,
		FinalVolume, Pitch, 0.0f, Bank->Attenuation);
	++Bank->PlayCount;
	++PlayedTotal;
}

bool USaoAudioSubsystem::IsLoaded(ESaoSound Sound) const
{
	return GetVariantCount(Sound) > 0;
}

int32 USaoAudioSubsystem::GetVariantCount(ESaoSound Sound) const
{
	const FSaoSoundBank* Bank = Banks.Find(static_cast<uint8>(Sound));
	return Bank ? Bank->Sounds.Num() : 0;
}

USoundBase* USaoAudioSubsystem::GetSoundAsset(ESaoSound Sound) const
{
	const FSaoSoundBank* Bank = Banks.Find(static_cast<uint8>(Sound));
	return (Bank && Bank->Sounds.Num() > 0) ? Bank->Sounds[0].Get() : nullptr;
}

int32 USaoAudioSubsystem::GetPlayCount(ESaoSound Sound) const
{
	const FSaoSoundBank* Bank = Banks.Find(static_cast<uint8>(Sound));
	return Bank ? Bank->PlayCount : 0;
}

int32 USaoAudioSubsystem::CountMissingEvents() const
{
	int32 Missing = 0;
	for (int32 Index = 0; Index < static_cast<int32>(ESaoSound::Count); ++Index)
	{
		if (!IsLoaded(static_cast<ESaoSound>(Index)))
		{
			++Missing;
		}
	}
	return Missing;
}

FString USaoAudioSubsystem::GetStatusString(bool bVerbose) const
{
	FString Result = FString::Printf(TEXT("loaded=%d/%d events=%d/%d played=%d"),
		LoadedVariants, ExpectedVariants,
		static_cast<int32>(ESaoSound::Count) - CountMissingEvents(),
		static_cast<int32>(ESaoSound::Count), PlayedTotal);

	if (bVerbose)
	{
		for (int32 Index = 0; Index < static_cast<int32>(ESaoSound::Count); ++Index)
		{
			const ESaoSound Sound = static_cast<ESaoSound>(Index);
			Result += FString::Printf(TEXT("\n  %-16s variants=%d played=%d"),
				SoundToString(Sound), GetVariantCount(Sound), GetPlayCount(Sound));
		}
	}
	return Result;
}

const TCHAR* USaoAudioSubsystem::SoundToString(ESaoSound Sound)
{
	switch (Sound)
	{
	case ESaoSound::StepStone: return TEXT("StepStone");
	case ESaoSound::Jump: return TEXT("Jump");
	case ESaoSound::Land: return TEXT("Land");
	case ESaoSound::WindLoop: return TEXT("WindLoop");
	case ESaoSound::SwingBlade: return TEXT("SwingBlade");
	case ESaoSound::HitFlesh: return TEXT("HitFlesh");
	case ESaoSound::HitWood: return TEXT("HitWood");
	case ESaoSound::ShieldBlock: return TEXT("ShieldBlock");
	case ESaoSound::GrabWeapon: return TEXT("GrabWeapon");
	case ESaoSound::WeaponDrop: return TEXT("WeaponDrop");
	case ESaoSound::BladeTap: return TEXT("BladeTap");
	case ESaoSound::Hoof: return TEXT("Hoof");
	case ESaoSound::BoarRoar: return TEXT("BoarRoar");
	case ESaoSound::BoarSnarl: return TEXT("BoarSnarl");
	case ESaoSound::BoarBite: return TEXT("BoarBite");
	case ESaoSound::BoarHurt: return TEXT("BoarHurt");
	case ESaoSound::MobAttack: return TEXT("MobAttack");
	case ESaoSound::MobHurt: return TEXT("MobHurt");
	case ESaoSound::PlayerHurt: return TEXT("PlayerHurt");
	case ESaoSound::Heartbeat: return TEXT("Heartbeat");
	case ESaoSound::Heal: return TEXT("Heal");
	case ESaoSound::MobGlitch: return TEXT("MobGlitch");
	case ESaoSound::MobShatter: return TEXT("MobShatter");
	case ESaoSound::PlayerShatter: return TEXT("PlayerShatter");
	case ESaoSound::Revive: return TEXT("Revive");
	case ESaoSound::SkillCharge: return TEXT("SkillCharge");
	case ESaoSound::SkillReady: return TEXT("SkillReady");
	case ESaoSound::SkillDash: return TEXT("SkillDash");
	case ESaoSound::CrossWaveLaunch: return TEXT("CrossWaveLaunch");
	case ESaoSound::CrossWaveHit: return TEXT("CrossWaveHit");
	case ESaoSound::MenuOpen: return TEXT("MenuOpen");
	case ESaoSound::MenuClose: return TEXT("MenuClose");
	case ESaoSound::UiClick: return TEXT("UiClick");
	case ESaoSound::UiSelect: return TEXT("UiSelect");
	case ESaoSound::UiBack: return TEXT("UiBack");
	default: return TEXT("?");
	}
}

bool USaoAudioSubsystem::SoundFromString(const FString& Name, ESaoSound& OutSound)
{
	for (int32 Index = 0; Index < static_cast<int32>(ESaoSound::Count); ++Index)
	{
		const ESaoSound Sound = static_cast<ESaoSound>(Index);
		if (Name.Equals(SoundToString(Sound), ESearchCase::IgnoreCase))
		{
			OutSound = Sound;
			return true;
		}
	}
	return false;
}