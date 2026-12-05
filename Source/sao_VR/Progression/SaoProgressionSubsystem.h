// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Progression/SaoProgressionTypes.h"
#include "SaoProgressionSubsystem.generated.h"

class AVRPlayerPawn;
struct FSaoMobKillReward;

DECLARE_MULTICAST_DELEGATE(FSaoProgressionChanged);

/**
 * Подсистема прокачки игрока (уровень, EXP, Col, очки навыков SP и граф созвездия из 9 узлов).
 *
 * Живёт на GameInstance (не тикает): хранит текущие ранги узлов, пересчитывает боевые бонусы,
 * принимает награды за убийство мобов (из USaoKillResultComponent) и сразу применяет изменения
 * к пешке, HUD, оружию и настройкам скиллов.
 */
UCLASS()
class SAO_VR_API USaoProgressionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 NodeCount = FSaoProgressionViewModel::NodeCount;
	static constexpr int32 EdgeCount = 12;

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Единый каталог 9 узлов графа (0 = Core, 1..4 = внутреннее кольцо, 5..8 = внешние вершины). */
	static const TArray<FSaoProgressionNodeDef>& GetNodeDefs();

	/** Список направленных связей (12 рёбер) между узлами графа. */
	static const TArray<FSaoProgressionEdgeDef>& GetEdgeDefs();

	/** Привязать локальную пешку игрока и сразу применить к ней актуальные статы/уровень. */
	void BindPawn(AVRPlayerPawn* Pawn);

	/** Начислить награду за убийство моба: EXP, Col, возможный Level Up (+SP) и лечение от Aegis. */
	void GrantKillReward(const FSaoMobKillReward& Reward);

	/** Проверить, можно ли прокачать узел NodeId; OutReason получает понятное для UI объяснение. */
	bool CanUpgradeNode(int32 NodeId, FString* OutReason = nullptr) const;

	/** Узел разблокирован по связям графа (имеет хотя бы одного открытого предка). */
	bool IsNodeUnlockedByGraph(int32 NodeId) const;

	/** Потратить SP на повышение ранга NodeId и сразу применить бонусы к игроку. */
	bool TryUpgradeNode(int32 NodeId, FString* OutMessage = nullptr);

	/** Начислить очки навыков (отладка / SaoProgGrantSP). */
	void AddSkillPoints(int32 Amount);

	/** Сбросить прогресс и узлы к начальным значениям из [SaoVR.Progression]. */
	void ResetProgression();

	int32 GetLevel() const { return Level; }
	int32 GetExp() const { return Exp; }
	int32 GetExpToNextLevel() const;
	int32 GetCol() const { return Col; }
	int32 GetSkillPoints() const { return SkillPoints; }
	int32 GetNodeRank(int32 NodeId) const;
	const FSaoProgressionBonuses& GetBonuses() const { return Bonuses; }

	/** Собрать снимок для виджета меню прокачки. */
	FSaoProgressionViewModel BuildViewModel() const;

	/** Отладочная сводка в лог для консоли SaoProgStatus. */
	FString GetStatusString() const;

	/** Вызывается после любого изменения уровня, SP, рангов или статов. */
	FSaoProgressionChanged OnProgressionChanged;

private:
	void LoadConfig();
	void RecomputeBonuses();
	void ApplyToBoundPawn();

	UPROPERTY(Transient)
	TWeakObjectPtr<AVRPlayerPawn> BoundPawn;

	int32 StartingLevel = 1;
	int32 StartingSkillPoints = 3;
	int32 BaseExpPerLevel = 250;
	int32 ExpStepPerLevel = 150;

	int32 Level = 1;
	int32 Exp = 0;
	int32 Col = 0;
	int32 SkillPoints = 3;
	int32 Ranks[NodeCount] = { 1, 0, 0, 0, 0, 0, 0, 0, 0 };

	FSaoProgressionBonuses Bonuses;
};
