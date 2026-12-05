#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "SaoDeathVfxBakeCommandlet.generated.h"

/**
 * Генерирует ассеты Niagara-эффектов смерти в стиле SAO:
 *   - /Game/SaoAssets/Effects/Meshes/SM_SaoGlitchSlice
 *   - /Game/SaoAssets/Effects/Meshes/SM_SaoDeathShard
 *   - /Game/SaoAssets/Effects/Materials/M_SaoGlitchSlice
 *   - /Game/SaoAssets/Effects/Materials/M_SaoDeathShard
 *   - /Game/SaoAssets/Effects/Materials/M_SaoDeathSpark
 *   - /Game/SaoAssets/Effects/VFX/NS_SaoDeathGlitch
 *   - /Game/SaoAssets/Effects/VFX/NS_SaoDeathShards
 *
 * Запуск (без -NullRHI, чтобы скомпилировались шейдеры NiagaraMeshParticles):
 *   UnrealEditor-Cmd.exe sao_VR.uproject -run=SaoDeathVfxBake [-DumpOnly] [-Reset]
 */
UCLASS()
class USaoDeathVfxBakeCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
