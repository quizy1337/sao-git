#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "SaoInventoryVfxBakeCommandlet.generated.h"

/**
 * Bakes /Game/SaoAssets/Effects/VFX/NS_SaoInventoryAbsorb — a local-space CPU
 * Niagara system that spawns blue crystals on the SURFACE of an arbitrary item
 * mesh, holds them briefly, then spirals them into the menu panel.
 *
 * Runtime contract (set BEFORE Activate):
 *   User.ItemMesh : Static Mesh Data Interface. The runtime overrides it with
 *     UNiagaraFunctionLibrary::OverrideSystemUserVariableStaticMesh(Component,
 *     TEXT("User.ItemMesh"), Mesh), so the system samples the real item geometry.
 *   User.ParticleCount : int32, default 1100, hard cap 1800.
 *   User.AttractorPosition : Vector3, local centimeters, updated while menu moves.
 *   User.Duration : float seconds, default 1.0, minimum 0.25.
 *   User.ShardSize : float, maximum crystal dimension in centimeters, default 0.9.
 *
 * UnrealEditor-Cmd.exe sao_VR.uproject -run=SaoInventoryVfxBake
 *     [-DumpOnly] [-Reset]
 * Run with a real RHI (not -NullRHI). Compile/save failures return nonzero.
 * -Reset only rebuilds this inventory output and never deletes source assets.
 */
UCLASS()
class USaoInventoryVfxBakeCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
