// Copyright Epic Games, Inc. All Rights Reserved.

#include "Perf/SaoSlashWaveBakeCommandlet.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StaticMesh.h"
#include "HAL/FileManager.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "MeshDescription.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "NiagaraEditorModule.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraExternalSystemEditorUtilities.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoSlashBake, Log, All);

// Named namespace outside the anonymous one: identical helper names in several
// commandlets otherwise collide in one unity TU (C2084/C2373/C2995).
namespace SaoSlashWaveBake
{
namespace
{
	const TCHAR* GMaterialPkgName = TEXT("/Game/Skills/Materials/M_SaoSlashWave");
	const TCHAR* GMaterialObjPath = TEXT("/Game/Skills/Materials/M_SaoSlashWave.M_SaoSlashWave");
	const TCHAR* GMeshPkgName = TEXT("/Game/Skills/Meshes/SM_SaoSlashArc");
	const TCHAR* GMeshObjPath = TEXT("/Game/Skills/Meshes/SM_SaoSlashArc.SM_SaoSlashArc");

	const TCHAR* GNiagaraFolder = TEXT("/Game/Skills/VFX");
	const TCHAR* GNiagaraName = TEXT("NS_SaoSlashWave");
	const TCHAR* GNiagaraPkgName = TEXT("/Game/Skills/VFX/NS_SaoSlashWave");
	const TCHAR* GNiagaraObjPath = TEXT("/Game/Skills/VFX/NS_SaoSlashWave.NS_SaoSlashWave");

	const TCHAR* GTemplateSysDirectional = TEXT("/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst.DirectionalBurst");
	const TCHAR* GTemplateEmUpwardMesh = TEXT("/Niagara/DefaultAssets/Templates/Emitters/UpwardMeshBurst.UpwardMeshBurst");

	bool SaveAssetPackage(UObject* Asset)
	{
		if (!Asset)
		{
			return false;
		}
		Asset->MarkPackageDirty();
		UPackage* Pkg = Asset->GetOutermost();
		const FString FileName = FPackageName::LongPackageNameToFilename(Pkg->GetName(), FPackageName::GetAssetPackageExtension());
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(FileName), true);
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		if (!UPackage::SavePackage(Pkg, Asset, *FileName, SaveArgs))
		{
			UE_LOG(LogSaoSlashBake, Error, TEXT("Failed to save package %s"), *FileName);
			return false;
		}
		FAssetRegistryModule::AssetCreated(Asset);
		return true;
	}

	void DeletePackageIfExists(const TCHAR* PackageName)
	{
		const FString ExistingFile = FPackageName::LongPackageNameToFilename(
			PackageName, FPackageName::GetAssetPackageExtension());
		if (IFileManager::Get().FileExists(*ExistingFile))
		{
			IFileManager::Get().Delete(*ExistingFile);
		}
	}

	void LogContextErrors(const TCHAR* StepName, const FNiagaraExternalEditContext& Ctx)
	{
		for (const FText& Err : Ctx.Errors)
		{
			UE_LOG(LogSaoSlashBake, Warning, TEXT("[%s] %s"), StepName, *Err.ToString());
		}
	}

	void DumpScriptStack(UNiagaraSystem* System, FName EmitterName, const FNiagaraExt_ScriptStackTopology& Stack)
	{
		if (Stack.Modules.IsEmpty())
		{
			return;
		}
		UE_LOG(LogSaoSlashBake, Display, TEXT("  [%s / %s] modules=%d"),
			*EmitterName.ToString(), *Stack.ScriptName.ToString(), Stack.Modules.Num());
		for (const FNiagaraExt_ModuleTopology& Mod : Stack.Modules)
		{
			UE_LOG(LogSaoSlashBake, Display, TEXT("    Module '%s' enabled=%d"), *Mod.ModuleName.ToString(), Mod.Enabled ? 1 : 0);
			for (const FNiagaraExt_StackInputTopology& Inp : Mod.Inputs)
			{
				if (!Inp.bIsVisible)
				{
					continue;
				}
				FNiagaraExt_StackItemReference Ref(System, EmitterName, Stack.ScriptName, Mod.ModuleName);
				Ref.InputNameStack = { Inp.Name };
				FNiagaraExternalEditContext ValCtx(System);
				FNiagaraExt_StackInputValue Val;
				UNiagaraExternalEditUtilities::GetStackInputData(Ref, Val, ValCtx);
				UE_LOG(LogSaoSlashBake, Display, TEXT("      Input '%s' (type=%s edit=%d sw=%d dyn=%d)"),
					*Inp.Name.ToString(), *Inp.Type.GetName(),
					Inp.bIsEditable ? 1 : 0, Inp.bIsStaticSwitch ? 1 : 0, Inp.bIsDynamic ? 1 : 0);
			}
		}
	}

