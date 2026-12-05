// РљРѕРјР°РЅРґР»РµС‚-Р±РµР№РєРµСЂ РїР°Р»РёС‚СЂС‹: РїРёС€РµС‚ РёРЅРґРµРєСЃ РїР°Р»РёС‚СЂС‹ РІ UV0.x Рё vertex color РїСЂСЏРјРѕ РІ StaticMesh.
// Р—Р°С‡РµРј: Interchange/legacy FBX РЅРµ РїРµСЂРµРЅРѕСЃСЏС‚ per-face Р°С‚СЂРёР±СѓС‚ РІ РјРµС€ (РїСЂРѕРІРµСЂРµРЅРѕ), Р° РјР°С‚РµСЂРёР°Р»
// РїР°Р»РёС‚СЂС‹ С‡РёС‚Р°РµС‚ UV0.x. JSON: {"meshes":[{"path":"/Game/...","lod0":[10,10,4,...],"lod1":[...]}]}
// Р—Р°РїСѓСЃРє: UnrealEditor-Cmd.exe <uproject> -run=SaoPaletteBake -PaletteJson=<path> [-DryRun]
#include "SaoPaletteBakeCommandlet.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoPaletteBake, Log, All);

namespace
{
	constexpr int32 kPaletteEntries = 128;

	// РџСЂРѕСЃС‚СЂР°РЅСЃС‚РІРµРЅРЅС‹Р№ РєР»СЋС‡: entry Р±РµСЂС‘С‚СЃСЏ Сѓ Р±Р»РёР¶Р°Р№С€РµРіРѕ С‚СЂРµСѓРіРѕР»СЊРЅРёРєР°-РґРѕРЅРѕСЂР°, Р° РЅРµ
	// РїРѕ РїРѕСЂСЏРґРєСѓ РїРѕР»РёРіРѕРЅРѕРІ (Interchange РјРѕР¶РµС‚ РїРµСЂРµСѓРїРѕСЂСЏРґРѕС‡РёС‚СЊ РїРѕР»РёРіРѕРЅС‹ РїСЂРё РёРјРїРѕСЂС‚Рµ).
	struct FCentroidPoint
	{
		FVector3d Center = FVector3d::ZeroVector;
		int32 Entry = 0;
	};

	FIntVector CentroidCell(const FVector3d& Center, double CellSize)
	{
		return FIntVector(
			FMath::FloorToInt(Center.X / CellSize),
			FMath::FloorToInt(Center.Y / CellSize),
			FMath::FloorToInt(Center.Z / CellSize));
	}
}

