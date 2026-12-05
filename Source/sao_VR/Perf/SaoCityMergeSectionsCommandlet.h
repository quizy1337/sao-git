#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "SaoCityMergeSectionsCommandlet.generated.h"

/**
 * Сливает все секции StaticMesh в одну по JSON-карте вариантов.
 *
 * Для каждой записи карты:
 *   - берёт исходный меш /Game/SaoAssets/City/Town500m/Meshes/<base>, его LOD0 MeshDescription;
 *   - переносит вершины/vertex-instances/полигоны как есть (нормали, тангенты, UV0 сохраняются);
 *   - переводит ВСЕ полигоны в один polygon group (=> ровно 1 секция);
 *   - пишет на каждый vertex instance параметры слота:
 *       VertexColor.rgb = цвет слота (sRGB 0..1),
 *       VertexColor.a   = layer / 10,
 *       UV1 = (blend, uvTiling), UV2 = (roughness, metallic), UV3.x = gain;
 *   - ставит один слот материала (master из карты) и собирает меш BuildFromStaticMeshDescriptions;
 *   - сохраняет ассет в /Game/SaoAssets/City/Town500m/MeshesMerged/<mesh>.
 *
 * Запуск:
 *   UnrealEditor-Cmd.exe sao_VR.uproject -run=SaoCityMergeSections
 *     [-Map=<путь к merged_variants.json>] [-OutDir=<пакет>] [-Master=<имя или пакет>]
 *     [-Only=<подстрока ключа>] [-Limit=<N>] [-DryRun] [-SkipExisting] [-NoGC]
 *
 * Формат карты (оба поддерживаются):
 *   { "<base>|<mat>|...": { "mesh": "...", "master": "...", "slots": [ {...}, ... ] }, ... }
 *   [ { "key": "<base>|<mat>|...", "mesh": "...", ... }, ... ]
 * Слот: {"color":[r,g,b], "gain":f, "layer":0..9, "blend":f, "uv":f, "rough":f, "metal":f}
 */
UCLASS()
class USaoCityMergeSectionsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};