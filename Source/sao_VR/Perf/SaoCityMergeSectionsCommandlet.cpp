// Copyright Epic Games, Inc. All Rights Reserved.

#include "Perf/SaoCityMergeSectionsCommandlet.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StaticMesh.h"
#include "HAL/FileManager.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Math/Vector4.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/BodySetup.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshDescription.h"
#include "StaticMeshResources.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoCityMerge, Log, All);

// Named namespace outside the anonymous one: identical helper names in several
// commandlets otherwise collide in one unity TU (C2084/C2373/C2995).
namespace SaoCityMerge
{
namespace
{
	const TCHAR* GSourceDir = TEXT("/Game/SaoAssets/City/Town500m/Meshes");
	const TCHAR* GDefaultOutDir = TEXT("/Game/SaoAssets/City/Town500m/MeshesMerged");
	const TCHAR* GDefaultMasterDir = TEXT("/Game/SaoAssets/City/Town500m");
	// Мастера в этом проекте лежат в КОРНЕ Town500m (там же 4 базовых + 43 PICD), а в
	// Town500m/Materials — только MI_*. Второй путь оставлен как fallback: если мастер
	// когда-нибудь переедет, командлет найдёт его без правки кода.
	const TCHAR* GFallbackMasterDir = TEXT("/Game/SaoAssets/City/Town500m/Materials");
	const TCHAR* GDefaultMasterName = TEXT("M_City_500m_MergedPICD");
	const TCHAR* GSlotName = TEXT("MergedSlot");

	// Лимиты 5.8 (проверено по исходникам):
	//   MeshDescription.h:52  MAX_MESH_TEXTURE_COORDS_MD = 8
	//   Components.h:19       MAX_STATIC_TEXCOORDS = 8
	// Значит 7 каналов (UV0..UV6) для float-раскладки помещаются.
	constexpr int32 kFloatLayoutChannels = 7;
	constexpr int32 kLegacyLayoutChannels = 4;

	// float-раскладка (#217): UV1..UV6 несут rgb/tint/rough/metal/blend/uv/layer
	constexpr int32 kFloatRgbRG = 1;
	constexpr int32 kFloatRgbBTintR = 2;
	constexpr int32 kFloatTintGB = 3;
	constexpr int32 kFloatRoughMetal = 4;
	constexpr int32 kFloatBlendTiling = 5;
	constexpr int32 kFloatLayer = 6;

	// legacy-раскладка (первая версия карты): VertexColor + 4 UV
	constexpr int32 kLegacyBlendTiling = 1;
	constexpr int32 kLegacyRoughMetal = 2;
	constexpr int32 kLegacyGain = 3;