	void DumpSystem(UNiagaraSystem* Sys, const TCHAR* Label)
	{
		if (!Sys)
		{
			return;
		}
		UE_LOG(LogSaoSlashBake, Display, TEXT("====== DUMP %s ======"), Label);
		FNiagaraExternalEditContext Ctx(Sys);
		FNiagaraExt_SystemSummary Summary;
		UNiagaraExternalEditUtilities::GetSystemSummary(Sys, Summary, Ctx);
		for (const FNiagaraExt_EmitterSummary& Em : Summary.Emitters)
		{
			FNiagaraExt_StackItemReference EmRef(Sys, Em.EmitterName);
			FNiagaraExternalEditContext EmCtx(Sys);
			FNiagaraExt_EmitterTopology Topo;
			UNiagaraExternalEditUtilities::GetEmitterTopology(EmRef, Topo, EmCtx);
			DumpScriptStack(Sys, Em.EmitterName, Topo.EmitterSpawnScript);
			DumpScriptStack(Sys, Em.EmitterName, Topo.EmitterUpdateScript);
			DumpScriptStack(Sys, Em.EmitterName, Topo.ParticleSpawnScript);
			DumpScriptStack(Sys, Em.EmitterName, Topo.ParticleUpdateScript);
		}
	}

	void AddUserVarFloat(UNiagaraSystem* System, FName Name, float DefaultVal)
	{
		FNiagaraExt_UserVariable Var;
		Var.Name = Name;
		Var.Type = FNiagaraTypeDefinition::GetFloatDef();
		Var.DefaultValue.InitializeAs<FNiagaraFloat>(FNiagaraFloat{ DefaultVal });
		FNiagaraExternalEditContext Ctx(System);
		UNiagaraExternalEditUtilities::AddUserVariable(System, Var, Ctx);
		LogContextErrors(TEXT("AddUserVarFloat"), Ctx);
	}

	void AddUserVarColor(UNiagaraSystem* System, FName Name, const FLinearColor& DefaultVal)
	{
		FNiagaraExt_UserVariable Var;
		Var.Name = Name;
		Var.Type = FNiagaraTypeDefinition::GetColorDef();
		Var.DefaultValue.InitializeAs<FLinearColor>(DefaultVal);
		FNiagaraExternalEditContext Ctx(System);
		UNiagaraExternalEditUtilities::AddUserVariable(System, Var, Ctx);
		LogContextErrors(TEXT("AddUserVarColor"), Ctx);
	}

	void AddUserVarVec3(UNiagaraSystem* System, FName Name, const FVector3f& DefaultVal)
	{
		FNiagaraExt_UserVariable Var;
		Var.Name = Name;
		Var.Type = FNiagaraTypeDefinition::GetVec3Def();
		Var.DefaultValue.InitializeAs(FNiagaraTypeDefinition::GetVec3Def().GetScriptStruct(),
			reinterpret_cast<const uint8*>(&DefaultVal));
		FNiagaraExternalEditContext Ctx(System);
		UNiagaraExternalEditUtilities::AddUserVariable(System, Var, Ctx);
		LogContextErrors(TEXT("AddUserVarVec3"), Ctx);
	}

	FNiagaraExt_StackItemReference MakeInputRef(UNiagaraSystem* System, FName Emitter, FName Script, FName Module,
		std::initializer_list<FName> Inputs)
	{
		FNiagaraExt_StackItemReference Ref(System, Emitter, Script, Module);
		for (FName Inp : Inputs)
		{
			Ref.InputNameStack.Add(Inp);
		}
		return Ref;
	}

	template <typename T>
	void SetStackLocal(const FNiagaraExt_StackItemReference& Ref, const T& Value, const TCHAR* Tag)
	{
		FNiagaraExt_StackInputValue Val;
		Val.InitializeAs<T>(Value);
		FNiagaraExternalEditContext Ctx(Ref);
		UNiagaraExternalEditUtilities::SetStackInputData(Ref, Val, Ctx);
		LogContextErrors(Tag, Ctx);
	}

	void SetStackLocalVec2(const FNiagaraExt_StackItemReference& Ref, const FVector2f& Vec, const TCHAR* Tag)
	{
		FNiagaraExt_StackInputValue Val;
		Val.InitializeAs(FNiagaraTypeDefinition::GetVec2Def().GetScriptStruct(), reinterpret_cast<const uint8*>(&Vec));
		FNiagaraExternalEditContext Ctx(Ref);
		UNiagaraExternalEditUtilities::SetStackInputData(Ref, Val, Ctx);
		LogContextErrors(Tag, Ctx);
	}

	void SetStackLocalVec3(const FNiagaraExt_StackItemReference& Ref, const FVector3f& Vec, const TCHAR* Tag)
	{
		FNiagaraExt_StackInputValue Val;
		Val.InitializeAs(FNiagaraTypeDefinition::GetVec3Def().GetScriptStruct(), reinterpret_cast<const uint8*>(&Vec));
		FNiagaraExternalEditContext Ctx(Ref);
		UNiagaraExternalEditUtilities::SetStackInputData(Ref, Val, Ctx);
		LogContextErrors(Tag, Ctx);
	}

	void SetStackLinked(const FNiagaraExt_StackItemReference& Ref, FName UserVarName,
		const FNiagaraTypeDefinition& VarType, const TCHAR* Tag)
	{
		FNiagaraExt_StackInputValue Val;
		FNiagaraExt_StackInputData_Linked& Linked = Val.InitializeAs<FNiagaraExt_StackInputData_Linked>();
		Linked.LinkedVariable.Name = UserVarName;
		Linked.LinkedVariable.Type = VarType;
		FNiagaraExternalEditContext Ctx(Ref);
		UNiagaraExternalEditUtilities::SetStackInputData(Ref, Val, Ctx);
		LogContextErrors(Tag, Ctx);
	}

