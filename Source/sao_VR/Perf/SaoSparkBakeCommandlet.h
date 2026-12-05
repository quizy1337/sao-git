#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "SaoSparkBakeCommandlet.generated.h"

/**
 * Генерирует /Game/SaoAssets/Combat/VFX/NS_SaoSparks на базе шаблона DirectionalBurst
 * с пользовательскими параметрами User.SpawnCount, User.SparkSpeed, User.SparkLifetime, User.SparkColor.
 * Запуск: UnrealEditor-Cmd.exe <uproject> -run=SaoSparkBake [-DumpOnly] [-Reset]
 */
UCLASS()
class USaoSparkBakeCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
