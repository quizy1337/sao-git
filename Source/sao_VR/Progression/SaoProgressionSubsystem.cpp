// Copyright Epic Games, Inc. All Rights Reserved.

#include "Progression/SaoProgressionSubsystem.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Health/HealthComponent.h"
#include "HUD/SaoKillResultTypes.h"
#include "Logging/SaoLogMacros.h"
#include "Misc/ConfigCacheIni.h"
#include "SaoVRLog.h"
#include "VRPlayerPawn.h"

namespace
{
	const TCHAR* const ProgressionIniSection = TEXT("SaoVR.Progression");
}

bool USaoProgressionSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	if (const UGameInstance* GI = Cast<UGameInstance>(Outer))
	{
		if (const UWorld* World = GI->GetWorld())
		{
			return World->GetNetMode() != NM_DedicatedServer;
		}
	}
	return true;
}

void USaoProgressionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	LoadConfig();
	ResetProgression();
	SAO_LOG(LogSaoVR, Log, TEXT("[SaoProg] initialized (%s)"), *GetStatusString());
}

void USaoProgressionSubsystem::Deinitialize()
{
	BoundPawn.Reset();
	OnProgressionChanged.Clear();
	Super::Deinitialize();
}

void USaoProgressionSubsystem::LoadConfig()
{
	if (!GConfig)
	{
		return;
	}

	GConfig->GetInt(ProgressionIniSection, TEXT("StartingLevel"), StartingLevel, GGameIni);
	GConfig->GetInt(ProgressionIniSection, TEXT("StartingSkillPoints"), StartingSkillPoints, GGameIni);
	GConfig->GetInt(ProgressionIniSection, TEXT("BaseExpPerLevel"), BaseExpPerLevel, GGameIni);
	GConfig->GetInt(ProgressionIniSection, TEXT("ExpStepPerLevel"), ExpStepPerLevel, GGameIni);

	StartingLevel = FMath::Max(1, StartingLevel);
	StartingSkillPoints = FMath::Max(0, StartingSkillPoints);
	BaseExpPerLevel = FMath::Max(50, BaseExpPerLevel);
	ExpStepPerLevel = FMath::Max(25, ExpStepPerLevel);
}