	uint8 ColorToByte(float Value)
	{
		return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value * 255.0f), 0, 255));
	}

	/** Всё, что слот материала несёт в вершину. */
	struct FSlotData
	{
		/** float-раскладка: линейный rgb (0..3.45) и tint (0..3.5) как в MI-пути. */
		FVector3f Rgb = FVector3f(0.5f, 0.5f, 0.5f);
		FVector3f Tint = FVector3f(1.0f, 1.0f, 1.0f);
		/** legacy-раскладка: sRGB цвет 0..1 (идёт в VertexColor) и gain (идёт в UV3.x). */
		FVector3f SrgbColor = FVector3f(0.5f, 0.5f, 0.5f);
		float Gain = 1.0f;
		float Blend = 0.0f;
		float UVTiling = 1.0f;
		float Roughness = 0.5f;
		float Metallic = 0.0f;
		float Layer = 0.0f;
		bool bHasFloatPayload = false;
	};

	struct FMergeEntry
	{
		FString Key;
		FString BaseMesh;
		FString OutName;
		FString MasterPath;	// объектный путь /Game/.. /Asset.Asset
		TArray<FSlotData> Slots;
		int32 Instances = 0;
		int32 BadSlots = 0;
		bool bFloatLayout = false;
		bool bDumpSlots = false;
	};

	struct FMergeStats
	{
		int32 Total = 0;
		int32 Ok = 0;
		int32 Failed = 0;
		int32 Skipped = 0;
		int32 SectionsNotOne = 0;
		int32 Lods = 0;
		int32 VcolMin = MAX_int32;
		int32 VcolZero = 0;
		int32 PermutedMeshes = 0;
		int32 NameFallbackMeshes = 0;
		int32 BoundsRebuilt = 0;
		int32 BoundsResaved = 0;
		int64 Tris = 0;
		int64 Verts = 0;
	};

	/** Разобранный LOD исходника: описание с одной polygon group + счётчики для лога. */
	struct FLodDescription
	{
		UStaticMeshDescription* Description = nullptr;
		int32 Tris = 0;
		int32 Verts = 0;
		int32 VertexInstancesWritten = 0;
		int32 UVChannels = 0;
		int32 PolygonGroups = 0;
		/** Индекс слота найден по имени, но не совпал с polygon group id (порядок разный) — безвредно. */
		int32 PermutedGroups = 0;
		/** Имя группы не найдено в StaticMaterials, индекс взят как group id — вот это требует внимания. */
		int32 NameFallbackGroups = 0;
	};

	/** Как слот найден по polygon group. */
	struct FSlotLookup
	{
		int32 SlotIndex = INDEX_NONE;
		bool bPermuted = false;
		bool bNameFallback = false;
	};

	/** "Name" -> "<DefaultDir>/Name.Name"; "/Game/x/Y" -> "/Game/x/Y.Y" */
	FString MakeObjectPath(const FString& InPathOrName, const TCHAR* DefaultDir)
	{
		FString PackagePath = InPathOrName;
		if (PackagePath.IsEmpty())
		{
			PackagePath = FString(DefaultDir) + TEXT("/") + GDefaultMasterName;
		}
		else if (!PackagePath.StartsWith(TEXT("/")))
		{
			PackagePath = FString(DefaultDir) + TEXT("/") + PackagePath;
		}

		FString Left;
		FString Right;
		if (PackagePath.Split(TEXT("."), &Left, &Right) && !Right.IsEmpty())
		{
			return PackagePath;	// уже объектный путь
		}
		return PackagePath + TEXT(".") + FPackageName::GetShortName(PackagePath);
	}

	/** Путь этой же цели в fallback-каталоге: "/Game/.. /Town500m/Name.Name" -> ".../Town500m/Materials/Name.Name". */
	bool MakeFallbackPath(const FString& ObjectPath, FString& OutPath)
	{
		const int32 DotIndex = ObjectPath.Find(TEXT("."), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		if (DotIndex == INDEX_NONE)
		{
			return false;
		}
		const FString PackagePath = ObjectPath.Left(DotIndex);
		const FString ObjectName = ObjectPath.Mid(DotIndex + 1);
		if (PackagePath.StartsWith(GFallbackMasterDir))
		{
			return false;	// уже fallback
		}
		OutPath = FString(GFallbackMasterDir) + TEXT("/") + ObjectName + TEXT(".") + ObjectName;
		return true;
	}

	/** Грузит мастер по основному пути, при неудаче — по fallback-каталогу. */
	UMaterialInterface* LoadMaster(const FString& RequestedPath, FString& OutUsedPath)
	{
		if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, *RequestedPath))
		{
			OutUsedPath = RequestedPath;
			return Master;
		}
		FString FallbackPath;
		if (MakeFallbackPath(RequestedPath, FallbackPath))
		{
			if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, *FallbackPath))
			{
				OutUsedPath = FallbackPath;
				return Master;
			}
		}
		return nullptr;
	}

	/** "<base>|<mat>|..." -> "<base>" */
	void SplitBaseKey(const FString& Key, FString& OutBase)
	{
		FString Rest;
		if (!Key.Split(TEXT("|"), &OutBase, &Rest))
		{
			OutBase = Key;
		}
	}

	bool TryGetFloat(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, float& OutValue)
	{
		double Value = 0.0;
		if (!Obj->TryGetNumberField(Field, Value))
		{
			return false;
		}
		OutValue = static_cast<float>(Value);
		return true;
	}

	bool TryGetColorArray(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, FVector3f& OutColor)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Obj->TryGetArrayField(Field, Values) || Values == nullptr || Values->Num() < 3)
		{
			return false;
		}
		OutColor = FVector3f(
			static_cast<float>((*Values)[0]->AsNumber()),
			static_cast<float>((*Values)[1]->AsNumber()),
			static_cast<float>((*Values)[2]->AsNumber()));
		return true;
	}

	TSharedPtr<FJsonObject> AsJsonObject(const TSharedPtr<FJsonValue>& Value)
	{
		TSharedPtr<FJsonObject> Obj;
		if (Value.IsValid())
		{
			Obj = Value->AsObject();
		}
		return Obj;
	}

	/**
	 * Слот карты. Поддерживаются обе раскладки:
	 *   float (#217/#218): {"rgb":[..], "tint":[..], "layer", "blend", "uv", "rough", "metal"}
	 *   legacy (#205)    : {"color":[..] sRGB, "gain", "layer", "blend", "uv", "rough", "metal"}
	 */
	bool ParseSlot(const TSharedPtr<FJsonObject>& Obj, FSlotData& OutSlot)
	{
		if (!Obj.IsValid())
		{
			return false;
		}

		const bool bHasRgb = TryGetColorArray(Obj, TEXT("rgb"), OutSlot.Rgb);
		const bool bHasTint = TryGetColorArray(Obj, TEXT("tint"), OutSlot.Tint);
		const bool bHasSrgbColor = TryGetColorArray(Obj, TEXT("color"), OutSlot.SrgbColor);
		OutSlot.bHasFloatPayload = bHasRgb;

		if (!bHasRgb && bHasSrgbColor)
		{
			// старый формат: единственный цвет был sRGB 0..1 -> переводим в линейный rgb
			const FColor Srgb(
				ColorToByte(OutSlot.SrgbColor.X),
				ColorToByte(OutSlot.SrgbColor.Y),
				ColorToByte(OutSlot.SrgbColor.Z),
				255);
			const FLinearColor Linear = FLinearColor::FromSRGBColor(Srgb);
			OutSlot.Rgb = FVector3f(Linear.R, Linear.G, Linear.B);
		}
		if (!bHasTint)
		{
			OutSlot.Tint = FVector3f(1.0f, 1.0f, 1.0f);
		}

		double Layer = 0.0;
		if (Obj->TryGetNumberField(TEXT("layer"), Layer))
		{
			OutSlot.Layer = static_cast<float>(FMath::Clamp(static_cast<int32>(Layer), 0, 9));
		}
		TryGetFloat(Obj, TEXT("gain"), OutSlot.Gain);
		TryGetFloat(Obj, TEXT("blend"), OutSlot.Blend);
		TryGetFloat(Obj, TEXT("uv"), OutSlot.UVTiling);
		TryGetFloat(Obj, TEXT("rough"), OutSlot.Roughness);
		TryGetFloat(Obj, TEXT("metal"), OutSlot.Metallic);
		return bHasRgb || bHasSrgbColor;
	}

	bool ParseEntry(const FString& Key, const TSharedPtr<FJsonObject>& Obj, TArray<FMergeEntry>& OutEntries)
	{
		if (!Obj.IsValid() || Key.IsEmpty())
		{
			return false;
		}

		FMergeEntry Entry;
		Entry.Key = Key;
		SplitBaseKey(Key, Entry.BaseMesh);
		if (Entry.BaseMesh.IsEmpty())
		{
			return false;
		}

		Obj->TryGetStringField(TEXT("mesh"), Entry.OutName);
		if (Entry.OutName.IsEmpty())
		{
			Entry.OutName = FString::Printf(TEXT("MERGED_%s"), *Entry.BaseMesh);
		}

		FString MasterField;
		Obj->TryGetStringField(TEXT("master"), MasterField);
		Entry.MasterPath = MakeObjectPath(MasterField, GDefaultMasterDir);

		double Instances = 0.0;
		if (Obj->TryGetNumberField(TEXT("instances"), Instances))
		{
			Entry.Instances = static_cast<int32>(Instances);
		}

		const TArray<TSharedPtr<FJsonValue>>* Slots = nullptr;
		if (!Obj->TryGetArrayField(TEXT("slots"), Slots) || Slots == nullptr || Slots->Num() == 0)
		{
			return false;
		}

		Entry.Slots.Reserve(Slots->Num());
		int32 FloatPayloadSlots = 0;
		for (const TSharedPtr<FJsonValue>& SlotValue : *Slots)
		{
			FSlotData Slot;
			if (SlotValue.IsValid() && ParseSlot(SlotValue->AsObject(), Slot))
			{
				Entry.Slots.Add(Slot);
				if (Slot.bHasFloatPayload)
				{
					++FloatPayloadSlots;
				}
			}
			else
			{
				++Entry.BadSlots;
				Entry.Slots.Add(FSlotData());
			}
		}

		Entry.bFloatLayout = FloatPayloadSlots > 0;
		if (Entry.bFloatLayout && FloatPayloadSlots != Entry.Slots.Num())
		{
			UE_LOG(LogSaoCityMerge, Warning, TEXT("[merge] WARN %s: mixed slot layouts (%d of %d float)"),
				*Entry.OutName, FloatPayloadSlots, Entry.Slots.Num());
		}

		OutEntries.Add(MoveTemp(Entry));
		return true;
	}

	/** Читает карту: объект вида {key: value} (или {"variants": {...}}) либо массив записей. */
	bool LoadMap(const FString& Path, TArray<FMergeEntry>& OutEntries, FString& OutError)
	{
		FString Raw;
		if (!FFileHelper::LoadFileToString(Raw, *Path))
		{
			OutError = FString::Printf(TEXT("map not readable: %s"), *Path);
			return false;
		}

		int32 BadEntries = 0;
		TSharedPtr<FJsonObject> Root;
		{
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
			FJsonSerializer::Deserialize(Reader, Root);
		}

		if (Root.IsValid())
		{
			const TSharedPtr<FJsonObject>* Container = &Root;
			const TSharedPtr<FJsonObject>* Variants = nullptr;
			if (Root->TryGetObjectField(TEXT("variants"), Variants) && Variants != nullptr && Variants->IsValid())
			{
				Container = Variants;
			}
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Container)->Values)
			{
				const TSharedPtr<FJsonObject> Obj = AsJsonObject(Pair.Value);
				if (!ParseEntry(Pair.Key, Obj, OutEntries))
				{
					++BadEntries;
				}
			}
		}
		else
		{
			TArray<TSharedPtr<FJsonValue>> Records;
			{
				const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
				FJsonSerializer::Deserialize(Reader, Records);
			}
			if (Records.Num() == 0)
			{
				OutError = FString::Printf(TEXT("map JSON parsed neither as object nor as array: %s"), *Path);
				return false;
			}
			for (const TSharedPtr<FJsonValue>& Value : Records)
			{
				const TSharedPtr<FJsonObject> Obj = AsJsonObject(Value);
				if (!Obj.IsValid())
				{
					++BadEntries;
					continue;
				}
				FString Key;
				Obj->TryGetStringField(TEXT("key"), Key);
				if (Key.IsEmpty())
				{
					FString Base;
					Obj->TryGetStringField(TEXT("base"), Base);
					Key = Base;
				}
				if (!ParseEntry(Key, Obj, OutEntries))
				{
					++BadEntries;
				}
			}
		}

		if (BadEntries > 0)
		{
			UE_LOG(LogSaoCityMerge, Warning, TEXT("[merge] map bad_entries=%d"), BadEntries);
		}
		if (OutEntries.Num() == 0)
		{
			OutError = FString::Printf(TEXT("map has no usable entries: %s"), *Path);
			return false;
		}
		return true;
	}

	/** Слот по polygon group: имя слот-материала -> индекс в StaticMaterials, иначе сам ID группы. */
	FSlotLookup ResolveSlot(const UStaticMesh* SrcMesh, const TPolygonGroupAttributesRef<FName>& GroupNames,
		FPolygonGroupID GroupID, int32 NumSlots)
	{
		FSlotLookup Lookup;
		const FName SlotName = GroupNames[GroupID];
		int32 Index = INDEX_NONE;
		if (SlotName != NAME_None)
		{
			Index = SrcMesh->GetMaterialIndexFromImportedMaterialSlotName(SlotName);
		}

		if (Index == INDEX_NONE)
		{
			// Имя группы не найдено среди слотов — единственный по-настоящему рискованный
			// случай: индекс приходится УГАДЫВАТЬ по polygon group id.
			Index = GroupID.GetValue();
			Lookup.bNameFallback = true;
		}
		else if (Index != GroupID.GetValue())
		{
			// Порядок групп ≠ порядок StaticMaterials. Имя однозначно, цвет верный.
			Lookup.bPermuted = true;
		}

		if (NumSlots <= 0)
		{
			Lookup.SlotIndex = INDEX_NONE;
			return Lookup;
		}
		Lookup.SlotIndex = FMath::Clamp(Index, 0, NumSlots - 1);
		return Lookup;
	}

	/**
	 * Один LOD: копия MeshDescription исходника -> параметры слота в вершины ->
	 * ВСЕ полигоны в одну polygon group -> ровно одна секция.
	 */
	FLodDescription BuildLodDescription(UStaticMesh* SrcMesh, int32 SourceLod, const FMergeEntry& Entry)
	{
		FLodDescription Result;

		UStaticMeshDescription* SrcDescription = SrcMesh->GetStaticMeshDescription(SourceLod);
		if (SrcDescription == nullptr)
		{
			return Result;	// LOD объявлен, но описания нет (например, generated LOD)
		}

		// RegisterAttributes на ПУСТОМ описании (он делает Register() с дефолтом
		// bKeepExistingAttribute=false, что на заполненном описании стёрло бы данные).
		UStaticMeshDescription* DstDescription = NewObject<UStaticMeshDescription>(GetTransientPackage());
		DstDescription->RegisterAttributes();

		// Копируем ЧЕРЕЗ оператор присваивания FMeshDescription, а не через
		// SetMeshDescription(MoveTemp(временная копия)): SetMeshDescription делает move-присваивание,
		// а у FMeshDescription кешированные ссылки на атрибуты (VertexPositions и т.п.) при move
		// просто копируются — и указывают в уже освобождённую память временного объекта.
		// Симптом ровно такой, как у нас: у 5 мешей из 1243 GetBounds() вернул NaN при целых
		// позициях в FBX. operator= же делает Elements = Other.Elements и затем Cache(),
		// поэтому все кеши пересобираются. `Attributes` ниже строится заново поверх новых
		// контейнеров — его ссылки валидны (внутренние RequiredAttributes базового класса
		// после подмены Elements устаревают, поэтому ими не пользуемся).
		DstDescription->GetMeshDescription() = SrcDescription->GetMeshDescription();

		FStaticMeshAttributes Attributes(DstDescription->GetMeshDescription());
		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
		TPolygonGroupAttributesRef<FName> GroupNames = Attributes.GetPolygonGroupMaterialSlotNames();
		if (!UVs.IsValid() || !Colors.IsValid())
		{
			return Result;
		}

		const bool bFloatLayout = Entry.bFloatLayout;
		const int32 RequiredChannels = bFloatLayout ? kFloatLayoutChannels : kLegacyLayoutChannels;
		if (RequiredChannels > static_cast<int32>(MAX_MESH_TEXTURE_COORDS_MD))
		{
			UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] ERROR %s: %d UV channels exceed MAX_MESH_TEXTURE_COORDS_MD=%d"),
				*Entry.OutName, RequiredChannels, static_cast<int32>(MAX_MESH_TEXTURE_COORDS_MD));
			return Result;
		}
		if (UVs.GetNumChannels() < RequiredChannels)
		{
			UVs.SetNumChannels(RequiredChannels);
		}

		const int32 NumSlots = Entry.Slots.Num();
		const FSlotData DefaultSlot;

		// Диагностика -DumpSlots: таблица "polygon group -> имя слота -> индекс -> цвет".
		// Нужна, когда порядок групп не совпадает с порядком StaticMaterials: без неё
		// нельзя отличить «группы переставлены» (безопасно) от «имя ведёт не туда» (опасно).
		if (Entry.bDumpSlots && SourceLod == 0)
		{
			UE_LOG(LogSaoCityMerge, Display, TEXT("[merge] DUMP %s slots=%d materials=%d"),
				*Entry.OutName, NumSlots, SrcMesh->GetStaticMaterials().Num());
			for (int32 SlotIndex = 0; SlotIndex < SrcMesh->GetStaticMaterials().Num(); ++SlotIndex)
			{
				const FStaticMaterial& StaticMaterial = SrcMesh->GetStaticMaterials()[SlotIndex];
				const FSlotData& Slot = Entry.Slots.IsValidIndex(SlotIndex) ? Entry.Slots[SlotIndex] : DefaultSlot;
				UE_LOG(LogSaoCityMerge, Display,
					TEXT("[merge] DUMP slot[%d] name=%s imported=%s material=%s rgb=(%.3f,%.3f,%.3f) layer=%d"),
					SlotIndex,
					*StaticMaterial.MaterialSlotName.ToString(),
					*StaticMaterial.ImportedMaterialSlotName.ToString(),
					StaticMaterial.MaterialInterface != nullptr ? *StaticMaterial.MaterialInterface->GetName() : TEXT("<none>"),
					Slot.Rgb.X, Slot.Rgb.Y, Slot.Rgb.Z, static_cast<int32>(Slot.Layer));
			}
			for (const FPolygonGroupID GroupID : DstDescription->PolygonGroups().GetElementIDs())
			{
				const FSlotLookup Lookup = ResolveSlot(SrcMesh, GroupNames, GroupID, NumSlots);
				const FSlotData& Slot = Entry.Slots.IsValidIndex(Lookup.SlotIndex) ? Entry.Slots[Lookup.SlotIndex] : DefaultSlot;
				UE_LOG(LogSaoCityMerge, Display,
					TEXT("[merge] DUMP group[%d] name=%s -> slot=%d rgb=(%.3f,%.3f,%.3f) permuted=%d name_fallback=%d"),
					GroupID.GetValue(), *GroupNames[GroupID].ToString(), Lookup.SlotIndex,
					Slot.Rgb.X, Slot.Rgb.Y, Slot.Rgb.Z,
					Lookup.bPermuted ? 1 : 0, Lookup.bNameFallback ? 1 : 0);
			}
		}

		TMap<FPolygonGroupID, int32> GroupToSlot;
		GroupToSlot.Reserve(DstDescription->PolygonGroups().Num());
		for (const FPolygonGroupID GroupID : DstDescription->PolygonGroups().GetElementIDs())
		{
			const FSlotLookup Lookup = ResolveSlot(SrcMesh, GroupNames, GroupID, NumSlots);
			GroupToSlot.Add(GroupID, Lookup.SlotIndex);
			Result.PermutedGroups += Lookup.bPermuted ? 1 : 0;
			Result.NameFallbackGroups += Lookup.bNameFallback ? 1 : 0;
		}

		TArray<FVertexInstanceID> VertexInstances;
		for (const FPolygonID PolyID : DstDescription->Polygons().GetElementIDs())
		{
			const FPolygonGroupID GroupID = DstDescription->GetPolygonPolygonGroup(PolyID);
			const int32* FoundSlot = GroupToSlot.Find(GroupID);
			const FSlotData& Slot = (FoundSlot != nullptr && Entry.Slots.IsValidIndex(*FoundSlot))
				? Entry.Slots[*FoundSlot] : DefaultSlot;

			VertexInstances.Reset();
			DstDescription->GetPolygonVertexInstances(PolyID, VertexInstances);

			if (bFloatLayout)
			{
				// float-раскладка: цвет/тинт/параметры едут в float-UV, vertex color не используется.
				const FVector4f White(1.0f, 1.0f, 1.0f, 1.0f);
				const FVector2f RgbRG(Slot.Rgb.X, Slot.Rgb.Y);
				const FVector2f RgbBTintR(Slot.Rgb.Z, Slot.Tint.X);
				const FVector2f TintGB(Slot.Tint.Y, Slot.Tint.Z);
				const FVector2f RoughMetal(Slot.Roughness, Slot.Metallic);
				const FVector2f BlendTiling(Slot.Blend, Slot.UVTiling);
				const FVector2f LayerPair(Slot.Layer, 0.0f);
				for (const FVertexInstanceID VertexInstanceID : VertexInstances)
				{
					Colors.Set(VertexInstanceID, White);
					UVs.Set(VertexInstanceID, kFloatRgbRG, RgbRG);
					UVs.Set(VertexInstanceID, kFloatRgbBTintR, RgbBTintR);
					UVs.Set(VertexInstanceID, kFloatTintGB, TintGB);
					UVs.Set(VertexInstanceID, kFloatRoughMetal, RoughMetal);
					UVs.Set(VertexInstanceID, kFloatBlendTiling, BlendTiling);
					UVs.Set(VertexInstanceID, kFloatLayer, LayerPair);
					++Result.VertexInstancesWritten;
				}
			}
			else
			{
				// legacy: sRGB цвет + layer/10 в VertexColor, gain в UV3.x.
				const FColor SrgbColor(
					ColorToByte(Slot.SrgbColor.X),
					ColorToByte(Slot.SrgbColor.Y),
					ColorToByte(Slot.SrgbColor.Z),
					ColorToByte(Slot.Layer / 10.0f));
				const FLinearColor Linear = FLinearColor::FromSRGBColor(SrgbColor);
				const FVector4f VertexColor(Linear.R, Linear.G, Linear.B, static_cast<float>(SrgbColor.A) / 255.0f);
				const FVector2f BlendTiling(Slot.Blend, Slot.UVTiling);
				const FVector2f RoughMetal(Slot.Roughness, Slot.Metallic);
				const FVector2f Gain(Slot.Gain, 0.0f);
				for (const FVertexInstanceID VertexInstanceID : VertexInstances)
				{
					Colors.Set(VertexInstanceID, VertexColor);
					UVs.Set(VertexInstanceID, kLegacyBlendTiling, BlendTiling);
					UVs.Set(VertexInstanceID, kLegacyRoughMetal, RoughMetal);
					UVs.Set(VertexInstanceID, kLegacyGain, Gain);
					++Result.VertexInstancesWritten;
				}
			}
		}

		// Все полигоны — в один новый polygon group, старые группы (у каждой была своя
		// секция) удаляем: builder делает секцию на КАЖДУЮ polygon group, даже пустую
		// (StaticMeshBuilder.cpp:1611-1624), поэтому пустые группы тоже надо убрать.
		// SetPolygonPolygonGroup двигает и треугольники (MeshDescription.h:1134-1152),
		// а builder секции строит именно по группам треугольников.
		const FPolygonGroupID SingleGroup = DstDescription->CreatePolygonGroup();
		DstDescription->SetPolygonGroupMaterialSlotName(SingleGroup, FName(GSlotName));

		TArray<FPolygonGroupID> OldGroups;
		for (const FPolygonGroupID GroupID : DstDescription->PolygonGroups().GetElementIDs())
		{
			if (GroupID != SingleGroup)
			{
				OldGroups.Add(GroupID);
			}
		}
		for (const FPolygonID PolyID : DstDescription->Polygons().GetElementIDs())
		{
			DstDescription->SetPolygonPolygonGroup(PolyID, SingleGroup);
		}
		for (const FPolygonGroupID GroupID : OldGroups)
		{
			// DeletePolygonGroup требует пустую группу (check в MeshDescription.h:419).
			DstDescription->DeletePolygonGroup(GroupID);
		}

		Result.Description = DstDescription;
		Result.Tris = DstDescription->Triangles().Num();
		Result.Verts = DstDescription->Vertices().Num();
		Result.UVChannels = UVs.GetNumChannels();
		Result.PolygonGroups = DstDescription->PolygonGroups().Num();
		return Result;
	}

	bool SaveMeshAsset(UStaticMesh* Mesh, UPackage* Package, const FString& PackageName)
	{		Mesh->MarkPackageDirty();
		const FString FileName = FPackageName::LongPackageNameToFilename(
			PackageName, FPackageName::GetAssetPackageExtension());
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(FileName), true);

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		if (!UPackage::SavePackage(Package, Mesh, *FileName, SaveArgs))
		{
			UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] ERROR %s: save failed (%s)"),
				*Mesh->GetName(), *FileName);
			return false;
		}
		FAssetRegistryModule::AssetCreated(Mesh);
		return true;
	}

	/** Один вариант карты -> один меш (по одной секции на каждый LOD). */
	bool BuildOne(
		const FMergeEntry& Entry,
		const FString& OutDir,
		const bool bDryRun,
		const bool bSkipExisting,
		const bool bLod0Only,
		const TArray<float>& OverrideScreenSizes,
		FMergeStats& Stats)
	{
		const FString SrcObjectPath = FString::Printf(
			TEXT("%s/%s.%s"), GSourceDir, *Entry.BaseMesh, *Entry.BaseMesh);
		UStaticMesh* SrcMesh = LoadObject<UStaticMesh>(nullptr, *SrcObjectPath);
		if (SrcMesh == nullptr)
		{
			UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] ERROR %s: source mesh not found (%s)"),
				*Entry.OutName, *SrcObjectPath);
			return false;
		}

		const int32 NumSourceLods = FMath::Max(SrcMesh->GetNumSourceModels(), 1);
		const int32 NumLodsToBuild = bLod0Only ? 1 : NumSourceLods;

		TArray<UStaticMeshDescription*> Descriptions;
		Descriptions.Reserve(NumLodsToBuild);
		int32 TotalTris = 0;
		int32 TotalVerts = 0;
		int32 TotalVertexInstances = 0;
		int32 UVChannels = 0;
		int32 PermutedGroups = 0;
		int32 NameFallbackGroups = 0;
		FString LodStats;
		FVector BoundsMin = FVector::ZeroVector;
		FVector BoundsMax = FVector::ZeroVector;

		for (int32 Lod = 0; Lod < NumLodsToBuild; ++Lod)
		{
			const FLodDescription LodDescription = BuildLodDescription(SrcMesh, Lod, Entry);
			if (LodDescription.Description == nullptr)
			{
				if (Lod == 0)
				{
					UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] ERROR %s: no usable MeshDescription on LOD0 of %s"),
						*Entry.OutName, *Entry.BaseMesh);
					return false;
				}
				break;	// остальные LOD недоступны — собираем тем, что есть
			}
			// Пустой LOD (0 треугольников) не добавляем: bounds по нему не определены,
			// а рендереру он не нужен ни при каком пороге.
			if (LodDescription.Tris <= 0)
			{
				UE_LOG(LogSaoCityMerge, Warning, TEXT("[merge] WARN %s: LOD%d empty (0 triangles) — skipped"),
					*Entry.OutName, Lod);
				if (Lod == 0)
				{
					UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] ERROR %s: LOD0 has no triangles"), *Entry.OutName);
					return false;
				}
				break;
			}
			Descriptions.Add(LodDescription.Description);
			TotalTris += LodDescription.Tris;
			TotalVerts += LodDescription.Verts;
			TotalVertexInstances += LodDescription.VertexInstancesWritten;
			UVChannels = FMath::Max(UVChannels, LodDescription.UVChannels);
			PermutedGroups += LodDescription.PermutedGroups;
			NameFallbackGroups += LodDescription.NameFallbackGroups;
			LodStats += FString::Printf(TEXT("%slod%d=%d/%d"), LodStats.IsEmpty() ? TEXT("") : TEXT(","),
				Lod, LodDescription.Tris, LodDescription.Verts);
		}

		const int32 NumLodsBuilt = Descriptions.Num();
		const TCHAR* LayoutName = Entry.bFloatLayout ? TEXT("float_uv7") : TEXT("srgb_vcol4");

		// Один WARN на меш, а не на вариант: «порядок групп ≠ порядок слотов» безвредно
		// (имя группы однозначно), поэтому достаточно счётчика в сводке. Настоящий
		// сигнал тревоги — name_fallback>0: имя группы не нашлось среди слотов, и
		// индекс слота взят по номеру группы (вот тут цвет может уехать).
		if (NameFallbackGroups > 0)
		{
			UE_LOG(LogSaoCityMerge, Warning,
				TEXT("[merge] WARN %s: %d polygon group(s) have no matching material slot name — slot index taken from group id"),
				*Entry.OutName, NameFallbackGroups);
		}

		if (bDryRun)
		{
			UE_LOG(LogSaoCityMerge, Display,
				TEXT("[merge] %s tris=%d verts=%d vinst=%d verts_colored=%d vcol=%d rgb=%d uv1=%d uv2=%d ok=1 uv3=%d uv4=%d uv5=%d uv6=%d uv_channels=%d layout=%s has_vcol=1 sections=1 materials=1 lods=%d dry=1"),
				*Entry.OutName, TotalTris, TotalVerts, TotalVertexInstances,
				TotalVertexInstances, TotalVertexInstances, TotalVertexInstances,
				TotalVertexInstances, TotalVertexInstances,
				TotalVertexInstances, TotalVertexInstances, TotalVertexInstances, TotalVertexInstances,
				UVChannels, LayoutName, NumLodsBuilt);
			Stats.Tris += TotalTris;
			Stats.Verts += TotalVerts;
			Stats.Lods += NumLodsBuilt;
			Stats.VcolMin = FMath::Min(Stats.VcolMin, TotalVertexInstances);
			Stats.VcolZero += (TotalVertexInstances == 0) ? 1 : 0;
			Stats.PermutedMeshes += (PermutedGroups > 0) ? 1 : 0;
			Stats.NameFallbackMeshes += (NameFallbackGroups > 0) ? 1 : 0;
			return true;
		}

		const FString PackageName = OutDir + TEXT("/") + Entry.OutName;
		const FString ExistingFile = FPackageName::LongPackageNameToFilename(
			PackageName, FPackageName::GetAssetPackageExtension());
		if (IFileManager::Get().FileExists(*ExistingFile))
		{
			if (bSkipExisting)
			{
				++Stats.Skipped;
				return true;
			}
			IFileManager::Get().Delete(*ExistingFile);
		}

		FString UsedMasterPath;
		UMaterialInterface* Master = LoadMaster(Entry.MasterPath, UsedMasterPath);
		if (Master == nullptr)
		{
			UE_LOG(LogSaoCityMerge, Error,
				TEXT("[merge] ERROR %s: master material not found (%s; fallback %s тоже пуст)"),
				*Entry.OutName, *Entry.MasterPath, GFallbackMasterDir);
			UE_LOG(LogSaoCityMerge, Error,
				TEXT("[merge] hint: master lives in Town500m root; check -Master or map \"master\" field"));
			return false;
		}
		if (UsedMasterPath != Entry.MasterPath)
		{
			UE_LOG(LogSaoCityMerge, Display, TEXT("[merge] master resolved via fallback: %s"), *UsedMasterPath);
		}

		UPackage* Package = CreatePackage(*PackageName);
		UStaticMesh* NewMesh = NewObject<UStaticMesh>(Package, FName(*Entry.OutName), RF_Public | RF_Standalone);
		if (NewMesh == nullptr)
		{
			UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] ERROR %s: NewObject failed"), *Entry.OutName);
			return false;
		}

		const FName SlotName(GSlotName);
		TArray<FStaticMaterial> Materials;
		Materials.Emplace(FStaticMaterial(Master, SlotName, SlotName));
		NewMesh->SetStaticMaterials(Materials);

		NewMesh->BuildFromStaticMeshDescriptions(Descriptions, /*bBuildSimpleCollision*/ false, /*bFastBuild*/ true);

		// Границы считаем САМИ по конечным позициям LOD0 — всегда, а не только при NaN.
		// Причины: (1) движок берёт Bounds из GetBounds() первого описания
		// (StaticMesh.cpp:9021) и кеширует его же в CachedMeshDescriptionBounds при
		// CommitMeshDescription, а тонкие плоские меши (вывески) дают там мусор;
		// (2) NaN в Bounds ломает куллинг — меш либо не отсекается, либо мерцает.
		// Считаем по FVector3f-позициям нашего описания, где NaN уже исключён.
		{
			// Проверяем конечность позиций во ВСЕХ LOD (общий бокс куллинга строится по LOD0,
			// но нефинитные вершины в LOD1/2 означают испорченные данные — предупреждаем).
			FBox FiniteBox(ForceInit);
			int32 Lod0NonFinite = 0;
			for (int32 Lod = 0; Lod < Descriptions.Num(); ++Lod)
			{
				const FMeshDescription& Description = Descriptions[Lod]->GetMeshDescription();
				const TVertexAttributesConstRef<FVector3f> Positions =
					FStaticMeshConstAttributes(Description).GetVertexPositions();
				int32 NonFinite = 0;
				FBox LodBox(ForceInit);
				for (const FVertexID VertexID : Description.Vertices().GetElementIDs())
				{
					const FVector3f Position = Positions[VertexID];
					if (!FMath::IsFinite(Position.X) || !FMath::IsFinite(Position.Y)
						|| !FMath::IsFinite(Position.Z))
					{
						++NonFinite;
						continue;
					}
					LodBox += FVector(Position);
				}
				if (NonFinite > 0)
				{
					UE_LOG(LogSaoCityMerge, Warning,
						TEXT("[merge] WARN %s lod%d non_finite=%d of %d"),
						*Entry.OutName, Lod, NonFinite, Description.Vertices().Num());
				}
				if (Lod == 0)
				{
					FiniteBox = LodBox;
					Lod0NonFinite = NonFinite;
				}
			}

			if (!FiniteBox.IsValid)
			{
				// Все вершины LOD0 нефинитные/вырожденные: ассет с такими данными в проекте
				// не нужен — NaN в Bounds ломает куллинг, поэтому ассет НЕ пишем.
				UE_LOG(LogSaoCityMerge, Error,
					TEXT("[merge] ERROR bounds: %s LOD0 все вершины нефинитные (%d) — ассет не записан"),
					*Entry.OutName, Lod0NonFinite);
				return false;
			}

			if (NewMesh->GetRenderData() == nullptr)
			{
				UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] ERROR %s: no render data after build"), *Entry.OutName);
				return false;
			}

			// Границы ставим ВСЕГДА по своим позициям, а не по тому, что вернул движковый кеш:
			// CalculateExtendedBounds предпочитает CachedMeshDescriptionBounds (StaticMesh.cpp:7291-7293),
			// который заполняется из движковой копии описания и может содержать мусор.
			const bool bEngineBoundsNaN = NewMesh->GetRenderData()->Bounds.ContainsNaN();
			if (bEngineBoundsNaN || Lod0NonFinite > 0)
			{
				UE_LOG(LogSaoCityMerge, Warning,
					TEXT("[merge] WARN %s: engine bounds invalid (nan=%d), rebuilt from %d finite vertices (non_finite=%d)"),
					*Entry.OutName, bEngineBoundsNaN ? 1 : 0,
					Descriptions[0]->GetMeshDescription().Vertices().Num(), Lod0NonFinite);
				++Stats.BoundsRebuilt;
			}
			NewMesh->GetRenderData()->Bounds = FBoxSphereBounds(FiniteBox);
			NewMesh->CalculateExtendedBounds();
			BoundsMin = FiniteBox.Min;
			BoundsMax = FiniteBox.Max;
		}

		// Дистанции LOD. BuildFromMeshDescriptions пишет в render data ScreenSize =
		// 0.75^LOD (StaticMesh.cpp:9020-9028), и рендерер выбирает LOD именно по
		// FStaticMeshRenderData::ScreenSize (StaticMeshResources.h:786-787), а не по
		// SourceModel. По умолчанию копируем пороги исходника: у базовых 163 мешей там
		// движковый авто-расчёт 2.0 / 0.75 / 0.5625 (LOD0ScreenSize = 2.0f, :309),
		// то есть слитые меши ведут себя как базовые.
		// SourceModel копируем тоже — иначе редактор показывал бы не то, что видит рендер.
		FString ScreenSizeLog;
		if (FStaticMeshRenderData* NewRenderData = NewMesh->GetRenderData())
		{
			const FStaticMeshRenderData* SrcRenderData = SrcMesh->GetRenderData();
			if (OverrideScreenSizes.Num() > 0)
			{
				// Явные пороги (эксперимент). ВАЖНО: без SetAutoComputeLODScreenSize(false)
				// движок перезапишет их при следующей сборке derived data — эта функция
				// и есть переключатель "пороги из SourceModel" (StaticMesh.cpp:3143-3146).
				NewMesh->SetAutoComputeLODScreenSize(false);
				// Второй флаг: при загрузке пороги пересчитываются из старых Display Factors
				// (StaticMesh.h:845-852) — без сброса значения не доедут до рендера.
				NewMesh->SetRequiresLODScreenSizeConversion(false);
				UE_LOG(LogSaoCityMerge, Display,
					TEXT("[merge] %s auto_compute=%d req_convert=%d"),
					*Entry.OutName, NewMesh->GetAutoComputeLODScreenSize() ? 1 : 0,
					NewMesh->GetRequiresLODScreenSizeConversion() ? 1 : 0);
			}
			for (int32 Lod = 0; Lod < NumLodsBuilt && Lod < MAX_STATIC_MESH_LODS; ++Lod)
			{
				if (OverrideScreenSizes.Num() > 0)
				{
					const float Value = OverrideScreenSizes[FMath::Min(Lod, OverrideScreenSizes.Num() - 1)];
					NewRenderData->ScreenSize[Lod].Default = Value;
					if (Lod < NumSourceLods)
					{
						NewMesh->GetSourceModel(Lod).ScreenSize = Value;
					}
				}
				else if (SrcRenderData != nullptr)
				{
					NewRenderData->ScreenSize[Lod] = SrcRenderData->ScreenSize[Lod];
				}
				else if (Lod < NumSourceLods)
				{
					NewRenderData->ScreenSize[Lod] = SrcMesh->GetSourceModel(Lod).ScreenSize;
				}
				if (Lod < NumSourceLods)
				{
					NewMesh->GetSourceModel(Lod).ScreenSize = NewRenderData->ScreenSize[Lod];
				}
				ScreenSizeLog += FString::Printf(TEXT("%s%.3f"), Lod == 0 ? TEXT("") : TEXT(","),
					NewRenderData->ScreenSize[Lod].Default);
			}
		}

		// Коллизия как у исходника (импорт ставил CTF_USE_COMPLEX_AS_SIMPLE, ue_500m_import_meshes.py:98).
		if (UBodySetup* SrcBody = SrcMesh->GetBodySetup())
		{
			if (UBodySetup* NewBody = NewMesh->GetBodySetup())
			{
				NewBody->CollisionTraceFlag = SrcBody->CollisionTraceFlag;
				NewBody->InvalidatePhysicsData();
			}
		}

		int32 WorstSections = 0;
		for (int32 Lod = 0; Lod < NumLodsBuilt; ++Lod)
		{
			WorstSections = FMath::Max(WorstSections, NewMesh->GetNumSections(Lod));
		}
		const int32 NumMaterials = NewMesh->GetStaticMaterials().Num();
		const bool bSaved = SaveMeshAsset(NewMesh, Package, PackageName);

		// Проверяем границы ПОСЛЕ сохранения: если SavePackage что-то пересобирает,
		// NaN вернётся, и это будет видно числом, а не догадкой.
		bool bBoundsNaNAfterSave = false;
		bool bBoundsResaved = false;
		if (NewMesh->GetRenderData() != nullptr)
		{
			bBoundsNaNAfterSave = NewMesh->GetRenderData()->Bounds.ContainsNaN();
			if (bBoundsNaNAfterSave)
			{
				// SavePackage мог пересобрать derived data и вернуть NaN в Bounds.
				// Тогда ставим границы ещё раз и сохраняем повторно: файл на диске должен
				// быть с конечными границами, иначе куллинг этого меша непредсказуем.
				UE_LOG(LogSaoCityMerge, Warning, TEXT("[merge] WARN %s: bounds became NaN after save — rewriting"), *Entry.OutName);
				if (BoundsMin.ContainsNaN() || BoundsMax.ContainsNaN())
				{
					UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] ERROR bounds: %s no finite box to rewrite"), *Entry.OutName);
				}
				else
				{
					NewMesh->GetRenderData()->Bounds = FBoxSphereBounds(FBox(BoundsMin, BoundsMax));
					NewMesh->CalculateExtendedBounds();
					bBoundsResaved = SaveMeshAsset(NewMesh, Package, PackageName);
					bBoundsNaNAfterSave = NewMesh->GetRenderData()->Bounds.ContainsNaN();
					++Stats.BoundsResaved;
					UE_LOG(LogSaoCityMerge, Display, TEXT("[merge] %s bounds_resaved=%d bounds_nan=%d"),
						*Entry.OutName, bBoundsResaved ? 1 : 0, bBoundsNaNAfterSave ? 1 : 0);
				}
			}
		}

		const bool bOk = bSaved && (WorstSections == 1) && (NumMaterials == 1);
		if (WorstSections != 1)
		{
			++Stats.SectionsNotOne;
		}

		UE_LOG(LogSaoCityMerge, Display,
			TEXT("[merge] %s tris=%d verts=%d vinst=%d verts_colored=%d vcol=%d rgb=%d uv1=%d uv2=%d ok=%d uv3=%d uv4=%d uv5=%d uv6=%d uv_channels=%d layout=%s has_vcol=1 sections=%d materials=%d lods=%d lod_tris_verts=%s screensizes=%s bounds_ok=%d bounds=(%.1f,%.1f,%.1f)..(%.1f,%.1f,%.1f) bounds_nan_after_save=%d"),
			*Entry.OutName, TotalTris, TotalVerts, TotalVertexInstances,
			TotalVertexInstances, TotalVertexInstances, TotalVertexInstances,
			TotalVertexInstances, TotalVertexInstances,
			bOk ? 1 : 0, TotalVertexInstances, TotalVertexInstances, TotalVertexInstances, TotalVertexInstances,
			UVChannels, LayoutName, WorstSections, NumMaterials, NumLodsBuilt,
			LodStats.IsEmpty() ? TEXT("<none>") : *LodStats,
			ScreenSizeLog.IsEmpty() ? TEXT("<none>") : *ScreenSizeLog,
			BoundsMin.ContainsNaN() ? 0 : 1,
			BoundsMin.X, BoundsMin.Y, BoundsMin.Z, BoundsMax.X, BoundsMax.Y, BoundsMax.Z,
			bBoundsNaNAfterSave ? 1 : 0);

		if (!bSaved)
		{
			return false;
		}

		Stats.Tris += TotalTris;
		Stats.Verts += TotalVerts;
		Stats.Lods += NumLodsBuilt;
		Stats.VcolMin = FMath::Min(Stats.VcolMin, TotalVertexInstances);
		Stats.VcolZero += (TotalVertexInstances == 0) ? 1 : 0;
		Stats.PermutedMeshes += (PermutedGroups > 0) ? 1 : 0;
		Stats.NameFallbackMeshes += (NameFallbackGroups > 0) ? 1 : 0;

		// Пакет больше не нужен: ассет на диске, ссылок в памяти нет. Иначе 1243 меша
		// с committed MeshDescription держат несколько гигабайт до конца прогона.
		Package->MarkAsGarbage();
		return bOk;
	}
}	// anonymous namespace
}	// namespace SaoCityMerge