	void SetStackEnumBySuffix(const FNiagaraExt_StackItemReference& Ref, const FString& ValueSuffix, const TCHAR* Tag)
	{
		FNiagaraExternalEditContext ReadCtx(Ref);
		FNiagaraExt_StackInputValue Cur;
		UNiagaraExternalEditUtilities::GetStackInputData(Ref, Cur, ReadCtx);
		const FNiagaraExt_StackInputData_Enum* CurEnum = Cur.GetPtr<FNiagaraExt_StackInputData_Enum>();
		if (!CurEnum || !CurEnum->Enum)
		{
			UE_LOG(LogSaoSlashBake, Warning, TEXT("[%s] input is not an enum"), Tag);
			return;
		}
		for (int32 i = 0; i < CurEnum->Enum->NumEnums() - 1; ++i)
		{
			const FName EnumName = CurEnum->Enum->GetNameByIndex(i);
			const FText DisplayText = CurEnum->Enum->GetDisplayNameTextByIndex(i);
			if (EnumName.ToString().EndsWith(ValueSuffix)
				|| DisplayText.ToString().Equals(ValueSuffix, ESearchCase::IgnoreCase))
			{
				FNiagaraExt_StackInputValue NewVal;
				FNiagaraExt_StackInputData_Enum& OutEnum = NewVal.InitializeAs<FNiagaraExt_StackInputData_Enum>();
				OutEnum.Enum = CurEnum->Enum;
				OutEnum.EnumName = EnumName;
				OutEnum.DisplayName = DisplayText;
				FNiagaraExternalEditContext WriteCtx(Ref);
				UNiagaraExternalEditUtilities::SetStackInputData(Ref, NewVal, WriteCtx);
				LogContextErrors(Tag, WriteCtx);
				return;
			}
		}
		UE_LOG(LogSaoSlashBake, Warning, TEXT("[%s] enum value '%s' not found on %s"),
			Tag, *ValueSuffix, *CurEnum->Enum->GetName());
	}