const TArray<FSaoProgressionNodeDef>& USaoProgressionSubsystem::GetNodeDefs()
{
	// Центр графа = (0, 0) локально в области графа. Радиус внутреннего кольца ~144 px,
	// внешнего ромба ~237..250 px — между любыми соседними узлами >= 144 px (8.6 см в мире).
	static const TArray<FSaoProgressionNodeDef> Defs = []()
	{
		TArray<FSaoProgressionNodeDef> List;
		List.Reserve(NodeCount);

		List.Add(FSaoProgressionNodeDef{
			0, FName(TEXT("Core")),
			TEXT("SOUL CORE"), TEXT("CORE"), TEXT("STATUS"),
			TEXT("Neural Core linking body, blade mastery, sword arts and agility."),
			TEXT("Central Link — Boosts unlocked branches"),
			TEXT("/Game/Menu/Textures/T_Pack_user.T_Pack_user"),
			ESaoProgressionBranch::Core,
			FVector2f(0.0f, 0.0f), 44.0f, 1, 0, INDEX_NONE, INDEX_NONE
		});

		List.Add(FSaoProgressionNodeDef{
			1, FName(TEXT("VitalFrame")),
			TEXT("VITAL FRAME"), TEXT("VITAL"), TEXT("VITALITY"),
			TEXT("Reinforces avatar vital resilience and increases maximum hit points."),
			TEXT("+40 Max HP per rank"),
			TEXT("/Game/Menu/Textures/T_Pack_file-heart.T_Pack_file-heart"),
			ESaoProgressionBranch::Vitality,
			FVector2f(-108.0f, -96.0f), 36.0f, 3, 1, 0, INDEX_NONE
		});

		List.Add(FSaoProgressionNodeDef{
			2, FName(TEXT("KeenEdge")),
			TEXT("KEEN EDGE"), TEXT("BLADE"), TEXT("BLADE"),
			TEXT("Sharpens weapon strike multiplier across every melee swing."),
			TEXT("+20% Sword Damage per rank"),
			TEXT("/Game/Menu/Textures/T_Pack_knife.T_Pack_knife"),
			ESaoProgressionBranch::Blade,
			FVector2f(108.0f, -96.0f), 36.0f, 3, 1, 0, INDEX_NONE
		});

		List.Add(FSaoProgressionNodeDef{
			3, FName(TEXT("SwordArt")),
			TEXT("SWORD ART"), TEXT("ARTS"), TEXT("SKILL"),
			TEXT("Amplifies Sonic Leap & Cross Strike offensive force."),
			TEXT("+20% Skill Power per rank"),
			TEXT("/Game/Menu/Textures/T_Pack_impact.T_Pack_impact"),
			ESaoProgressionBranch::Skill,
			FVector2f(108.0f, 96.0f), 36.0f, 3, 1, 0, INDEX_NONE
		});

		List.Add(FSaoProgressionNodeDef{
			4, FName(TEXT("WindStep")),
			TEXT("WIND STEP"), TEXT("AGILITY"), TEXT("AGILITY"),
			TEXT("Improves footwork velocity and compresses skill charge stance."),
			TEXT("+10% Move Speed, +12% Charge Rate"),
			TEXT("/Game/Menu/Textures/T_Pack_footprints.T_Pack_footprints"),
			ESaoProgressionBranch::Agility,
			FVector2f(-108.0f, 96.0f), 36.0f, 3, 1, 0, INDEX_NONE
		});

		List.Add(FSaoProgressionNodeDef{
			5, FName(TEXT("AincradAegis")),
			TEXT("AINCRAD AEGIS"), TEXT("AEGIS"), TEXT("VITALITY"),
			TEXT("Apex vitality guard: surges Max HP and restores life on mob shatter."),
			TEXT("+80 Max HP & +15 Heal on Kill"),
			TEXT("/Game/Menu/Textures/T_Pack_user-shield.T_Pack_user-shield"),
			ESaoProgressionBranch::Vitality,
			FVector2f(0.0f, -225.0f), 38.0f, 2, 1, 1, 2
		});

		List.Add(FSaoProgressionNodeDef{
			6, FName(TEXT("TempestFlow")),
			TEXT("TEMPEST FLOW"), TEXT("TEMPEST"), TEXT("AGILITY"),
			TEXT("High-speed neural reflex linking vitality and rapid stance ignition."),
			TEXT("+12% Walk Speed, +22% Charge Rate"),
			TEXT("/Game/Menu/Textures/T_Pack_raise.T_Pack_raise"),
			ESaoProgressionBranch::Agility,
			FVector2f(-238.0f, 0.0f), 38.0f, 2, 1, 1, 4
		});

		List.Add(FSaoProgressionNodeDef{
			7, FName(TEXT("VorpalStrike")),
			TEXT("VORPAL STRIKE"), TEXT("VORPAL"), TEXT("BLADE"),
			TEXT("Apex blade discipline: widens lunge hitbox and lunges faster."),
			TEXT("+30% Lunge Hitbox, +20% Lunge Speed"),
			TEXT("/Game/Menu/Textures/T_Pack_crossed.T_Pack_crossed"),
			ESaoProgressionBranch::Blade,
			FVector2f(238.0f, 0.0f), 38.0f, 2, 1, 2, 3
		});

		List.Add(FSaoProgressionNodeDef{
			8, FName(TEXT("DualCross")),
			TEXT("DUAL CROSS"), TEXT("CROSS"), TEXT("SKILL"),
			TEXT("Horizontal Square mastery: unleashes heavier, longer crescent waves."),
			TEXT("+40% Wave Damage, +200 cm Wave Range"),
			TEXT("/Game/Menu/Textures/T_Pack_matrix.T_Pack_matrix"),
			ESaoProgressionBranch::Skill,
			FVector2f(0.0f, 225.0f), 38.0f, 2, 1, 3, 4
		});

		return List;
	}();

	return Defs;
}

const TArray<FSaoProgressionEdgeDef>& USaoProgressionSubsystem::GetEdgeDefs()
{
	static const TArray<FSaoProgressionEdgeDef> Edges = {
		{ 0, 1 }, { 0, 2 }, { 0, 3 }, { 0, 4 },
		{ 1, 5 }, { 2, 5 },
		{ 1, 6 }, { 4, 6 },
		{ 2, 7 }, { 3, 7 },
		{ 3, 8 }, { 4, 8 }
	};
	return Edges;
}

void USaoProgressionSubsystem::BindPawn(AVRPlayerPawn* Pawn)
{
	BoundPawn = Pawn;
	ApplyToBoundPawn();
}