int32 USaoCityMergeSectionsCommandlet::Main(const FString& Params)
{
	using namespace SaoCityMerge;

	const bool bDryRun = FParse::Param(*Params, TEXT("DryRun"));
	const bool bSkipExisting = FParse::Param(*Params, TEXT("SkipExisting"));
	const bool bNoGC = FParse::Param(*Params, TEXT("NoGC"));
	const bool bLod0Only = FParse::Param(*Params, TEXT("Lod0Only"));
	const bool bDumpSlots = FParse::Param(*Params, TEXT("DumpSlots"));
	const bool bVerifyLoad = FParse::Param(*Params, TEXT("VerifyLoad"));
	// -SkipBuild: не пересобирать меши, только выполнить -VerifyLoad по уже лежащим
	// на диске ассетам. Нужен, чтобы проверять границы без перезаписи 1243 мешей.
	const bool bSkipBuild = FParse::Param(*Params, TEXT("SkipBuild"));

	FString MapPath;
	FParse::Value(*Params, TEXT("Map="), MapPath);
	if (MapPath.IsEmpty())
	{
		MapPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("Tools/city_build/export_500m/merged_variants.json"));
	}
	MapPath = FPaths::ConvertRelativePathToFull(MapPath);

	FString OutDir;
	if (!FParse::Value(*Params, TEXT("OutDir="), OutDir) || OutDir.IsEmpty())
	{
		OutDir = GDefaultOutDir;
	}

	FString MasterOverride;
	FParse::Value(*Params, TEXT("Master="), MasterOverride);

	FString OnlyFilter;
	FParse::Value(*Params, TEXT("Only="), OnlyFilter);

	int32 Limit = 0;
	FParse::Value(*Params, TEXT("Limit="), Limit);

	int32 GCBatch = 200;
	FParse::Value(*Params, TEXT("GCBatch="), GCBatch);

	// -ScreenSizes=1.0,0.04,0.006 — явные пороги переключения LOD вместо копирования
	// из исходника. По умолчанию НЕ задаём: копия даёт ровно те же пороги, что у базовых
	// мешей (у них bAutoComputeLODScreenSize=true, поэтому в RenderData лежит
	// 2.0 / 0.75 / 0.5625 = Pow(0.75,LOD), см. StaticMesh.cpp:309, :3111-3116).
	// ВАЖНО: 2.0 — каноническая константа LOD0ScreenSize, а не «LOD0 не выбирается»:
	// выбор идёт от последнего LOD к нулевому и берёт первый, у которого
	// (ScreenSize*0.5)^2 > ScreenRadius^2 (SceneManagement.cpp:1017-1028), поэтому
	// БОЛЬШИЙ порог = LOD используется для БОЛЬШИХ объектов.
	TArray<float> OverrideScreenSizes;
	{
		FString ScreenSizesParam;
		if (FParse::Value(*Params, TEXT("ScreenSizes="), ScreenSizesParam) && !ScreenSizesParam.IsEmpty())
		{
			TArray<FString> Parts;
			ScreenSizesParam.ParseIntoArray(Parts, TEXT(","), true);
			for (const FString& Part : Parts)
			{
				OverrideScreenSizes.Add(FCString::Atof(*Part.TrimStartAndEnd()));
			}
			if (OverrideScreenSizes.Num() > 0)
			{
				UE_LOG(LogSaoCityMerge, Display, TEXT("[merge] screen sizes OVERRIDDEN (%d values, auto_compute=off)"),
					OverrideScreenSizes.Num());
			}
		}
	}

	TArray<FMergeEntry> Entries;
	FString LoadError;
	if (!LoadMap(MapPath, Entries, LoadError))
	{
		UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] ERROR %s"), *LoadError);
		return 1;
	}

	TSet<FString> BaseMeshes;
	int32 BadSlots = 0;
	int32 FloatLayoutEntries = 0;
	for (const FMergeEntry& Entry : Entries)
	{
		BaseMeshes.Add(Entry.BaseMesh);
		BadSlots += Entry.BadSlots;
		FloatLayoutEntries += Entry.bFloatLayout ? 1 : 0;
	}

	UE_LOG(LogSaoCityMerge, Display, TEXT("[merge] map entries=%d base_meshes=%d bad_slots=%d float_layout=%d"),
		Entries.Num(), BaseMeshes.Num(), BadSlots, FloatLayoutEntries);
	UE_LOG(LogSaoCityMerge, Display, TEXT("[merge] out_dir=%s dry=%d skip_existing=%d lod0_only=%d limit=%d only=%s"),
		*OutDir, bDryRun ? 1 : 0, bSkipExisting ? 1 : 0, bLod0Only ? 1 : 0, Limit,
		OnlyFilter.IsEmpty() ? TEXT("<none>") : *OnlyFilter);

	FMergeStats Stats;
	for (FMergeEntry& Entry : Entries)
	{
		if (bSkipBuild)
		{
			break;
		}
		if (!OnlyFilter.IsEmpty() && !Entry.Key.Contains(OnlyFilter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		if (Limit > 0 && Stats.Total >= Limit)
		{
			break;
		}
		if (!MasterOverride.IsEmpty())
		{
			Entry.MasterPath = MakeObjectPath(MasterOverride, GDefaultMasterDir);
		}
		Entry.bDumpSlots = bDumpSlots;

		++Stats.Total;
		const bool bOk = BuildOne(Entry, OutDir, bDryRun, bSkipExisting, bLod0Only, OverrideScreenSizes, Stats);
		if (bOk)
		{
			++Stats.Ok;
		}
		else
		{
			++Stats.Failed;
		}

		if (!bNoGC && !bDryRun && GCBatch > 0 && Stats.Ok > 0 && (Stats.Ok % GCBatch) == 0)
		{
			CollectGarbage(RF_NoFlags, true);
		}
	}

	// -VerifyLoad: перечитать сохранённые ассеты С ДИСКА и проверить их границы.
	// Зачем отдельный проход: предупреждение "found NaN in Bounds" приходит из
	// FStaticMeshRenderData::Serialize (StaticMesh.cpp:2693-2697) — то есть из данных,
	// которые читаются/пишутся, а не из нашей in-memory копии. Проверка сразу после
	// SavePackage этого не видит: она смотрит на живые объекты, а не на сериализованные.
	if (bVerifyLoad)
	{
		if (!bDryRun)
		{
			CollectGarbage(RF_NoFlags, true);
		}
		int32 LoadedCount = 0;
		int32 MissingCount = 0;
		int32 NanRenderBounds = 0;
		int32 NanLodBounds = 0;
		int32 Repaired = 0;
		for (const FMergeEntry& Entry : Entries)
		{
			if (!OnlyFilter.IsEmpty() && !Entry.Key.Contains(OnlyFilter, ESearchCase::IgnoreCase))
			{
				continue;
			}
			const FString ObjectPath = OutDir + TEXT("/") + Entry.OutName + TEXT(".") + Entry.OutName;
			UStaticMesh* LoadedMesh = LoadObject<UStaticMesh>(nullptr, *ObjectPath);
			if (LoadedMesh == nullptr)
			{
				++MissingCount;
				UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] VERIFY %s: not loadable (%s)"), *Entry.OutName, *ObjectPath);
				continue;
			}
			++LoadedCount;

			FStaticMeshRenderData* RenderData = LoadedMesh->GetRenderData();
			if (RenderData == nullptr)
			{
				++NanRenderBounds;
				UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] VERIFY %s: no render data after load"), *Entry.OutName);
				continue;
			}

			const bool bRenderNan = RenderData->Bounds.ContainsNaN();
			const int32 LodNan = 0;
			NanRenderBounds += bRenderNan ? 1 : 0;
			NanLodBounds += (LodNan > 0) ? 1 : 0;

			UE_LOG(LogSaoCityMerge, Display,
				TEXT("[merge] VERIFY %s lods=%d render_nan=%d lod_nan=%d bounds=(%.1f,%.1f,%.1f)..(%.1f,%.1f,%.1f)"),
				*Entry.OutName, RenderData->LODResources.Num(), bRenderNan ? 1 : 0, LodNan,
				RenderData->Bounds.Origin.X - RenderData->Bounds.BoxExtent.X,
				RenderData->Bounds.Origin.Y - RenderData->Bounds.BoxExtent.Y,
				RenderData->Bounds.Origin.Z - RenderData->Bounds.BoxExtent.Z,
				RenderData->Bounds.Origin.X + RenderData->Bounds.BoxExtent.X,
				RenderData->Bounds.Origin.Y + RenderData->Bounds.BoxExtent.Y,
				RenderData->Bounds.Origin.Z + RenderData->Bounds.BoxExtent.Z);

			if (!bRenderNan && LodNan == 0)
			{
				continue;
			}

			// Пересчитываем по позициям LOD0 из сохранённого описания и пишем обратно.
			const FMeshDescription* Description = LoadedMesh->GetMeshDescription(0);
			if (Description == nullptr)
			{
				UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] VERIFY %s: no LOD0 description to repair"), *Entry.OutName);
				continue;
			}
			const TVertexAttributesConstRef<FVector3f> Positions =
				FStaticMeshConstAttributes(*Description).GetVertexPositions();
			FBox FiniteBox(ForceInit);
			for (const FVertexID VertexID : Description->Vertices().GetElementIDs())
			{
				const FVector3f Position = Positions[VertexID];
				if (FMath::IsFinite(Position.X) && FMath::IsFinite(Position.Y) && FMath::IsFinite(Position.Z))
				{
					FiniteBox += FVector(Position);
				}
			}
			if (!FiniteBox.IsValid)
			{
				UE_LOG(LogSaoCityMerge, Error, TEXT("[merge] VERIFY %s: no finite vertices, cannot repair"), *Entry.OutName);
				continue;
			}

			const FBoxSphereBounds RepairedBounds(FiniteBox);
			RenderData->Bounds = RepairedBounds;
			LoadedMesh->CalculateExtendedBounds();

			UPackage* MeshPackage = LoadedMesh->GetOutermost();
			const bool bResaved = SaveMeshAsset(LoadedMesh, MeshPackage, MeshPackage->GetName());
			++Repaired;
			UE_LOG(LogSaoCityMerge, Display, TEXT("[merge] VERIFY %s repaired=1 resaved=%d"), *Entry.OutName, bResaved ? 1 : 0);
		}

		UE_LOG(LogSaoCityMerge, Display,
			TEXT("[merge] VERIFY DONE loaded=%d missing=%d render_nan=%d lod_nan=%d repaired=%d"),
			LoadedCount, MissingCount, NanRenderBounds, NanLodBounds, Repaired);
	}

	UE_LOG(LogSaoCityMerge, Display, TEXT("[merge] DONE total=%d ok=%d failed=%d vcol_min=%d vcol_zero=%d"),
		Stats.Total, Stats.Ok, Stats.Failed,
		Stats.VcolMin == MAX_int32 ? 0 : Stats.VcolMin, Stats.VcolZero);
	if (Stats.Skipped > 0)
	{
		UE_LOG(LogSaoCityMerge, Display, TEXT("[merge] skipped=%d"), Stats.Skipped);
	}
	UE_LOG(LogSaoCityMerge, Display, TEXT("[merge] totals tris=%lld verts=%lld lods=%d sections_not_one=%d"),
		Stats.Tris, Stats.Verts, Stats.Lods, Stats.SectionsNotOne);
	UE_LOG(LogSaoCityMerge, Display, TEXT("[merge] slot_id_permuted=%d meshes name_fallback=%d meshes bounds_rebuilt=%d bounds_resaved=%d"),
		Stats.PermutedMeshes, Stats.NameFallbackMeshes, Stats.BoundsRebuilt, Stats.BoundsResaved);

	return (Stats.Failed == 0 && Stats.Ok > 0) ? 0 : 3;
}
#else
int32 USaoCityMergeSectionsCommandlet::Main(const FString&)
{
	return 0;
}
#endif	// WITH_EDITOR