	UMaterial* BakeSlashMaterial(bool bReset)
	{
		if (bReset)
		{
			DeletePackageIfExists(GMaterialPkgName);
		}

		UPackage* Pkg = CreatePackage(GMaterialPkgName);
		if (!Pkg)
		{
			return nullptr;
		}
		Pkg->FullyLoad();

		UMaterial* Mat = FindObject<UMaterial>(Pkg, TEXT("M_SaoSlashWave"));
		if (!Mat)
		{
			Mat = NewObject<UMaterial>(Pkg, FName(TEXT("M_SaoSlashWave")), RF_Public | RF_Standalone);
		}
		if (!Mat)
		{
			return nullptr;
		}

		Mat->PreEditChange(nullptr);
		UMaterialEditingLibrary::DeleteAllMaterialExpressions(Mat);

		Mat->BlendMode = BLEND_Additive;
		Mat->SetShadingModel(MSM_Unlit);
		Mat->TwoSided = true;
		UMaterialEditingLibrary::SetBaseMaterialUsage(Mat, EMaterialUsage::MATUSAGE_NiagaraMeshParticles, true);
		UMaterialEditingLibrary::SetBaseMaterialUsage(Mat, EMaterialUsage::MATUSAGE_NiagaraSprites, true);

		auto* TexCoord = Cast<UMaterialExpressionTextureCoordinate>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionTextureCoordinate::StaticClass(), -900, 0));

		auto* MaskU = Cast<UMaterialExpressionComponentMask>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionComponentMask::StaticClass(), -700, -140));
		MaskU->R = 1; MaskU->G = 0; MaskU->B = 0; MaskU->A = 0;

		auto* MaskV = Cast<UMaterialExpressionComponentMask>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionComponentMask::StaticClass(), -700, 120));
		MaskV->R = 0; MaskV->G = 1; MaskV->B = 0; MaskV->A = 0;

		auto* OneMinusU = Cast<UMaterialExpressionOneMinus>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionOneMinus::StaticClass(), -520, -60));
		auto* MulU1Minus = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -360, -120));
		auto* Const4 = Cast<UMaterialExpressionConstant>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionConstant::StaticClass(), -360, -20));
		Const4->R = 4.0f;

		auto* MulArc4 = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -220, -120));
		auto* ClampArc = Cast<UMaterialExpressionClamp>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionClamp::StaticClass(), -80, -120));
		auto* PowArc = Cast<UMaterialExpressionPower>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionPower::StaticClass(), 60, -120));
		PowArc->ConstExponent = 0.55f;

		auto* PowBladeV = Cast<UMaterialExpressionPower>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionPower::StaticClass(), -360, 120));
		PowBladeV->ConstExponent = 1.15f;

		auto* MaskUV = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 220, 0));

		auto* ParticleColor = Cast<UMaterialExpressionParticleColor>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionParticleColor::StaticClass(), -220, -320));
		auto* VertexColor = Cast<UMaterialExpressionVertexColor>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionVertexColor::StaticClass(), -220, -480));

		auto* ColorRGBMul = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 60, -380));
		auto* IntensityParam = Cast<UMaterialExpressionScalarParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionScalarParameter::StaticClass(), 60, -240));
		IntensityParam->ParameterName = FName(TEXT("WaveIntensity"));
		IntensityParam->DefaultValue = 2.6f;

		auto* ColorWithIntensity = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 240, -340));

		auto* AlphaMulPV = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 240, 160));
		auto* OpacityRaw = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 380, 100));
		auto* FinalOpacity = Cast<UMaterialExpressionClamp>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionClamp::StaticClass(), 520, 100));

		bool bAllConnected = true;
		auto ConnectExpr = [&bAllConnected](UMaterialExpression* From, const TCHAR* OutPin, UMaterialExpression* To, const TCHAR* InPin, const TCHAR* Desc)
		{
			if (!UMaterialEditingLibrary::ConnectMaterialExpressions(From, OutPin, To, InPin))
			{
				UE_LOG(LogSaoSlashBake, Error, TEXT("Material connect failed: %s"), Desc);
				bAllConnected = false;
			}
		};

		ConnectExpr(TexCoord, TEXT(""), MaskU, TEXT(""), TEXT("TexCoord->MaskU"));
		ConnectExpr(TexCoord, TEXT(""), MaskV, TEXT(""), TEXT("TexCoord->MaskV"));
		ConnectExpr(MaskU, TEXT(""), OneMinusU, TEXT(""), TEXT("MaskU->OneMinusU"));
		ConnectExpr(MaskU, TEXT(""), MulU1Minus, TEXT("A"), TEXT("MaskU->Mul.A"));
		ConnectExpr(OneMinusU, TEXT(""), MulU1Minus, TEXT("B"), TEXT("OneMinusU->Mul.B"));
		ConnectExpr(MulU1Minus, TEXT(""), MulArc4, TEXT("A"), TEXT("Mul->MulArc4.A"));
		ConnectExpr(Const4, TEXT(""), MulArc4, TEXT("B"), TEXT("4->MulArc4.B"));
		ConnectExpr(MulArc4, TEXT(""), ClampArc, TEXT(""), TEXT("MulArc4->ClampArc"));
		ConnectExpr(ClampArc, TEXT(""), PowArc, TEXT("Base"), TEXT("ClampArc->PowArc"));

		ConnectExpr(MaskV, TEXT(""), PowBladeV, TEXT("Base"), TEXT("MaskV->PowBladeV"));
		ConnectExpr(PowArc, TEXT(""), MaskUV, TEXT("A"), TEXT("PowArc->MaskUV.A"));
		ConnectExpr(PowBladeV, TEXT(""), MaskUV, TEXT("B"), TEXT("PowBladeV->MaskUV.B"));

		ConnectExpr(ParticleColor, TEXT(""), ColorRGBMul, TEXT("A"), TEXT("ParticleColor.RGB->Mul.A"));
		ConnectExpr(VertexColor, TEXT(""), ColorRGBMul, TEXT("B"), TEXT("VertexColor.RGB->Mul.B"));
		ConnectExpr(ColorRGBMul, TEXT(""), ColorWithIntensity, TEXT("A"), TEXT("RGB->Intensity.A"));
		ConnectExpr(IntensityParam, TEXT(""), ColorWithIntensity, TEXT("B"), TEXT("Intensity->B"));

		ConnectExpr(ParticleColor, TEXT("A"), AlphaMulPV, TEXT("A"), TEXT("ParticleColor.A->Alpha.A"));
		ConnectExpr(VertexColor, TEXT("A"), AlphaMulPV, TEXT("B"), TEXT("VertexColor.A->Alpha.B"));
		ConnectExpr(AlphaMulPV, TEXT(""), OpacityRaw, TEXT("A"), TEXT("AlphaMulPV->Opacity.A"));
		ConnectExpr(MaskUV, TEXT(""), OpacityRaw, TEXT("B"), TEXT("MaskUV->Opacity.B"));
		ConnectExpr(OpacityRaw, TEXT(""), FinalOpacity, TEXT(""), TEXT("OpacityRaw->FinalOpacity"));

		if (!UMaterialEditingLibrary::ConnectMaterialProperty(ColorWithIntensity, TEXT(""), MP_EmissiveColor)
			|| !UMaterialEditingLibrary::ConnectMaterialProperty(FinalOpacity, TEXT(""), MP_Opacity))
		{
			UE_LOG(LogSaoSlashBake, Error, TEXT("Material property connect failed for %s"), GMaterialPkgName);
			bAllConnected = false;
		}
		if (!bAllConnected)
		{
			return nullptr;
		}

		Mat->PostEditChange();
		UMaterialEditingLibrary::RecompileMaterial(Mat);

		if (!SaveAssetPackage(Mat))
		{
			return nullptr;
		}

		UE_LOG(LogSaoSlashBake, Display, TEXT("Saved material %s cleanly"), GMaterialPkgName);
		return Mat;
	}

	UStaticMesh* BakeCrescentMesh(UMaterialInterface* SlashMaterial, bool bReset)
	{
		if (bReset)
		{
			DeletePackageIfExists(GMeshPkgName);
		}

		UPackage* Pkg = CreatePackage(GMeshPkgName);
		if (!Pkg)
		{
			return nullptr;
		}
		Pkg->FullyLoad();

		UStaticMesh* Mesh = FindObject<UStaticMesh>(Pkg, TEXT("SM_SaoSlashArc"));
		if (!Mesh)
		{
			Mesh = NewObject<UStaticMesh>(Pkg, FName(TEXT("SM_SaoSlashArc")), RF_Public | RF_Standalone);
		}
		if (!Mesh)
		{
			return nullptr;
		}

		FMeshDescription MeshDesc;
		FStaticMeshAttributes Attr(MeshDesc);
		Attr.Register();

		const FPolygonGroupID PolyGroup = MeshDesc.CreatePolygonGroup();
		const FName MatSlotName(TEXT("SlashWave"));
		Attr.GetPolygonGroupMaterialSlotNames()[PolyGroup] = MatSlotName;

		TVertexAttributesRef<FVector3f> Positions = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attr.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		TVertexInstanceAttributesRef<FVector4f> Colors = Attr.GetVertexInstanceColors();
		UVs.SetNumChannels(1);

		// Серповидная закруглённая дуга в локальной системе актёра волны:
		//   +X — направление полёта вперёд (выпуклая режущая кромка дуги);
		//   +Y — ось размаха по диагонали (~124 см размах);
		//   +Z — мягкий изгиб дуги, видимый даже строго по курсу полёта.
		constexpr int32 ArcSegments = 36;
		constexpr int32 ProfileRows = 4; // плавный переход от воздушного хвоста (0) к яркому лезвию (1)
		constexpr float HalfArcRad = FMath::DegreesToRadians(65.0f);
		constexpr float ChordRadiusCm = 98.0f;
		constexpr float ForwardCurveCm = 52.0f;
		constexpr float MaxDepthCm = 38.0f;
		constexpr float TipDepthCm = 2.0f;
		constexpr float ArchBowZCm = 22.0f;

		const float RowV[ProfileRows] = { 0.0f, 0.45f, 0.82f, 1.0f };
		const float RowAlpha[ProfileRows] = { 0.0f, 0.55f, 0.92f, 1.0f };
		const float RowArchScale[ProfileRows] = { 0.0f, 0.55f, 0.98f, 0.85f };

		TArray<FVertexInstanceID> GridInstances;
		GridInstances.SetNum((ArcSegments + 1) * ProfileRows);

		MeshDesc.ReserveNewVertices((ArcSegments + 1) * ProfileRows);
		MeshDesc.ReserveNewVertexInstances((ArcSegments + 1) * ProfileRows);
		MeshDesc.ReserveNewTriangles(ArcSegments * (ProfileRows - 1) * 2);

		const float CosEdge = FMath::Cos(HalfArcRad);
		for (int32 Seg = 0; Seg <= ArcSegments; ++Seg)
		{
			const float U = static_cast<float>(Seg) / static_cast<float>(ArcSegments);
			const float T = U * 2.0f - 1.0f; // -1..1
			const float Angle = T * HalfArcRad;

			const float PosY = ChordRadiusCm * FMath::Sin(Angle);
			const float LeadX = ForwardCurveCm * (FMath::Cos(Angle) - CosEdge);
			const float CenterBell = FMath::Pow(FMath::Max(0.0f, FMath::Cos(T * HALF_PI)), 0.75f);
			const float DepthX = FMath::Lerp(TipDepthCm, MaxDepthCm, CenterBell);
			const float BaseBowZ = ArchBowZCm * CenterBell;
			const float TipFade = FMath::Pow(FMath::Max(0.0f, FMath::Sin(U * PI)), 0.65f);

			for (int32 Row = 0; Row < ProfileRows; ++Row)
			{
				const float V = RowV[Row];
				const float X = LeadX - DepthX * (1.0f - V);
				const float Z = BaseBowZ * RowArchScale[Row];

				const FVertexID VertID = MeshDesc.CreateVertex();
				Positions[VertID] = FVector3f(X, PosY, Z);

				const FVertexInstanceID InstID = MeshDesc.CreateVertexInstance(VertID);
				Normals[InstID] = FVector3f(0.25f, 0.0f, 0.968f).GetSafeNormal();
				UVs.Set(InstID, 0, FVector2f(U, V));
				Colors[InstID] = FVector4f(1.0f, 1.0f, 1.0f, TipFade * RowAlpha[Row]);

				GridInstances[Seg * ProfileRows + Row] = InstID;
			}
		}

		for (int32 Seg = 0; Seg < ArcSegments; ++Seg)
		{
			for (int32 Row = 0; Row < ProfileRows - 1; ++Row)
			{
				const FVertexInstanceID I00 = GridInstances[Seg * ProfileRows + Row];
				const FVertexInstanceID I10 = GridInstances[(Seg + 1) * ProfileRows + Row];
				const FVertexInstanceID I11 = GridInstances[(Seg + 1) * ProfileRows + (Row + 1)];
				const FVertexInstanceID I01 = GridInstances[Seg * ProfileRows + (Row + 1)];

				MeshDesc.CreateTriangle(PolyGroup, { I00, I10, I11 });
				MeshDesc.CreateTriangle(PolyGroup, { I00, I11, I01 });
			}
		}

		Mesh->InitResources();
		Mesh->SetLightingGuid(FGuid::NewGuid());
		Mesh->GetStaticMaterials().Reset();
		Mesh->GetStaticMaterials().Add(FStaticMaterial(SlashMaterial, MatSlotName, MatSlotName));
		Mesh->SetNumSourceModels(1);

		UStaticMesh::FBuildMeshDescriptionsParams BuildParams;
		BuildParams.bCommitMeshDescription = true;
		BuildParams.bMarkPackageDirty = true;
		BuildParams.bFastBuild = false;
		Mesh->BuildFromMeshDescriptions({ &MeshDesc }, BuildParams);

		if (!SaveAssetPackage(Mesh))
		{
			return nullptr;
		}

		UE_LOG(LogSaoSlashBake, Display, TEXT("Saved crescent mesh %s cleanly (bounds=%s)"),
			GMeshPkgName, *Mesh->GetBounds().BoxExtent.ToCompactString());
		return Mesh;
	}

	bool BakeNiagaraSlashSystem(UStaticMesh* CrescentMesh, UMaterialInterface* SlashMat, bool bReset)
	{
		if (bReset)
		{
			DeletePackageIfExists(GNiagaraPkgName);
		}

		UNiagaraSystem* TemplateSys = LoadObject<UNiagaraSystem>(nullptr, GTemplateSysDirectional);
		UNiagaraEmitter* MeshEmitterTemplate = LoadObject<UNiagaraEmitter>(nullptr, GTemplateEmUpwardMesh);
		if (!TemplateSys || !MeshEmitterTemplate)
		{
			UE_LOG(LogSaoSlashBake, Error, TEXT("Niagara template missing (sys=%p emitter=%p)"), TemplateSys, MeshEmitterTemplate);
			return false;
		}

		UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, GNiagaraObjPath);
		if (!System)
		{
			FNiagaraExternalEditContext CreateCtx;
			System = UNiagaraExternalEditUtilities::CreateNiagaraSystem(GNiagaraName, GNiagaraFolder, TemplateSys, CreateCtx);
			LogContextErrors(TEXT("CreateNiagaraSystem"), CreateCtx);
		}
		if (!System)
		{
			return false;
		}

		// Убираем лишний ленточный эмиттер из DirectionalBurst, оставляем только шлейф ветра.
		{
			FNiagaraExternalEditContext RemCtx(System);
			UNiagaraExternalEditUtilities::RemoveEmitter(FNiagaraExt_StackItemReference(System, FName(TEXT("LocationBasedRibbon"))), RemCtx);
		}

		// Добавляем Mesh-эмиттер для закруглённой серповидной полоски.
		const FName EMesh(TEXT("SlashArcMesh"));
		const FName EWind(TEXT("DirectionalBurst"));
		{
			FNiagaraExternalEditContext AddCtx(System);
			FNiagaraExt_EmitterTopology MeshTopo;
			UNiagaraExternalEditUtilities::AddEmitter(MeshEmitterTemplate, EMesh, MeshTopo, AddCtx);
			LogContextErrors(TEXT("AddEmitter.SlashArcMesh"), AddCtx);
		}

		AddUserVarColor(System, TEXT("User.WaveColor"), FLinearColor(0.55f, 1.55f, 2.85f, 1.0f));
		AddUserVarFloat(System, TEXT("User.WaveLifetime"), 0.45f);
		AddUserVarVec3(System, TEXT("User.WaveScale"), FVector3f(1.0f, 1.0f, 1.0f));

		const FName SEmUpd(TEXT("EmitterUpdateScript"));
		const FName SPaSpn(TEXT("ParticleSpawnScript"));
		const FName SPaUpd(TEXT("ParticleUpdateScript"));

		// Оба эмиттера работают в Local Space, чтобы полоска точно следовала за наклоном и траекторией ASaoCrossWaveActor.
		{
			FNiagaraExt_EmitterData EmData;
			EmData.PropertyValues = TEXT("{\"bLocalSpace\":true}");
			FNiagaraExternalEditContext EmCtx(System);
			UNiagaraExternalEditUtilities::SetEmitterData(FNiagaraExt_StackItemReference(System, EMesh), EmData, EmCtx);
			LogContextErrors(TEXT("EmitterData.SlashArcMesh"), EmCtx);

			FNiagaraExternalEditContext WindCtx(System);
			UNiagaraExternalEditUtilities::SetEmitterData(FNiagaraExt_StackItemReference(System, EWind), EmData, WindCtx);
			LogContextErrors(TEXT("EmitterData.Wind"), WindCtx);
		}

		// --- SlashArcMesh: ровно 1 серп на вспышку, строгая ориентация вдоль ASaoCrossWaveActor ---
		SetStackEnumBySuffix(MakeInputRef(System, EMesh, SEmUpd, TEXT("EmitterState"), { TEXT("Life Cycle Mode") }),
			TEXT("Self"), TEXT("Mesh.LifeCycleMode"));
		SetStackEnumBySuffix(MakeInputRef(System, EMesh, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Behavior") }),
			TEXT("Once"), TEXT("Mesh.LoopBehavior"));
		SetStackLocal(MakeInputRef(System, EMesh, SEmUpd, TEXT("SpawnBurst_Instantaneous"), { TEXT("Spawn Count") }),
			FNiagaraInt32{ 1 }, TEXT("Mesh.SpawnCount"));

		SetStackEnumBySuffix(MakeInputRef(System, EMesh, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Mode") }),
			TEXT("Direct Set"), TEXT("Mesh.LifetimeMode"));
		SetStackLinked(MakeInputRef(System, EMesh, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime") }),
			TEXT("User.WaveLifetime"), FNiagaraTypeDefinition::GetFloatDef(), TEXT("Mesh.Life"));

		SetStackEnumBySuffix(MakeInputRef(System, EMesh, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color Mode") }),
			TEXT("Direct Set"), TEXT("Mesh.ColorMode"));
		SetStackLinked(MakeInputRef(System, EMesh, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color") }),
			TEXT("User.WaveColor"), FNiagaraTypeDefinition::GetColorDef(), TEXT("Mesh.Color"));

		SetStackEnumBySuffix(MakeInputRef(System, EMesh, SPaSpn, TEXT("InitializeParticle"), { TEXT("Mesh Scale Mode") }),
			TEXT("Non-Uniform"), TEXT("Mesh.ScaleMode"));
		SetStackLinked(MakeInputRef(System, EMesh, SPaSpn, TEXT("InitializeParticle"), { TEXT("Mesh Scale") }),
			TEXT("User.WaveScale"), FNiagaraTypeDefinition::GetVec3Def(), TEXT("Mesh.Scale"));

		// Отключаем разлёт (AddVelocity), гравитацию, случайный поворот, вращение и затухание цвета шаблона,
		// чтобы закруглённая полоска летела ровно под углом реального диагонального взмаха без смещения вверх.
		{
			FNiagaraExternalEditContext ModCtx(System);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EMesh, SPaSpn, TEXT("AddVelocity")), false, ModCtx);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EMesh, SPaSpn, TEXT("InitialMeshOrientation")), false, ModCtx);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EMesh, SPaUpd, TEXT("GravityForce")), false, ModCtx);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EMesh, SPaUpd, TEXT("UpdateMeshOrientation")), false, ModCtx);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EMesh, SPaUpd, TEXT("Drag")), false, ModCtx);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EMesh, SPaUpd, TEXT("ScaleColor")), false, ModCtx);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EMesh, SPaUpd, TEXT("ScaleMeshSize")), false, ModCtx);
			LogContextErrors(TEXT("Mesh.Modules"), ModCtx);
		}

		// --- DirectionalBurst -> воздушный шлейф за серпом (-X назад от полёта) ---
		SetStackEnumBySuffix(MakeInputRef(System, EWind, SEmUpd, TEXT("EmitterState"), { TEXT("Life Cycle Mode") }),
			TEXT("Self"), TEXT("Wind.LifeCycleMode"));
		SetStackEnumBySuffix(MakeInputRef(System, EWind, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Behavior") }),
			TEXT("Once"), TEXT("Wind.LoopBehavior"));
		SetStackLocal(MakeInputRef(System, EWind, SEmUpd, TEXT("SpawnBurst_Instantaneous"), { TEXT("Spawn Count") }),
			FNiagaraInt32{ 24 }, TEXT("Wind.SpawnCount"));
		SetStackEnumBySuffix(MakeInputRef(System, EWind, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color Mode") }),
			TEXT("Direct Set"), TEXT("Wind.ColorMode"));
		SetStackLinked(MakeInputRef(System, EWind, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color") }),
			TEXT("User.WaveColor"), FNiagaraTypeDefinition::GetColorDef(), TEXT("Wind.Color"));
		SetStackLocal(MakeInputRef(System, EWind, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Min") }),
			FNiagaraFloat{ 0.20f }, TEXT("Wind.LifeMin"));
		SetStackLocal(MakeInputRef(System, EWind, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Max") }),
			FNiagaraFloat{ 0.38f }, TEXT("Wind.LifeMax"));
		SetStackLocalVec2(MakeInputRef(System, EWind, SPaSpn, TEXT("InitializeParticle"), { TEXT("Sprite Size Min") }),
			FVector2f(5.0f, 26.0f), TEXT("Wind.SpriteMin"));
		SetStackLocalVec2(MakeInputRef(System, EWind, SPaSpn, TEXT("InitializeParticle"), { TEXT("Sprite Size Max") }),
			FVector2f(9.0f, 50.0f), TEXT("Wind.SpriteMax"));

		SetStackEnumBySuffix(MakeInputRef(System, EWind, SPaSpn, TEXT("AddVelocityInCone"), { TEXT("Cone Axis Coordinate Space") }),
			TEXT("Local"), TEXT("Wind.CoordSpace"));
		SetStackLocalVec3(MakeInputRef(System, EWind, SPaSpn, TEXT("AddVelocityInCone"), { TEXT("Cone Axis") }),
			FVector3f(-1.0f, 0.0f, 0.0f), TEXT("Wind.ConeAxis"));
		SetStackLocal(MakeInputRef(System, EWind, SPaSpn, TEXT("AddVelocityInCone"), { TEXT("Cone Angle") }),
			FNiagaraFloat{ 55.0f }, TEXT("Wind.ConeAngle"));
		SetStackLocal(MakeInputRef(System, EWind, SPaSpn, TEXT("AddVelocityInCone"), { TEXT("Velocity Strength"), TEXT("Minimum") }),
			FNiagaraFloat{ 140.0f }, TEXT("Wind.VelMin"));
		SetStackLocal(MakeInputRef(System, EWind, SPaSpn, TEXT("AddVelocityInCone"), { TEXT("Velocity Strength"), TEXT("Maximum") }),
			FNiagaraFloat{ 360.0f }, TEXT("Wind.VelMax"));
		{
			FNiagaraExternalEditContext WindModCtx(System);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EWind, SPaUpd, TEXT("GravityForce")), false, WindModCtx);
			LogContextErrors(TEXT("Wind.Modules"), WindModCtx);
		}

		// Настраиваем bLocalSpace и рендереры напрямую через NIAGARA_API handles: MeshRenderer получает SM_SaoSlashArc + M_SaoSlashWave.
		for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			FVersionedNiagaraEmitterData* EmData = Handle.GetEmitterData();
			if (!EmData)
			{
				continue;
			}
			System->Modify();
			EmData->bLocalSpace = true;
			if (Handle.GetName() == EMesh)
			{
				for (UNiagaraRendererProperties* Rend : EmData->GetRenderers())
				{
					if (UNiagaraMeshRendererProperties* MeshProps = Cast<UNiagaraMeshRendererProperties>(Rend))
					{
						MeshProps->Modify();
						MeshProps->Meshes.Reset();
						FNiagaraMeshRendererMeshProperties& Entry = MeshProps->Meshes.AddDefaulted_GetRef();
						Entry.Mesh = CrescentMesh;
						Entry.Scale = FVector::OneVector;
						MeshProps->FacingMode = ENiagaraMeshFacingMode::Default;
						MeshProps->bOverrideMaterials = true;
						MeshProps->OverrideMaterials.Reset();
						FNiagaraMeshMaterialOverride& MatOvr = MeshProps->OverrideMaterials.AddDefaulted_GetRef();
						MatOvr.ExplicitMat = SlashMat;
						MeshProps->bCastShadows = false;
						MeshProps->PostEditChange();
					}
				}
			}
			else if (Handle.GetName() == EWind)
			{
				for (UNiagaraRendererProperties* Rend : EmData->GetRenderers())
				{
					if (UNiagaraSpriteRendererProperties* SpriteProps = Cast<UNiagaraSpriteRendererProperties>(Rend))
					{
						SpriteProps->Modify();
						SpriteProps->Alignment = ENiagaraSpriteAlignment::VelocityAligned;
						SpriteProps->Material = SlashMat;
						SpriteProps->PostEditChange();
					}
				}
			}
		}

		System->RequestCompile(false);
		System->WaitForCompilationComplete(true, true);

		FNiagaraExternalEditContext DiagCtx(System);
		FNiagaraExt_SystemCompileState CompileState;
		UNiagaraExternalEditUtilities::GetSystemCompileState(System, CompileState, DiagCtx);
		LogContextErrors(TEXT("GetSystemCompileState"), DiagCtx);
		UE_LOG(LogSaoSlashBake, Display, TEXT("Compile state: agg=%d errors=%d warnings=%d scripts=%d"),
			static_cast<int32>(CompileState.AggregateStatus), CompileState.bHasErrors ? 1 : 0,
			CompileState.bHasWarnings ? 1 : 0, CompileState.Scripts.Num());
		for (const FNiagaraExt_ScriptCompileInfo& Sc : CompileState.Scripts)
		{
			if (!Sc.ErrorSummary.IsEmpty())
			{
				UE_LOG(LogSaoSlashBake, Warning, TEXT("  Script [%s / %s] err=%s"),
					*Sc.EmitterName.ToString(), *Sc.ScriptName.ToString(), *Sc.ErrorSummary);
			}
		}

		if (!SaveAssetPackage(System))
		{
			return false;
		}

		UE_LOG(LogSaoSlashBake, Display, TEXT("Saved Niagara slash asset cleanly: %s"), GNiagaraPkgName);
		return true;
	}
} // namespace
} // namespace SaoSlashWaveBake