int32 USaoProgressionSubsystem::GetExpToNextLevel() const
{
	return BaseExpPerLevel + (FMath::Max(1, Level) - 1) * ExpStepPerLevel;
}

int32 USaoProgressionSubsystem::GetNodeRank(int32 NodeId) const
{
	return (NodeId >= 0 && NodeId < NodeCount) ? Ranks[NodeId] : 0;
}

bool USaoProgressionSubsystem::IsNodeUnlockedByGraph(int32 NodeId) const
{
	const TArray<FSaoProgressionNodeDef>& Defs = GetNodeDefs();
	if (!Defs.IsValidIndex(NodeId))
	{
		return false;
	}
	const FSaoProgressionNodeDef& Def = Defs[NodeId];
	if (Def.PrereqA == INDEX_NONE && Def.PrereqB == INDEX_NONE)
	{
		return true;
	}
	if (Def.PrereqA != INDEX_NONE && GetNodeRank(Def.PrereqA) >= 1)
	{
		return true;
	}
	if (Def.PrereqB != INDEX_NONE && GetNodeRank(Def.PrereqB) >= 1)
	{
		return true;
	}
	return false;
}

bool USaoProgressionSubsystem::CanUpgradeNode(int32 NodeId, FString* OutReason) const
{
	const TArray<FSaoProgressionNodeDef>& Defs = GetNodeDefs();
	if (!Defs.IsValidIndex(NodeId))
	{
		if (OutReason) { *OutReason = TEXT("INVALID NODE"); }
		return false;
	}

	const FSaoProgressionNodeDef& Def = Defs[NodeId];
	if (NodeId == 0 || Def.CostSP <= 0)
	{
		if (OutReason) { *OutReason = TEXT("SELECT BRANCH NODE"); }
		return false;
	}

	if (!IsNodeUnlockedByGraph(NodeId))
	{
		if (OutReason)
		{
			const FString ReqA = Defs.IsValidIndex(Def.PrereqA) ? Defs[Def.PrereqA].ShortLabel : TEXT("");
			const FString ReqB = Defs.IsValidIndex(Def.PrereqB) ? Defs[Def.PrereqB].ShortLabel : TEXT("");
			*OutReason = ReqB.IsEmpty()
				? FString::Printf(TEXT("LOCKED — NEED %s"), *ReqA)
				: FString::Printf(TEXT("LOCKED — NEED %s OR %s"), *ReqA, *ReqB);
		}
		return false;
	}

	if (Ranks[NodeId] >= Def.MaxRank)
	{
		if (OutReason) { *OutReason = TEXT("MASTERED"); }
		return false;
	}

	if (SkillPoints < Def.CostSP)
	{
		if (OutReason) { *OutReason = FString::Printf(TEXT("NEED %d SP"), Def.CostSP); }
		return false;
	}

	if (OutReason)
	{
		*OutReason = FString::Printf(TEXT("AVAILABLE (%d SP)"), Def.CostSP);
	}
	return true;
}

bool USaoProgressionSubsystem::TryUpgradeNode(int32 NodeId, FString* OutMessage)
{
	FString Reason;
	if (!CanUpgradeNode(NodeId, &Reason))
	{
		if (OutMessage) { *OutMessage = Reason; }
		return false;
	}

	const TArray<FSaoProgressionNodeDef>& Defs = GetNodeDefs();
	const FSaoProgressionNodeDef& Def = Defs[NodeId];
	SkillPoints -= Def.CostSP;
	Ranks[NodeId] += 1;

	RecomputeBonuses();
	ApplyToBoundPawn();
	OnProgressionChanged.Broadcast();

	if (OutMessage)
	{
		*OutMessage = FString::Printf(TEXT("%s -> RANK %d/%d"), Def.Title, Ranks[NodeId], Def.MaxRank);
	}
	SAO_LOG(LogSaoVR, Log, TEXT("[SaoProg] upgraded node=%d (%s) rank=%d/%d sp=%d"),
		NodeId, Def.Title, Ranks[NodeId], Def.MaxRank, SkillPoints);
	return true;
}

