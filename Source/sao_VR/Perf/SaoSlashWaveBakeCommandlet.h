#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "SaoSlashWaveBakeCommandlet.generated.h"

/**
 * Генерирует ассеты закруглённых серповидных полосок 2-го скилла (Двойной удар):
 *   - /Game/Skills/Materials/M_SaoSlashWave (аддитивный unlit two-sided материал)
 *   - /Game/Skills/Meshes/SM_SaoSlashArc (закруглённый серповидный меш дуги)
 *   - /Game/Skills/VFX/NS_SaoSlashWave (система Niagara с MeshRenderer + WindWake)
 *
 * Запуск: UnrealEditor-Cmd.exe sao_VR.uproject -run=SaoSlashWaveBake [-DumpOnly] [-Reset]
 */
UCLASS()
class USaoSlashWaveBakeCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