int32 USaoSlashWaveBakeCommandlet::Main(const FString& Params)
{
	using namespace SaoSlashWaveBake;

	FModuleManager::Get().LoadModuleChecked(TEXT("NiagaraEditor"));

	const bool bDumpOnly = FParse::Param(*Params, TEXT("DumpOnly"));
	const bool bReset = FParse::Param(*Params, TEXT("Reset"));

	if (bDumpOnly)
	{
		UNiagaraSystem* TemplateSys = LoadObject<UNiagaraSystem>(nullptr, GTemplateSysDirectional);
		DumpSystem(TemplateSys, TEXT("TEMPLATE DirectionalBurst"));

		UNiagaraEmitter* MeshTemplate = LoadObject<UNiagaraEmitter>(nullptr, GTemplateEmUpwardMesh);
		if (TemplateSys && MeshTemplate)
		{
			FNiagaraExternalEditContext Ctx;
			UNiagaraSystem* Probe = UNiagaraExternalEditUtilities::CreateNiagaraSystem(TEXT("ProbeTmp"), TEXT("/Temp"), nullptr, Ctx);
			if (Probe)
			{
				FNiagaraExt_EmitterTopology Topo;
				FNiagaraExternalEditContext EmCtx(Probe);
				UNiagaraExternalEditUtilities::AddEmitter(MeshTemplate, FName(TEXT("UpwardMeshBurst")), Topo, EmCtx);
				DumpSystem(Probe, TEXT("TEMPLATE UpwardMeshBurst"));
			}
		}
		return 0;
	}

	UMaterial* SlashMat = BakeSlashMaterial(bReset);
	if (!SlashMat)
	{
		UE_LOG(LogSaoSlashBake, Error, TEXT("Failed to bake %s"), GMaterialPkgName);
		return 1;
	}

	UStaticMesh* CrescentMesh = BakeCrescentMesh(SlashMat, bReset);
	if (!CrescentMesh)
	{
		UE_LOG(LogSaoSlashBake, Error, TEXT("Failed to bake %s"), GMeshPkgName);
		return 2;
	}

	if (!BakeNiagaraSlashSystem(CrescentMesh, SlashMat, bReset))
	{
		UE_LOG(LogSaoSlashBake, Error, TEXT("Failed to bake %s"), GNiagaraPkgName);
		return 3;
	}

	return 0;
}
#else
int32 USaoSlashWaveBakeCommandlet::Main(const FString&)
{
	return 0;
}
#endif