static int32 BakeCentroidsFromJson(const FString& JsonPath, bool bDryRun)
{
	FString Raw;
	if (!FFileHelper::LoadFileToString(Raw, *JsonPath))
	{
		UE_LOG(LogSaoPaletteBake, Error, TEXT("centroids: РЅРµ РїСЂРѕС‡РёС‚Р°РЅ %s"), *JsonPath);
		return 1;
	}
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		UE_LOG(LogSaoPaletteBake, Error, TEXT("centroids: JSON РЅРµ СЂР°Р·РѕР±СЂР°РЅ"));
		return 2;
	}
	const TSharedPtr<FJsonObject>* MeshesObj = nullptr;
	if (!Root->TryGetObjectField(TEXT("meshes"), MeshesObj) || !MeshesObj)
	{
		UE_LOG(LogSaoPaletteBake, Error, TEXT("centroids: РЅРµС‚ РѕР±СЉРµРєС‚Р° meshes"));
		return 3;
	}

	constexpr double CellSize = 10.0;
	int32 TotalMeshes = 0;
	int32 OkMeshes = 0;
	int32 FailedMeshes = 0;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*MeshesObj)->Values)
	{
		++TotalMeshes;
		const FString MeshName = Pair.Key;
		const TArray<TSharedPtr<FJsonValue>>& Rows = Pair.Value->AsArray();
		TArray<FCentroidPoint> Points;
		Points.Reserve(Rows.Num());
		for (const TSharedPtr<FJsonValue>& Row : Rows)
		{
			const TArray<TSharedPtr<FJsonValue>>& Values = Row->AsArray();
			if (Values.Num() < 4)
			{
				continue;
			}
			FCentroidPoint& Point = Points.AddDefaulted_GetRef();
			Point.Center = FVector3d(Values[0]->AsNumber(), Values[1]->AsNumber(), Values[2]->AsNumber());
			Point.Entry = static_cast<int32>(Values[3]->AsNumber());
		}

		TMap<FIntVector, TArray<int32>> Grid;
		Grid.Reserve(Points.Num());
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			Grid.FindOrAdd(CentroidCell(Points[Index].Center, CellSize)).Add(Index);
		}

		const FString MeshPath = FString::Printf(TEXT("/Game/SaoAssets/CityPalette/%s.%s"), *MeshName, *MeshName);
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *MeshPath);
		if (!Mesh)
		{
			UE_LOG(LogSaoPaletteBake, Error, TEXT("centroids: РјРµС€ РЅРµ РЅР°Р№РґРµРЅ %s"), *MeshPath);
			++FailedMeshes;
			continue;
		}

		bool bMeshOk = true;
		int32 LodsProcessed = 0;
		for (int32 Lod = 0; Lod < 3; ++Lod)
		{
			FMeshDescription* Desc = Mesh->GetMeshDescription(Lod);
			if (!Desc)
			{
				continue;
			}
			FStaticMeshAttributes Attributes(*Desc);
			Attributes.Register();
			TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
			if (UVs.GetNumChannels() == 0)
			{
				UE_LOG(LogSaoPaletteBake, Error, TEXT("%s LOD%d: РЅРµС‚ UV-РєР°РЅР°Р»РѕРІ"), *MeshName, Lod);
				bMeshOk = false;
				break;
			}
			TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();

			int32 PolyIndex = 0;
			for (const FPolygonID& PolyID : Desc->Polygons().GetElementIDs())
			{
				const TArray<FVertexInstanceID> Vids = Desc->GetPolygonVertexInstances(PolyID);
				FVector3d Center = FVector3d::ZeroVector;
				for (const FVertexInstanceID& Vid : Vids)
				{
					const auto Position = Desc->GetVertexPosition(Desc->GetVertexInstanceVertex(Vid));
					Center += FVector3d(Position.X, Position.Y, Position.Z);
				}
				Center /= static_cast<double>(FMath::Max(Vids.Num(), 1));

				int32 BestIndex = INDEX_NONE;
				double BestDistSq = TNumericLimits<double>::Max();
				const FIntVector BaseCell = CentroidCell(Center, CellSize);
				for (int32 Radius = 1; Radius <= 6 && BestIndex == INDEX_NONE; ++Radius)
				{
					for (int32 dz = -Radius; dz <= Radius; ++dz)
					{
						for (int32 dy = -Radius; dy <= Radius; ++dy)
						{
							for (int32 dx = -Radius; dx <= Radius; ++dx)
							{
								const TArray<int32>* Bucket = Grid.Find(BaseCell + FIntVector(dx, dy, dz));
								if (!Bucket)
								{
									continue;
								}
								for (const int32 PointIndex : *Bucket)
								{
									const double DistSq = FVector3d::DistSquared(Points[PointIndex].Center, Center);
									if (DistSq < BestDistSq)
									{
										BestDistSq = DistSq;
										BestIndex = PointIndex;
									}
								}
							}
						}
					}
				}
				const int32 Entry = BestIndex != INDEX_NONE ? Points[BestIndex].Entry : 0;
				const float U = static_cast<float>(Entry) / static_cast<float>(kPaletteEntries);
				for (const FVertexInstanceID& Vid : Vids)
				{
					UVs.Set(Vid, 0, FVector2f(U, 0.5f));
					Colors.Set(Vid, FVector4f(U, 0.0f, 0.0f, 1.0f));
				}
				++PolyIndex;
			}

			if (!bDryRun)
			{
				Mesh->CommitMeshDescription(Lod);
			}
			++LodsProcessed;
			UE_LOG(LogSaoPaletteBake, Display, TEXT("%s LOD%d: %d РїРѕР»РёРіРѕРЅРѕРІ -> entry РїРѕ Р±Р»РёР¶Р°Р№С€РµРјСѓ С†РµРЅС‚СЂРѕРёРґСѓ"),
				*MeshName, Lod, PolyIndex);
		}

		if (!bMeshOk || LodsProcessed == 0)
		{
			if (bMeshOk && LodsProcessed == 0)
			{
				UE_LOG(LogSaoPaletteBake, Error, TEXT("centroids: %s has no MeshDescription on LOD0..2"), *MeshName);
			}
			++FailedMeshes;
			continue;
		}

		if (bDryRun)
		{
			++OkMeshes;
			continue;
		}

		Mesh->Build();
		Mesh->MarkPackageDirty();
		UPackage* Package = Mesh->GetOutermost();
		const FString FileName = FPackageName::LongPackageNameToFilename(
			Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		if (UPackage::SavePackage(Package, Mesh, *FileName, SaveArgs))
		{
			++OkMeshes;
		}
		else
		{
			UE_LOG(LogSaoPaletteBake, Error, TEXT("centroids: failed to save %s"), *MeshName);
			++FailedMeshes;
		}
	}

	UE_LOG(LogSaoPaletteBake, Display, TEXT("centroids: ok=%d/%d failed=%d dry=%d"),
		OkMeshes, TotalMeshes, FailedMeshes, bDryRun ? 1 : 0);
	if (TotalMeshes == 0 || OkMeshes == 0 || FailedMeshes > 0)
	{
		UE_LOG(LogSaoPaletteBake, Error, TEXT("centroids: bake failed (total=%d ok=%d failed=%d)"),
			TotalMeshes, OkMeshes, FailedMeshes);
		return 6;
	}
	return 0;
}

