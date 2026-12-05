#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "SaoPaletteBakeCommandlet.generated.h"

/**
 * Пишет per-face индекс палитры в UV0.x и vertex color меша (Interchange это не переносит).
 * Запуск: -run=SaoPaletteBake -PaletteJson=<json> [-DryRun]
 */
UCLASS()
class USaoPaletteBakeCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};