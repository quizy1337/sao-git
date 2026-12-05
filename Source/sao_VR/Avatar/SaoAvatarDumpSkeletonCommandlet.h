// Copyright Epic Games, Inc. All Rights Reserved.
//
// Командлет разведки скелета: выгружает дерево костей SK_MannequinsXR в JSON.
//
// Зачем свой C++ вместо Python: ни Skeleton, ни SkeletalMesh не отдают в Python
// ни имён костей, ни референсной позы (проверено probe_reference.py: bones=0),
// а Blender-пайплайну нужны ровно имена + локальные rest-трансформы, чтобы
// построить арматуру 1:1 и нарезать процедурные кисти по настоящим костям.
//
// Запуск:
//   UnrealEditor-Cmd.exe <uproject> -run=SaoAvatarDumpSkeleton
//     [-Skeleton=/Game/XRMannequins/Meshes/SK_MannequinsXR.SK_MannequinsXR]
//     [-Out=Tools/avatar_pipeline/out/skeleton_SK_MannequinsXR.json]
//
// Файл содержит: имя, индекс родителя, локальную rest-позу (translation/rotation/
// scale) каждой кости в сантиметрах/кватернионе UE.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "SaoAvatarDumpSkeletonCommandlet.generated.h"

UCLASS()
class SAO_VR_API USaoAvatarDumpSkeletonCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	USaoAvatarDumpSkeletonCommandlet();

	virtual int32 Main(const FString& Params) override;
};