int32 USaoPaletteBakeCommandlet::Main(const FString& Params)
{
	// Р РµР¶РёРј РїСЂРѕСЃС‚СЂР°РЅСЃС‚РІРµРЅРЅРѕРіРѕ РєР»СЋС‡Р°: -PaletteCentroids=<json>
	FString CentroidsPath;
	if (FParse::Value(*Params, TEXT("PaletteCentroids="), CentroidsPath))
	{
		return BakeCentroidsFromJson(
			FPaths::ConvertRelativePathToFull(CentroidsPath),
			FParse::Param(*Params, TEXT("DryRun")));
	}

	// РћС‚Р»Р°РґРєР°: -DumpUV=/Game/... РїРµС‡Р°С‚Р°РµС‚ РїРµСЂРІС‹Рµ 20 UV0.x Рё entry.
	FString DumpPath;
	if (FParse::Value(*Params, TEXT("DumpUV="), DumpPath))
	{
		UStaticMesh* DumpMesh = LoadObject<UStaticMesh>(nullptr, *DumpPath);
		if (!DumpMesh)
		{
			UE_LOG(LogSaoPaletteBake, Error, TEXT("DumpUV: РјРµС€ РЅРµ РЅР°Р№РґРµРЅ %s"), *DumpPath);
			return 4;
		}
		FMeshDescription* DumpDesc = DumpMesh->GetMeshDescription(0);
		if (!DumpDesc)
		{
			UE_LOG(LogSaoPaletteBake, Error, TEXT("DumpUV: missing MeshDescription LOD0 for %s"), *DumpPath);
			return 5;
		}
		FStaticMeshAttributes DumpAttr(*DumpDesc);
		DumpAttr.Register();
		TVertexInstanceAttributesRef<FVector2f> DumpUVs = DumpAttr.GetVertexInstanceUVs();
		UE_LOG(LogSaoPaletteBake, Display, TEXT("DumpUV: %s РєР°РЅР°Р»РѕРІ=%d"), *DumpPath, DumpUVs.GetNumChannels());
		int32 Shown = 0;
		for (const FVertexInstanceID& Vid : DumpDesc->VertexInstances().GetElementIDs())
		{
			if (Shown++ >= 20 || DumpUVs.GetNumChannels() == 0)
			{
				break;
			}
			const FVector2f UV = DumpUVs.Get(Vid, 0);
			UE_LOG(LogSaoPaletteBake, Display, TEXT("  UV0=(%.4f, %.4f) entry=%d"),
				UV.X, UV.Y, FMath::RoundToInt(UV.X * static_cast<float>(kPaletteEntries)));
		}
		return 0;
	}

	FString JsonPath;
	FParse::Value(*Params, TEXT("PaletteJson="), JsonPath);
	const bool bDryRun = FParse::Param(*Params, TEXT("DryRun"));
	if (JsonPath.IsEmpty())
	{
		JsonPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("Saved/palette_attr.json"));
	}
	JsonPath = FPaths::ConvertRelativePathToFull(JsonPath);

	FString Raw;
	if (!FFileHelper::LoadFileToString(Raw, *JsonPath))
	{
		UE_LOG(LogSaoPaletteBake, Error, TEXT("РЅРµ РїСЂРѕС‡РёС‚Р°РЅ JSON: %s"), *JsonPath);
		return 1;
	}

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		UE_LOG(LogSaoPaletteBake, Error, TEXT("JSON РЅРµ СЂР°Р·РѕР±СЂР°РЅ"));
		return 2;
	}

	const TArray<TSharedPtr<FJsonValue>>* Meshes = nullptr;
	if (!Root->TryGetArrayField(TEXT("meshes"), Meshes) || !Meshes)
	{
		UE_LOG(LogSaoPaletteBake, Error, TEXT("РІ JSON РЅРµС‚ РјР°СЃСЃРёРІР° meshes"));
		return 3;
	}

	int32 OkMeshes = 0;
	for (const TSharedPtr<FJsonValue>& MeshValue : *Meshes)
	{
		const TSharedPtr<FJsonObject> MeshObj = MeshValue->AsObject();
		if (!MeshObj.IsValid())
		{
			continue;
		}
		const FString MeshPath = MeshObj->GetStringField(TEXT("path"));
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *MeshPath);
		if (!Mesh)
		{
			UE_LOG(LogSaoPaletteBake, Error, TEXT("РјРµС€ РЅРµ РЅР°Р№РґРµРЅ: %s"), *MeshPath);
			continue;
		}

		bool bMeshOk = true;
		for (int32 Lod = 0; Lod < 3; ++Lod)
		{
			const FString LodKey = FString::Printf(TEXT("lod%d"), Lod);
			const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
			if (!MeshObj->TryGetArrayField(LodKey, Entries) || !Entries || Entries->Num() == 0)
			{
				continue;
			}

			FMeshDescription* Desc = Mesh->GetMeshDescription(Lod);
			if (!Desc)
			{
				UE_LOG(LogSaoPaletteBake, Warning, TEXT("%s: РЅРµС‚ РѕРїРёСЃР°РЅРёСЏ LOD%d"), *Mesh->GetName(), Lod);
				continue;
			}

			FStaticMeshAttributes Attributes(*Desc);
			Attributes.Register();
			if (Attributes.GetVertexInstanceUVs().GetNumChannels() == 0)
			{
				UE_LOG(LogSaoPaletteBake, Error, TEXT("%s LOD%d: РЅРµС‚ UV-РєР°РЅР°Р»РѕРІ"), *Mesh->GetName(), Lod);
				bMeshOk = false;
				break;
			}
			TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
			TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();

			const int32 NumPolygons = Desc->Polygons().Num();
			if (Entries->Num() != NumPolygons)
			{
				UE_LOG(LogSaoPaletteBake, Error,
					TEXT("%s LOD%d: РїРѕР»РёРіРѕРЅРѕРІ %d, entry %d вЂ” РЅРµ СЃРѕРІРїР°Р»Рѕ, РїСЂРѕРїСѓСЃРє"),
					*Mesh->GetName(), Lod, NumPolygons, Entries->Num());
				bMeshOk = false;
				break;
			}

			int32 PolyIndex = 0;
			for (const FPolygonID& PolyID : Desc->Polygons().GetElementIDs())
			{
				const int32 Entry = FMath::Clamp(static_cast<int32>((*Entries)[PolyIndex]->AsNumber()), 0, kPaletteEntries - 1);
				const float U = static_cast<float>(Entry) / static_cast<float>(kPaletteEntries);
				const FVector4f Tint(U, 0.0f, 0.0f, 1.0f);
				for (const FVertexInstanceID& Vid : Desc->GetPolygonVertexInstances(PolyID))
				{
					UVs.Set(Vid, 0, FVector2f(U, 0.5f));
					Colors.Set(Vid, Tint);
				}
				++PolyIndex;
			}

			if (!bDryRun)
			{
				Mesh->CommitMeshDescription(Lod);
			}
			UE_LOG(LogSaoPaletteBake, Display, TEXT("%s LOD%d: %d РїРѕР»РёРіРѕРЅРѕРІ -> entry РІ UV0/С†РІРµС‚"),
				*Mesh->GetName(), Lod, NumPolygons);
		}

		if (!bDryRun && bMeshOk)
		{
			Mesh->Build();
			Mesh->MarkPackageDirty();
			UPackage* Package = Mesh->GetOutermost();
			const FString FileName = FPackageName::LongPackageNameToFilename(
				Package->GetName(), FPackageName::GetAssetPackageExtension());
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			SaveArgs.SaveFlags = SAVE_NoError;
			if (UPackage::SavePackage(Package, Mesh, *FileName, SaveArgs))
			{
				++OkMeshes;
			}
			else
			{
				UE_LOG(LogSaoPaletteBake, Error, TEXT("РЅРµ СЃРѕС…СЂР°РЅС‘РЅ: %s"), *Mesh->GetName());
			}
		}
	}

	UE_LOG(LogSaoPaletteBake, Display, TEXT("РіРѕС‚РѕРІРѕ: %d РјРµС€(РµР№), dry=%d"), OkMeshes, bDryRun ? 1 : 0);
	return 0;
}

#endif // WITH_EDITOR
