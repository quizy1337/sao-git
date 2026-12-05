// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/SaoDamageModel.h"

#include "Misc/ConfigCacheIni.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoCombatModel, Log, All);

namespace
{
	FSaoCombatSettings GSaoCombatSettings;
	bool GSaoCombatSettingsLoaded = false;

	void LoadCombatSettings()
	{
		GSaoCombatSettings = FSaoCombatSettings();

		if (!GConfig)
		{
			return;
		}

		const TCHAR* Section = TEXT("SaoVR.Combat");
		GConfig->GetFloat(Section, TEXT("MaxSpeedMps"), GSaoCombatSettings.MaxSpeedMps, GGameIni);
		GConfig->GetFloat(Section, TEXT("MinSpeedMps"), GSaoCombatSettings.MinSpeedMps, GGameIni);
		GConfig->GetFloat(Section, TEXT("MinCoverageMultiplier"), GSaoCombatSettings.MinCoverageMultiplier, GGameIni);
		GConfig->GetFloat(Section, TEXT("LegsMultiplier"), GSaoCombatSettings.LegsMultiplier, GGameIni);
		GConfig->GetFloat(Section, TEXT("BodyMultiplier"), GSaoCombatSettings.BodyMultiplier, GGameIni);
		GConfig->GetFloat(Section, TEXT("HeadMultiplier"), GSaoCombatSettings.HeadMultiplier, GGameIni);
		GConfig->GetFloat(Section, TEXT("LegsTopFraction"), GSaoCombatSettings.LegsTopFraction, GGameIni);
		GConfig->GetFloat(Section, TEXT("BodyTopFraction"), GSaoCombatSettings.BodyTopFraction, GGameIni);

		// Мусор в ini не должен ломать бой: держим настройки в разумных рамках.
		GSaoCombatSettings.MaxSpeedMps = FMath::Max(GSaoCombatSettings.MaxSpeedMps, 0.01f);
		GSaoCombatSettings.MinSpeedMps = FMath::Clamp(GSaoCombatSettings.MinSpeedMps, 0.0f, GSaoCombatSettings.MaxSpeedMps - 0.01f);
		GSaoCombatSettings.MinCoverageMultiplier = FMath::Clamp(GSaoCombatSettings.MinCoverageMultiplier, 0.0f, 1.0f);
		GSaoCombatSettings.LegsTopFraction = FMath::Clamp(GSaoCombatSettings.LegsTopFraction, 0.0f, 0.98f);
		GSaoCombatSettings.BodyTopFraction = FMath::Clamp(GSaoCombatSettings.BodyTopFraction, GSaoCombatSettings.LegsTopFraction + 0.01f, 1.0f);

		GSaoCombatSettingsLoaded = true;
	}
}

const FSaoCombatSettings& USaoDamageModel::GetSettings()
{
	if (!GSaoCombatSettingsLoaded)
	{
		LoadCombatSettings();
	}
	return GSaoCombatSettings;
}

void USaoDamageModel::ResetSettings()
{
	GSaoCombatSettingsLoaded = false;
	LoadCombatSettings();
}

float USaoDamageModel::ComputeSpeedMultiplier(float TipSpeedMps, const FSaoCombatSettings& Settings)
{
	const float Span = FMath::Max(Settings.MaxSpeedMps - Settings.MinSpeedMps, 0.01f);
	return FMath::Clamp((TipSpeedMps - Settings.MinSpeedMps) / Span, 0.0f, 1.0f);
}

float USaoDamageModel::ComputeCoverageMultiplier(float CoverageCm, float BodyDiameterCm, const FSaoCombatSettings& Settings)
{
	const float Diameter = FMath::Max(BodyDiameterCm, 1.0f);
	const float Raw = FMath::Clamp(CoverageCm / Diameter, 0.0f, 1.0f);
	return FMath::Max(Raw, Settings.MinCoverageMultiplier);
}

ESaoHitZone USaoDamageModel::ZoneFromHeightFraction(float HeightFraction, const FSaoCombatSettings& Settings)
{
	const float Fraction = FMath::Clamp(HeightFraction, 0.0f, 1.0f);
	if (Fraction < Settings.LegsTopFraction)
	{
		return ESaoHitZone::Legs;
	}
	if (Fraction < Settings.BodyTopFraction)
	{
		return ESaoHitZone::Body;
	}
	return ESaoHitZone::Head;
}