void USaoProgressionSubsystem::GrantKillReward(const FSaoMobKillReward& Reward)
{
	const int32 GainedExp = FMath::Max(0, Reward.Exp);
	const int32 GainedCol = FMath::Max(0, Reward.Col);
	if (GainedExp == 0 && GainedCol == 0 && Bonuses.KillHealAmount <= 0.0f)
	{
		return;
	}

	Exp += GainedExp;
	Col += GainedCol;

	bool bLeveledUp = false;
	while (Exp >= GetExpToNextLevel())
	{
		Exp -= GetExpToNextLevel();
		Level += 1;
		SkillPoints += 1;
		bLeveledUp = true;
	}

	if (Bonuses.KillHealAmount > 0.0f)
	{
		if (AVRPlayerPawn* Pawn = BoundPawn.Get())
		{
			if (UHealthComponent* Health = Pawn->GetHealthComponent())
			{
				Health->Heal(Bonuses.KillHealAmount);
			}
		}
	}

	if (bLeveledUp)
	{
		ApplyToBoundPawn();
		SAO_LOG(LogSaoVR, Log, TEXT("[SaoProg] LEVEL UP! lv=%d sp=%d exp=%d/%d col=%d"),
			Level, SkillPoints, Exp, GetExpToNextLevel(), Col);
	}

	OnProgressionChanged.Broadcast();
}

void USaoProgressionSubsystem::AddSkillPoints(int32 Amount)
{
	SkillPoints = FMath::Max(0, SkillPoints + Amount);
	OnProgressionChanged.Broadcast();
	SAO_LOG(LogSaoVR, Log, TEXT("[SaoProg] sp=%d"), SkillPoints);
}

void USaoProgressionSubsystem::ResetProgression()
{
	Level = StartingLevel;
	Exp = 0;
	Col = 0;
	SkillPoints = StartingSkillPoints;

	Ranks[0] = 1;
	for (int32 i = 1; i < NodeCount; ++i)
	{
		Ranks[i] = 0;
	}

	RecomputeBonuses();
	ApplyToBoundPawn();
	OnProgressionChanged.Broadcast();
}

void USaoProgressionSubsystem::RecomputeBonuses()
{
	FSaoProgressionBonuses Next;
	Next.BonusMaxHealth = Ranks[1] * 40.0f + Ranks[5] * 80.0f;
	Next.SwordDamageScale = 1.0f + Ranks[2] * 0.20f;
	Next.SkillDamageScale = 1.0f + Ranks[3] * 0.20f + Ranks[8] * 0.40f;
	Next.CrossWaveRangeBonusCm = Ranks[8] * 200.0f;
	Next.MoveSpeedScale = 1.0f + Ranks[4] * 0.10f + Ranks[6] * 0.12f;
	Next.ChargeSpeedScale = 1.0f + Ranks[4] * 0.12f + Ranks[6] * 0.22f;
	Next.HitboxWidthScaleBonus = Ranks[7] * 0.30f;
	Next.LungeSpeedScale = 1.0f + Ranks[7] * 0.20f;
	Next.KillHealAmount = Ranks[5] * 15.0f;
	Bonuses = Next;
}

void USaoProgressionSubsystem::ApplyToBoundPawn()
{
	if (AVRPlayerPawn* Pawn = BoundPawn.Get())
	{
		Pawn->ApplyProgressionBonuses(Bonuses, Level);
	}
}

FSaoProgressionViewModel USaoProgressionSubsystem::BuildViewModel() const
{
	FSaoProgressionViewModel VM;
	VM.Level = Level;
	VM.Exp = Exp;
	VM.ExpToNextLevel = GetExpToNextLevel();
	VM.Col = Col;
	VM.SkillPoints = SkillPoints;
	for (int32 i = 0; i < NodeCount; ++i)
	{
		VM.Ranks[i] = Ranks[i];
	}
	VM.Bonuses = Bonuses;
	return VM;
}

FString USaoProgressionSubsystem::GetStatusString() const
{
	return FString::Printf(
		TEXT("lv=%d exp=%d/%d col=%d sp=%d ranks=[%d,%d,%d,%d,%d,%d,%d,%d,%d] hpBonus=+%.0f swd=%.2fx skl=%.2fx spd=%.2fx chg=%.2fx"),
		Level, Exp, GetExpToNextLevel(), Col, SkillPoints,
		Ranks[0], Ranks[1], Ranks[2], Ranks[3], Ranks[4], Ranks[5], Ranks[6], Ranks[7], Ranks[8],
		Bonuses.BonusMaxHealth, Bonuses.SwordDamageScale, Bonuses.SkillDamageScale,
		Bonuses.MoveSpeedScale, Bonuses.ChargeSpeedScale);
}