ESaoHitZone USaoDamageModel::ZoneFromFractions(float HeightFraction, float LegsMaxFraction, float HeadMinFraction)
{
	const float Fraction = FMath::Clamp(HeightFraction, 0.0f, 1.0f);
	if (Fraction < LegsMaxFraction)
	{
		return ESaoHitZone::Legs;
	}
	if (Fraction < HeadMinFraction)
	{
		return ESaoHitZone::Body;
	}
	return ESaoHitZone::Head;
}

float USaoDamageModel::ZoneMultiplier(ESaoHitZone Zone, const FSaoCombatSettings& Settings)
{
	switch (Zone)
	{
	case ESaoHitZone::Legs:
		return Settings.LegsMultiplier;
	case ESaoHitZone::Head:
		return Settings.HeadMultiplier;
	case ESaoHitZone::Body:
	default:
		return Settings.BodyMultiplier;
	}
}

FSaoDamageBreakdown USaoDamageModel::Evaluate(
	float BaseDamage,
	float TipSpeedMps,
	float CoverageCm,
	float BodyDiameterCm,
	float HeightFraction)
{
	const FSaoCombatSettings& Settings = GetSettings();

	FSaoDamageBreakdown Result;
	Result.BaseDamage = BaseDamage;
	Result.TipSpeedMps = TipSpeedMps;
	Result.SpeedMultiplier = ComputeSpeedMultiplier(TipSpeedMps, Settings);
	Result.CoverageCm = CoverageCm;
	Result.CoverageMultiplier = ComputeCoverageMultiplier(CoverageCm, BodyDiameterCm, Settings);
	Result.HeightFraction = HeightFraction;
	Result.Zone = ZoneFromHeightFraction(HeightFraction, Settings);
	Result.ZoneMultiplier = ZoneMultiplier(Result.Zone, Settings);
	Result.FinalDamage = BaseDamage * Result.SpeedMultiplier * Result.CoverageMultiplier * Result.ZoneMultiplier;
	Result.bValid = true;
	return Result;
}

FSaoDamageBreakdown USaoDamageModel::EvaluateWithProfile(
	float BaseDamage,
	float TipSpeedMps,
	float CoverageCm,
	float BodyDiameterCm,
	float HeightFraction,
	float LegsMaxFraction,
	float HeadMinFraction)
{
	const FSaoCombatSettings& Settings = GetSettings();

	FSaoDamageBreakdown Result;
	Result.BaseDamage = BaseDamage;
	Result.TipSpeedMps = TipSpeedMps;
	Result.SpeedMultiplier = ComputeSpeedMultiplier(TipSpeedMps, Settings);
	Result.CoverageCm = CoverageCm;
	Result.CoverageMultiplier = ComputeCoverageMultiplier(CoverageCm, BodyDiameterCm, Settings);
	Result.HeightFraction = HeightFraction;
	Result.Zone = ZoneFromFractions(HeightFraction, LegsMaxFraction, HeadMinFraction);
	Result.ZoneMultiplier = ZoneMultiplier(Result.Zone, Settings);
	Result.FinalDamage = BaseDamage * Result.SpeedMultiplier * Result.CoverageMultiplier * Result.ZoneMultiplier;
	Result.bValid = true;
	return Result;
}

const TCHAR* USaoDamageModel::ZoneToString(ESaoHitZone Zone)
{
	switch (Zone)
	{
	case ESaoHitZone::Legs:
		return TEXT("Legs");
	case ESaoHitZone::Head:
		return TEXT("Head");
	case ESaoHitZone::Body:
	default:
		return TEXT("Body");
	}
}

FString FSaoDamageBreakdown::ToString() const
{
	return FString::Printf(
		TEXT("base %.1f x speed %.2f (%.2f m/s) x coverage %.2f (%.1f cm) x zone %s %.2f = %.2f"),
		BaseDamage,
		SpeedMultiplier,
		TipSpeedMps,
		CoverageMultiplier,
		CoverageCm,
		USaoDamageModel::ZoneToString(Zone),
		ZoneMultiplier,
		FinalDamage);
}