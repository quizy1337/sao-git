// Copyright Epic Games, Inc. All Rights Reserved.

#include "Perf/SaoDeathVfxBakeCommandlet.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StaticMesh.h"
#include "HAL/FileManager.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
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
#include "NiagaraScript.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoDeathVfxBake, Log, All);

// Named namespace outside the anonymous one: identical helper names in several
// commandlets otherwise collide in one unity TU (C2084/C2373/C2995).
namespace SaoDeathVfxBake
{
namespace
{
	const TCHAR* const GEffectsFolder = TEXT("/Game/SaoAssets/Effects/VFX");

	const TCHAR* const GMatGlitchPkg = TEXT("/Game/SaoAssets/Effects/Materials/M_SaoGlitchSlice");
	const TCHAR* const GMatShardPkg = TEXT("/Game/SaoAssets/Effects/Materials/M_SaoDeathShard");
	const TCHAR* const GMatSparkPkg = TEXT("/Game/SaoAssets/Effects/Materials/M_SaoDeathSpark");

	const TCHAR* const GMeshGlitchPkg = TEXT("/Game/SaoAssets/Effects/Meshes/SM_SaoGlitchSlice");
	const TCHAR* const GMeshShardPkg = TEXT("/Game/SaoAssets/Effects/Meshes/SM_SaoDeathShard");

	const TCHAR* const GNiagaraGlitchName = TEXT("NS_SaoDeathGlitch");
	const TCHAR* const GNiagaraGlitchPkg = TEXT("/Game/SaoAssets/Effects/VFX/NS_SaoDeathGlitch");
	const TCHAR* const GNiagaraGlitchObj = TEXT("/Game/SaoAssets/Effects/VFX/NS_SaoDeathGlitch.NS_SaoDeathGlitch");

	const TCHAR* const GNiagaraShardsName = TEXT("NS_SaoDeathShards");
	const TCHAR* const GNiagaraShardsPkg = TEXT("/Game/SaoAssets/Effects/VFX/NS_SaoDeathShards");
	const TCHAR* const GNiagaraShardsObj = TEXT("/Game/SaoAssets/Effects/VFX/NS_SaoDeathShards.NS_SaoDeathShards");

	const TCHAR* const GTemplateSysDirectional = TEXT("/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst.DirectionalBurst");
	const TCHAR* const GTemplateEmUpwardMesh = TEXT("/Niagara/DefaultAssets/Templates/Emitters/UpwardMeshBurst.UpwardMeshBurst");
	const TCHAR* const GTemplateEmOmniBurst = TEXT("/Niagara/DefaultAssets/Templates/Emitters/OmnidirectionalBurst.OmnidirectionalBurst");

	const TCHAR* const GModSpawnRate = TEXT("/Niagara/Modules/Emitter/SpawnRate.SpawnRate");
	const TCHAR* const GModBoxLocation = TEXT("/Niagara/Modules/Spawn/Location/BoxLocation.BoxLocation");
	const TCHAR* const GModAddVelFromPoint = TEXT("/Niagara/Modules/Spawn/Velocity/AddVelocityFromPoint.AddVelocityFromPoint");
	const TCHAR* const GModCurlNoiseForce = TEXT("/Niagara/Modules/Update/Forces/V2/CurlNoiseForce.CurlNoiseForce");

	const TCHAR* const GDynRandVec = TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeVector.RandomRangeVector");
	const TCHAR* const GDynRandColor = TEXT("/Niagara/DynamicInputs/UniformRange/V2/UniformRangedLinearColor.UniformRangedLinearColor");
	const TCHAR* const GDynRandFloat = TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat");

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
			UE_LOG(LogSaoDeathVfxBake, Error, TEXT("Failed to save package %s"), *FileName);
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
			UE_LOG(LogSaoDeathVfxBake, Warning, TEXT("[%s] %s"), StepName, *Err.ToString());
		}
	}

	FString DescribeInputValue(const FNiagaraExt_StackInputValue& Val)
	{
		if (const FNiagaraFloat* F = Val.GetPtr<FNiagaraFloat>())
		{
			return FString::Printf(TEXT("Float=%.3f"), F->Value);
		}
		if (const FNiagaraInt32* I = Val.GetPtr<FNiagaraInt32>())
		{
			return FString::Printf(TEXT("Int=%d"), I->Value);
		}
		if (const FNiagaraBool* B = Val.GetPtr<FNiagaraBool>())
		{
			return B->GetValue() ? TEXT("Bool=true") : TEXT("Bool=false");
		}
		if (Val.GetScriptStruct() == FNiagaraTypeDefinition::GetVec3Def().GetScriptStruct())
		{
			const FVector3f* V = reinterpret_cast<const FVector3f*>(Val.GetMemory());
			return V ? FString::Printf(TEXT("Vec3=(%.3f,%.3f,%.3f)"), V->X, V->Y, V->Z) : TEXT("Vec3");
		}
		if (Val.GetScriptStruct() == FNiagaraTypeDefinition::GetVec2Def().GetScriptStruct())
		{
			const FVector2f* V = reinterpret_cast<const FVector2f*>(Val.GetMemory());
			return V ? FString::Printf(TEXT("Vec2=(%.3f,%.3f)"), V->X, V->Y) : TEXT("Vec2");
		}
		if (Val.GetScriptStruct() == FNiagaraTypeDefinition::GetColorDef().GetScriptStruct())
		{
			const FLinearColor* C = reinterpret_cast<const FLinearColor*>(Val.GetMemory());
			return C ? FString::Printf(TEXT("Color=(%.2f,%.2f,%.2f,%.2f)"), C->R, C->G, C->B, C->A) : TEXT("Color");
		}
		if (const FNiagaraExt_StackInputData_Enum* E = Val.GetPtr<FNiagaraExt_StackInputData_Enum>())
		{
			return FString::Printf(TEXT("Enum=%s('%s')"), *E->EnumName.ToString(), *E->DisplayName.ToString());
		}
		if (const FNiagaraExt_StackInputData_Linked* L = Val.GetPtr<FNiagaraExt_StackInputData_Linked>())
		{
			return FString::Printf(TEXT("Linked=%s"), *L->LinkedVariable.Name.ToString());
		}
		if (const FNiagaraExt_StackInputData_DynamicInput* D = Val.GetPtr<FNiagaraExt_StackInputData_DynamicInput>())
		{
			return FString::Printf(TEXT("Dyn=%s"), *GetNameSafe(D->DynamicInputAsset));
		}
		if (const FNiagaraExt_StackInputData_HlslExpression* H = Val.GetPtr<FNiagaraExt_StackInputData_HlslExpression>())
		{
			return FString::Printf(TEXT("HLSL=%s"), *H->HlslExpression);
		}
		return TEXT("Other");
	}

	void DumpDynamicChain(const FNiagaraExt_StackItemReference& InputRef, const FString& Prefix)
	{
		FNiagaraExternalEditContext Ctx(InputRef);
		FNiagaraExt_DynamicInputChainRef ChainRef;
		UNiagaraExternalEditUtilities::GetDynamicInputChain(InputRef, ChainRef, Ctx);
		if (!Ctx.Errors.IsEmpty())
		{
			return;
		}
		const FNiagaraExt_DynamicInputChain& Chain = ChainRef.Get();
		for (const FNiagaraExt_DynamicInputChainRef& ChildRef : Chain.Inputs)
		{
			const FNiagaraExt_DynamicInputChain& Child = ChildRef.Get();
			UE_LOG(LogSaoDeathVfxBake, Display, TEXT("%s-> '%s' (%s)"),
				*Prefix, *Child.Name.ToString(), *DescribeInputValue(Child.Value));
			if (Child.Value.GetPtr<FNiagaraExt_StackInputData_DynamicInput>())
			{
				FNiagaraExt_StackItemReference ChildItem = InputRef;
				ChildItem.InputNameStack.Add(Child.Name);
				DumpDynamicChain(ChildItem, Prefix + TEXT("  "));
			}
		}
	}

	void DumpScriptStack(UNiagaraSystem* System, FName EmitterName, const FNiagaraExt_ScriptStackTopology& Stack)
	{
		if (Stack.Modules.IsEmpty())
		{
			return;
		}
		UE_LOG(LogSaoDeathVfxBake, Display, TEXT("  [%s / %s] modules=%d"),
			*EmitterName.ToString(), *Stack.ScriptName.ToString(), Stack.Modules.Num());
		for (const FNiagaraExt_ModuleTopology& Mod : Stack.Modules)
		{
			UE_LOG(LogSaoDeathVfxBake, Display, TEXT("    Module '%s' enabled=%d"), *Mod.ModuleName.ToString(), Mod.Enabled ? 1 : 0);
			if (!Mod.Enabled)
			{
				continue;
			}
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
				UE_LOG(LogSaoDeathVfxBake, Display, TEXT("      Input '%s' -> %s"),
					*Inp.Name.ToString(), *DescribeInputValue(Val));
				if (Inp.bIsDynamic)
				{
					DumpDynamicChain(Ref, TEXT("        "));
				}
			}
		}
	}

	void DumpSystem(UNiagaraSystem* Sys, const TCHAR* Label)
	{
		if (!Sys)
		{
			return;
		}
		UE_LOG(LogSaoDeathVfxBake, Display, TEXT("====== DUMP %s ======"), Label);
		FNiagaraExternalEditContext Ctx(Sys);
		FNiagaraExt_UserVariables UVars;
		UNiagaraExternalEditUtilities::GetUserVariables(Sys, UVars, Ctx);
		for (const FNiagaraExt_UserVariable& V : UVars.UserVariables)
		{
			UE_LOG(LogSaoDeathVfxBake, Display, TEXT("  UserVar '%s' (%s)"), *V.Name.ToString(), *V.Type.GetName());
		}
		FNiagaraExt_SystemSummary Summary;
		UNiagaraExternalEditUtilities::GetSystemSummary(Sys, Summary, Ctx);
		for (const FNiagaraExt_EmitterSummary& Em : Summary.Emitters)
		{
			FNiagaraExt_StackItemReference EmRef(Sys, Em.EmitterName);
			FNiagaraExternalEditContext EmCtx(Sys);
			FNiagaraExt_EmitterData EmData;
			UNiagaraExternalEditUtilities::GetEmitterData(EmRef, EmData, EmCtx);
			UE_LOG(LogSaoDeathVfxBake, Display, TEXT("  Emitter '%s' Props=%s"), *Em.EmitterName.ToString(), *EmData.PropertyValues);

			FNiagaraExt_StackItemReference RendRef(Sys, Em.EmitterName);
			RendRef.RendererIndex = 0;
			FNiagaraExt_RendererData RData;
			UNiagaraExternalEditUtilities::GetRendererData(RendRef, RData, EmCtx);
			UE_LOG(LogSaoDeathVfxBake, Display, TEXT("  Renderer[0] Props=%s"), *RData.PropertyValues);

			FNiagaraExt_EmitterTopology Topo;
			UNiagaraExternalEditUtilities::GetEmitterTopology(EmRef, Topo, EmCtx);
			DumpScriptStack(Sys, Em.EmitterName, Topo.EmitterSpawnScript);
			DumpScriptStack(Sys, Em.EmitterName, Topo.EmitterUpdateScript);
			DumpScriptStack(Sys, Em.EmitterName, Topo.ParticleSpawnScript);
			DumpScriptStack(Sys, Em.EmitterName, Topo.ParticleUpdateScript);
		}
	}

	void AddUserVarInt(UNiagaraSystem* System, FName Name, int32 DefaultVal)
	{
		FNiagaraExt_UserVariable Var;
		Var.Name = Name;
		Var.Type = FNiagaraTypeDefinition::GetIntDef();
		Var.DefaultValue.InitializeAs<FNiagaraInt32>(FNiagaraInt32{ DefaultVal });
		FNiagaraExternalEditContext Ctx(System);
		UNiagaraExternalEditUtilities::AddUserVariable(System, Var, Ctx);
		LogContextErrors(TEXT("AddUserVarInt"), Ctx);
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

	void SetStackDynamicInput(const FNiagaraExt_StackItemReference& Ref, const TCHAR* DynScriptPath, const TCHAR* Tag)
	{
		UNiagaraScript* DynScript = LoadObject<UNiagaraScript>(nullptr, DynScriptPath);
		if (!DynScript)
		{
			UE_LOG(LogSaoDeathVfxBake, Warning, TEXT("[%s] DynamicInput not found: %s"), Tag, DynScriptPath);
			return;
		}
		FNiagaraExt_StackInputValue Val;
		FNiagaraExt_StackInputData_DynamicInput& Dyn = Val.InitializeAs<FNiagaraExt_StackInputData_DynamicInput>();
		Dyn.DynamicInputAsset = DynScript;
		FNiagaraExternalEditContext Ctx(Ref);
		UNiagaraExternalEditUtilities::SetStackInputData(Ref, Val, Ctx);
		LogContextErrors(Tag, Ctx);
	}

	void SetStackHlsl(const FNiagaraExt_StackItemReference& Ref, const FString& Expr, const TCHAR* Tag)
	{
		FNiagaraExt_StackInputValue Val;
		FNiagaraExt_StackInputData_HlslExpression& Hlsl = Val.InitializeAs<FNiagaraExt_StackInputData_HlslExpression>();
		Hlsl.HlslExpression = Expr;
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
			UE_LOG(LogSaoDeathVfxBake, Warning, TEXT("[%s] input is not an enum"), Tag);
			return;
		}
		for (int32 i = 0; i < CurEnum->Enum->NumEnums() - 1; ++i)
		{
			const FName EnumName = CurEnum->Enum->GetNameByIndex(i);
			const FText DisplayText = CurEnum->Enum->GetDisplayNameTextByIndex(i);
			const FString DisplayStr = DisplayText.ToString();
			if (EnumName.ToString().EndsWith(ValueSuffix)
				|| DisplayStr.Equals(ValueSuffix, ESearchCase::IgnoreCase))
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
		FString AllEntries;
		for (int32 i = 0; i < CurEnum->Enum->NumEnums() - 1; ++i)
		{
			AllEntries += FString::Printf(TEXT("%s('%s') "),
				*CurEnum->Enum->GetNameByIndex(i).ToString(),
				*CurEnum->Enum->GetDisplayNameTextByIndex(i).ToString());
		}
		UE_LOG(LogSaoDeathVfxBake, Warning, TEXT("[%s] enum '%s' not found on %s; available: %s"),
			Tag, *ValueSuffix, *CurEnum->Enum->GetName(), *AllEntries);
	}

	void AddModuleAt(UNiagaraSystem* System, FName Emitter, FName Script, FName InsertAfterModule,
		const TCHAR* ModuleAssetPath, const TCHAR* Tag)
	{
		UNiagaraScript* ModScript = LoadObject<UNiagaraScript>(nullptr, ModuleAssetPath);
		if (!ModScript)
		{
			UE_LOG(LogSaoDeathVfxBake, Warning, TEXT("[%s] Module asset missing: %s"), Tag, ModuleAssetPath);
			return;
		}
		FNiagaraExt_ModuleTopology ModTopo;
		FNiagaraExternalEditContext Ctx(System);
		UNiagaraExternalEditUtilities::AddModule(
			FNiagaraExt_StackItemReference(System, Emitter, Script, InsertAfterModule),
			ModScript, ModTopo, Ctx);
		LogContextErrors(Tag, Ctx);
	}

	UMaterial* CreateFreshMaterial(const TCHAR* PackageName, const TCHAR* AssetName, bool bReset)
	{
		if (bReset)
		{
			DeletePackageIfExists(PackageName);
		}
		UPackage* Pkg = CreatePackage(PackageName);
		if (!Pkg)
		{
			return nullptr;
		}
		Pkg->FullyLoad();
		UMaterial* Mat = FindObject<UMaterial>(Pkg, AssetName);
		if (!Mat)
		{
			Mat = NewObject<UMaterial>(Pkg, FName(AssetName), RF_Public | RF_Standalone);
		}
		if (!Mat)
		{
			return nullptr;
		}
		Mat->PreEditChange(nullptr);
		UMaterialEditingLibrary::DeleteAllMaterialExpressions(Mat);
		return Mat;
	}

	void ConnectPin(UMaterialExpression* From, const TCHAR* FromOut, UMaterialExpression* To, const TCHAR* ToIn, const TCHAR* Tag)
	{
		if (!UMaterialEditingLibrary::ConnectMaterialExpressions(From, FromOut, To, ToIn))
		{
			UE_LOG(LogSaoDeathVfxBake, Error, TEXT("[MatPin %s] ConnectMaterialExpressions failed (%s -> %s)"), Tag, FromOut, ToIn);
		}
	}

	/**
	 * Материал горизонтальных глитч-срезов (Unlit, Additive, TwoSided):
	 * чёткий цифровой срез с профилем 1 - ((2*V - 1)^2)^2 (без pow) и цветом из Particles.Color.
	 */
	UMaterial* BakeGlitchSliceMaterial(bool bReset)
	{
		UMaterial* Mat = CreateFreshMaterial(GMatGlitchPkg, TEXT("M_SaoGlitchSlice"), bReset);
		if (!Mat)
		{
			return nullptr;
		}

		Mat->BlendMode = BLEND_Additive;
		Mat->SetShadingModel(MSM_Unlit);
		Mat->TwoSided = true;
		UMaterialEditingLibrary::SetBaseMaterialUsage(Mat, EMaterialUsage::MATUSAGE_NiagaraMeshParticles, true);
		UMaterialEditingLibrary::SetBaseMaterialUsage(Mat, EMaterialUsage::MATUSAGE_NiagaraSprites, true);

		auto* TexCoord = Cast<UMaterialExpressionTextureCoordinate>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionTextureCoordinate::StaticClass(), -800, 120));
		auto* MaskV = Cast<UMaterialExpressionComponentMask>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionComponentMask::StaticClass(), -620, 120));
		MaskV->R = 0; MaskV->G = 1; MaskV->B = 0; MaskV->A = 0;

		// Профиль по V через квадраты (без pow): 1 - ((2*V - 1)^2)^2.
		auto* SubHalf = Cast<UMaterialExpressionSubtract>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionSubtract::StaticClass(), -440, 120));
		SubHalf->ConstB = 0.5f;
		auto* Mul2 = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -280, 120));
		auto* Const2 = Cast<UMaterialExpressionConstant>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionConstant::StaticClass(), -440, 220));
		Const2->R = 2.0f;
		auto* Sq1 = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -140, 120));
		auto* Sq2 = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 0, 120));
		auto* BarProfile = Cast<UMaterialExpressionOneMinus>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionOneMinus::StaticClass(), 150, 120));

		auto* ParticleColor = Cast<UMaterialExpressionParticleColor>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionParticleColor::StaticClass(), -260, -260));
		auto* VertexColor = Cast<UMaterialExpressionVertexColor>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionVertexColor::StaticClass(), -260, -400));
		auto* ColorMul = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -40, -300));
		auto* IntensityParam = Cast<UMaterialExpressionScalarParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionScalarParameter::StaticClass(), -40, -140));
		IntensityParam->ParameterName = FName(TEXT("GlitchIntensity"));
		IntensityParam->DefaultValue = 4.2f;

		auto* EmissiveMul = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 160, -200));
		auto* FinalEmissive = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 340, -80));
		auto* OpacityMulPV = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 160, 240));
		auto* OpacityRaw = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 340, 140));
		auto* FinalOpacity = Cast<UMaterialExpressionClamp>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionClamp::StaticClass(), 500, 140));

		ConnectPin(TexCoord, TEXT(""), MaskV, TEXT(""), TEXT("Glitch.MaskV"));
		ConnectPin(MaskV, TEXT(""), SubHalf, TEXT("A"), TEXT("Glitch.SubHalf"));
		ConnectPin(SubHalf, TEXT(""), Mul2, TEXT("A"), TEXT("Glitch.Mul2A"));
		ConnectPin(Const2, TEXT(""), Mul2, TEXT("B"), TEXT("Glitch.Mul2B"));
		ConnectPin(Mul2, TEXT(""), Sq1, TEXT("A"), TEXT("Glitch.Sq1A"));
		ConnectPin(Mul2, TEXT(""), Sq1, TEXT("B"), TEXT("Glitch.Sq1B"));
		ConnectPin(Sq1, TEXT(""), Sq2, TEXT("A"), TEXT("Glitch.Sq2A"));
		ConnectPin(Sq1, TEXT(""), Sq2, TEXT("B"), TEXT("Glitch.Sq2B"));
		ConnectPin(Sq2, TEXT(""), BarProfile, TEXT(""), TEXT("Glitch.BarProfile"));

		ConnectPin(ParticleColor, TEXT(""), ColorMul, TEXT("A"), TEXT("Glitch.ColorA"));
		ConnectPin(VertexColor, TEXT(""), ColorMul, TEXT("B"), TEXT("Glitch.ColorB"));
		ConnectPin(ColorMul, TEXT(""), EmissiveMul, TEXT("A"), TEXT("Glitch.EmissiveRGB"));
		ConnectPin(IntensityParam, TEXT(""), EmissiveMul, TEXT("B"), TEXT("Glitch.EmissiveInt"));
		ConnectPin(EmissiveMul, TEXT(""), FinalEmissive, TEXT("A"), TEXT("Glitch.FinalEmissiveA"));
		ConnectPin(BarProfile, TEXT(""), FinalEmissive, TEXT("B"), TEXT("Glitch.FinalEmissiveB"));

		ConnectPin(ParticleColor, TEXT("A"), OpacityMulPV, TEXT("A"), TEXT("Glitch.OpA"));
		ConnectPin(VertexColor, TEXT("A"), OpacityMulPV, TEXT("B"), TEXT("Glitch.OpB"));
		ConnectPin(OpacityMulPV, TEXT(""), OpacityRaw, TEXT("A"), TEXT("Glitch.OpRawA"));
		ConnectPin(BarProfile, TEXT(""), OpacityRaw, TEXT("B"), TEXT("Glitch.OpRawB"));
		ConnectPin(OpacityRaw, TEXT(""), FinalOpacity, TEXT(""), TEXT("Glitch.ClampOpacity"));

		UMaterialEditingLibrary::ConnectMaterialProperty(FinalEmissive, TEXT(""), MP_EmissiveColor);
		UMaterialEditingLibrary::ConnectMaterialProperty(FinalOpacity, TEXT(""), MP_Opacity);

		Mat->PostEditChange();
		UMaterialEditingLibrary::RecompileMaterial(Mat);
		return SaveAssetPackage(Mat) ? Mat : nullptr;
	}

	/**
	 * Материал кристальных осколков SAO (Unlit, Additive, TwoSided):
	 * гранёный светящийся кристалл с VertexColor гранями и цветом из Particles.Color.
	 */
	UMaterial* BakeDeathShardMaterial(bool bReset)
	{
		UMaterial* Mat = CreateFreshMaterial(GMatShardPkg, TEXT("M_SaoDeathShard"), bReset);
		if (!Mat)
		{
			return nullptr;
		}

		Mat->BlendMode = BLEND_Additive;
		Mat->SetShadingModel(MSM_Unlit);
		Mat->TwoSided = true;
		UMaterialEditingLibrary::SetBaseMaterialUsage(Mat, EMaterialUsage::MATUSAGE_NiagaraMeshParticles, true);
		UMaterialEditingLibrary::SetBaseMaterialUsage(Mat, EMaterialUsage::MATUSAGE_NiagaraSprites, true);

		auto* ParticleColor = Cast<UMaterialExpressionParticleColor>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionParticleColor::StaticClass(), -420, -220));
		auto* VertexColor = Cast<UMaterialExpressionVertexColor>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionVertexColor::StaticClass(), -420, -380));
		auto* ColorMul = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -200, -280));
		auto* IntensityParam = Cast<UMaterialExpressionScalarParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionScalarParameter::StaticClass(), -200, -100));
		IntensityParam->ParameterName = FName(TEXT("ShardIntensity"));
		IntensityParam->DefaultValue = 4.8f;

		auto* FinalEmissive = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 80, -200));

		auto* OpacityMul = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -140, 120));
		auto* FinalOpacity = Cast<UMaterialExpressionClamp>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionClamp::StaticClass(), 80, 120));

		ConnectPin(ParticleColor, TEXT(""), ColorMul, TEXT("A"), TEXT("Shard.ColorA"));
		ConnectPin(VertexColor, TEXT(""), ColorMul, TEXT("B"), TEXT("Shard.ColorB"));
		ConnectPin(ColorMul, TEXT(""), FinalEmissive, TEXT("A"), TEXT("Shard.EmissiveA"));
		ConnectPin(IntensityParam, TEXT(""), FinalEmissive, TEXT("B"), TEXT("Shard.EmissiveB"));

		ConnectPin(ParticleColor, TEXT("A"), OpacityMul, TEXT("A"), TEXT("Shard.OpA"));
		ConnectPin(VertexColor, TEXT("A"), OpacityMul, TEXT("B"), TEXT("Shard.OpB"));
		ConnectPin(OpacityMul, TEXT(""), FinalOpacity, TEXT(""), TEXT("Shard.ClampOpacity"));

		UMaterialEditingLibrary::ConnectMaterialProperty(FinalEmissive, TEXT(""), MP_EmissiveColor);
		UMaterialEditingLibrary::ConnectMaterialProperty(FinalOpacity, TEXT(""), MP_Opacity);

		Mat->PostEditChange();
		UMaterialEditingLibrary::RecompileMaterial(Mat);
		return SaveAssetPackage(Mat) ? Mat : nullptr;
	}

	/**
	 * Материал острых цифровых ромб-искр (Unlit, Additive, Sprites):
	 * mask = clamp(1 - (|2U - 1| + |2V - 1|), 0, 1)^1.65 — резкий кристальный пиксель без размытого пятна.
	 */
	UMaterial* BakeDeathSparkMaterial(bool bReset)
	{
		UMaterial* Mat = CreateFreshMaterial(GMatSparkPkg, TEXT("M_SaoDeathSpark"), bReset);
		if (!Mat)
		{
			return nullptr;
		}

		Mat->BlendMode = BLEND_Additive;
		Mat->SetShadingModel(MSM_Unlit);
		Mat->TwoSided = true;
		UMaterialEditingLibrary::SetBaseMaterialUsage(Mat, EMaterialUsage::MATUSAGE_NiagaraSprites, true);

		auto* TexCoord = Cast<UMaterialExpressionTextureCoordinate>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionTextureCoordinate::StaticClass(), -920, 80));
		auto* SubHalf = Cast<UMaterialExpressionSubtract>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionSubtract::StaticClass(), -740, 80));
		SubHalf->ConstB = 0.5f;
		auto* Const2 = Cast<UMaterialExpressionConstant>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionConstant::StaticClass(), -740, 200));
		Const2->R = 2.0f;
		auto* Mul2 = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -580, 80));
		auto* AbsUV = Cast<UMaterialExpressionAbs>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionAbs::StaticClass(), -430, 80));

		auto* MaskU = Cast<UMaterialExpressionComponentMask>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionComponentMask::StaticClass(), -270, 0));
		MaskU->R = 1; MaskU->G = 0; MaskU->B = 0; MaskU->A = 0;
		auto* MaskV = Cast<UMaterialExpressionComponentMask>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionComponentMask::StaticClass(), -270, 140));
		MaskV->R = 0; MaskV->G = 1; MaskV->B = 0; MaskV->A = 0;

		auto* SumDist = Cast<UMaterialExpressionAdd>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionAdd::StaticClass(), -100, 70));
		auto* InvDist = Cast<UMaterialExpressionOneMinus>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionOneMinus::StaticClass(), 50, 70));
		auto* ClampMask = Cast<UMaterialExpressionClamp>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionClamp::StaticClass(), 200, 70));
		auto* PowDiamond = Cast<UMaterialExpressionPower>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionPower::StaticClass(), 350, 70));
		PowDiamond->ConstExponent = 1.65f;

		auto* ParticleColor = Cast<UMaterialExpressionParticleColor>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionParticleColor::StaticClass(), 0, -240));
		auto* IntensityParam = Cast<UMaterialExpressionScalarParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionScalarParameter::StaticClass(), 0, -100));
		IntensityParam->ParameterName = FName(TEXT("SparkIntensity"));
		IntensityParam->DefaultValue = 3.8f;

		auto* ColorIntensity = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 220, -180));
		auto* FinalEmissive = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 520, -100));
		auto* FinalOpacity = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 520, 120));

		ConnectPin(TexCoord, TEXT(""), SubHalf, TEXT("A"), TEXT("Spark.SubHalf"));
		ConnectPin(SubHalf, TEXT(""), Mul2, TEXT("A"), TEXT("Spark.Mul2A"));
		ConnectPin(Const2, TEXT(""), Mul2, TEXT("B"), TEXT("Spark.Mul2B"));
		ConnectPin(Mul2, TEXT(""), AbsUV, TEXT(""), TEXT("Spark.AbsUV"));
		ConnectPin(AbsUV, TEXT(""), MaskU, TEXT(""), TEXT("Spark.MaskU"));
		ConnectPin(AbsUV, TEXT(""), MaskV, TEXT(""), TEXT("Spark.MaskV"));
		ConnectPin(MaskU, TEXT(""), SumDist, TEXT("A"), TEXT("Spark.SumA"));
		ConnectPin(MaskV, TEXT(""), SumDist, TEXT("B"), TEXT("Spark.SumB"));
		ConnectPin(SumDist, TEXT(""), InvDist, TEXT(""), TEXT("Spark.InvDist"));
		ConnectPin(InvDist, TEXT(""), ClampMask, TEXT(""), TEXT("Spark.ClampMask"));
		ConnectPin(ClampMask, TEXT(""), PowDiamond, TEXT("Base"), TEXT("Spark.PowDiamond"));

		ConnectPin(ParticleColor, TEXT("RGB"), ColorIntensity, TEXT("A"), TEXT("Spark.ColA"));
		ConnectPin(IntensityParam, TEXT(""), ColorIntensity, TEXT("B"), TEXT("Spark.ColB"));
		ConnectPin(ColorIntensity, TEXT(""), FinalEmissive, TEXT("A"), TEXT("Spark.EmA"));
		ConnectPin(PowDiamond, TEXT(""), FinalEmissive, TEXT("B"), TEXT("Spark.EmB"));

		ConnectPin(ParticleColor, TEXT("A"), FinalOpacity, TEXT("A"), TEXT("Spark.OpA"));
		ConnectPin(PowDiamond, TEXT(""), FinalOpacity, TEXT("B"), TEXT("Spark.OpB"));

		UMaterialEditingLibrary::ConnectMaterialProperty(FinalEmissive, TEXT(""), MP_EmissiveColor);
		UMaterialEditingLibrary::ConnectMaterialProperty(FinalOpacity, TEXT(""), MP_Opacity);

		Mat->PostEditChange();
		UMaterialEditingLibrary::RecompileMaterial(Mat);
		return SaveAssetPackage(Mat) ? Mat : nullptr;
	}

	/** Плоский прямоугольник 100x100 см в XZ ([-50..+50]) для горизонтальных глитч-полос. */
	UStaticMesh* BakeGlitchSliceMesh(UMaterialInterface* Mat, bool bReset)
	{
		if (bReset)
		{
			DeletePackageIfExists(GMeshGlitchPkg);
		}
		UPackage* Pkg = CreatePackage(GMeshGlitchPkg);
		if (!Pkg)
		{
			return nullptr;
		}
		Pkg->FullyLoad();

		UStaticMesh* Mesh = FindObject<UStaticMesh>(Pkg, TEXT("SM_SaoGlitchSlice"));
		if (!Mesh)
		{
			Mesh = NewObject<UStaticMesh>(Pkg, FName(TEXT("SM_SaoGlitchSlice")), RF_Public | RF_Standalone);
		}
		if (!Mesh)
		{
			return nullptr;
		}

		FMeshDescription MeshDesc;
		FStaticMeshAttributes Attr(MeshDesc);
		Attr.Register();

		const FPolygonGroupID PolyGroup = MeshDesc.CreatePolygonGroup();
		const FName MatSlotName(TEXT("GlitchSlice"));
		Attr.GetPolygonGroupMaterialSlotNames()[PolyGroup] = MatSlotName;

		TVertexAttributesRef<FVector3f> Positions = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attr.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		TVertexInstanceAttributesRef<FVector4f> Colors = Attr.GetVertexInstanceColors();
		UVs.SetNumChannels(1);

		const FVector3f P[4] = {
			FVector3f(-50.0f, 0.0f, -50.0f),
			FVector3f( 50.0f, 0.0f, -50.0f),
			FVector3f( 50.0f, 0.0f,  50.0f),
			FVector3f(-50.0f, 0.0f,  50.0f)
		};
		const FVector2f UV[4] = {
			FVector2f(0.0f, 0.0f),
			FVector2f(1.0f, 0.0f),
			FVector2f(1.0f, 1.0f),
			FVector2f(0.0f, 1.0f)
		};

		FVertexID VertIDs[4];
		FVertexInstanceID InstFront[4];
		for (int32 i = 0; i < 4; ++i)
		{
			VertIDs[i] = MeshDesc.CreateVertex();
			Positions[VertIDs[i]] = P[i];

			InstFront[i] = MeshDesc.CreateVertexInstance(VertIDs[i]);
			Normals[InstFront[i]] = FVector3f(0.0f, 1.0f, 0.0f);
			UVs.Set(InstFront[i], 0, UV[i]);
			Colors[InstFront[i]] = FVector4f(1.0f, 1.0f, 1.0f, 1.0f);
		}
		MeshDesc.CreateTriangle(PolyGroup, { InstFront[0], InstFront[1], InstFront[2] });
		MeshDesc.CreateTriangle(PolyGroup, { InstFront[0], InstFront[2], InstFront[3] });

		Mesh->InitResources();
		Mesh->SetLightingGuid(FGuid::NewGuid());
		Mesh->GetStaticMaterials().Reset();
		Mesh->GetStaticMaterials().Add(FStaticMaterial(Mat, MatSlotName, MatSlotName));
		Mesh->SetNumSourceModels(1);

		UStaticMesh::FBuildMeshDescriptionsParams BuildParams;
		BuildParams.bCommitMeshDescription = true;
		BuildParams.bMarkPackageDirty = true;
		BuildParams.bFastBuild = false;
		Mesh->BuildFromMeshDescriptions({ &MeshDesc }, BuildParams);

		return SaveAssetPackage(Mesh) ? Mesh : nullptr;
	}

	/** Асимметричный гранёный кристалл-осколок (~10 см по длинной оси Z, 8 плоских граней с чёткими рёбрами). */
	UStaticMesh* BakeDeathShardMesh(UMaterialInterface* Mat, bool bReset)
	{
		if (bReset)
		{
			DeletePackageIfExists(GMeshShardPkg);
		}
		UPackage* Pkg = CreatePackage(GMeshShardPkg);
		if (!Pkg)
		{
			return nullptr;
		}
		Pkg->FullyLoad();

		UStaticMesh* Mesh = FindObject<UStaticMesh>(Pkg, TEXT("SM_SaoDeathShard"));
		if (!Mesh)
		{
			Mesh = NewObject<UStaticMesh>(Pkg, FName(TEXT("SM_SaoDeathShard")), RF_Public | RF_Standalone);
		}
		if (!Mesh)
		{
			return nullptr;
		}

		FMeshDescription MeshDesc;
		FStaticMeshAttributes Attr(MeshDesc);
		Attr.Register();

		const FPolygonGroupID PolyGroup = MeshDesc.CreatePolygonGroup();
		const FName MatSlotName(TEXT("DeathShard"));
		Attr.GetPolygonGroupMaterialSlotNames()[PolyGroup] = MatSlotName;

		TVertexAttributesRef<FVector3f> Positions = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attr.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		TVertexInstanceAttributesRef<FVector4f> Colors = Attr.GetVertexInstanceColors();
		UVs.SetNumChannels(1);

		// 6 вершин вытянутого кристалла-ромба: острая вершина вверх, слегка скошенный пояс, длинный хвост вниз.
		const FVector3f V[6] = {
			FVector3f( 0.15f,  0.00f,  5.40f), // 0: верхний пик
			FVector3f( 2.35f,  0.10f,  0.90f), // 1: +X пояс
			FVector3f( 0.00f,  1.55f,  1.25f), // 2: +Y пояс
			FVector3f(-2.10f, -0.10f,  0.55f), // 3: -X пояс
			FVector3f(-0.05f, -1.65f,  0.80f), // 4: -Y пояс
			FVector3f(-0.25f,  0.15f, -4.60f)  // 5: нижний пик
		};
		const float VBright[6] = { 1.25f, 1.05f, 0.92f, 0.85f, 0.98f, 1.18f };

		FVertexID VertIDs[6];
		for (int32 i = 0; i < 6; ++i)
		{
			VertIDs[i] = MeshDesc.CreateVertex();
			Positions[VertIDs[i]] = V[i];
		}

		// 8 треугольных граней с плоскими нормалями наружу.
		const int32 Faces[8][3] = {
			{ 0, 2, 1 },
			{ 0, 3, 2 },
			{ 0, 4, 3 },
			{ 0, 1, 4 },
			{ 5, 1, 2 },
			{ 5, 2, 3 },
			{ 5, 3, 4 },
			{ 5, 4, 1 }
		};

		for (int32 f = 0; f < 8; ++f)
		{
			const int32 A = Faces[f][0];
			const int32 B = Faces[f][1];
			const int32 C = Faces[f][2];
			const FVector3f FaceCenter = (V[A] + V[B] + V[C]) / 3.0f;
			FVector3f Normal = FVector3f::CrossProduct(V[B] - V[A], V[C] - V[A]).GetSafeNormal();
			const bool bFlip = FVector3f::DotProduct(Normal, FaceCenter) < 0.0f;
			if (bFlip)
			{
				Normal = -Normal;
			}

			const int32 Order[3] = { A, bFlip ? C : B, bFlip ? B : C };
			FVertexInstanceID TriInst[3];
			for (int32 k = 0; k < 3; ++k)
			{
				const int32 idx = Order[k];
				TriInst[k] = MeshDesc.CreateVertexInstance(VertIDs[idx]);
				Normals[TriInst[k]] = Normal;
				UVs.Set(TriInst[k], 0, FVector2f(k == 1 ? 1.0f : 0.0f, k == 0 ? 1.0f : 0.0f));
				const float Shade = VBright[idx] * (0.68f + 0.11f * (f % 4));
				Colors[TriInst[k]] = FVector4f(Shade, Shade, Shade, 1.0f);
			}
			MeshDesc.CreateTriangle(PolyGroup, { TriInst[0], TriInst[1], TriInst[2] });
		}

		Mesh->InitResources();
		Mesh->SetLightingGuid(FGuid::NewGuid());
		Mesh->GetStaticMaterials().Reset();
		Mesh->GetStaticMaterials().Add(FStaticMaterial(Mat, MatSlotName, MatSlotName));
		Mesh->SetNumSourceModels(1);

		UStaticMesh::FBuildMeshDescriptionsParams BuildParams;
		BuildParams.bCommitMeshDescription = true;
		BuildParams.bMarkPackageDirty = true;
		BuildParams.bFastBuild = false;
		Mesh->BuildFromMeshDescriptions({ &MeshDesc }, BuildParams);

		return SaveAssetPackage(Mesh) ? Mesh : nullptr;
	}

	void LogCompileDiagnostics(UNiagaraSystem* System, const TCHAR* Name)
	{
		System->RequestCompile(false);
		System->WaitForCompilationComplete(true, true);

		FNiagaraExternalEditContext DiagCtx(System);
		FNiagaraExt_SystemCompileState CompileState;
		UNiagaraExternalEditUtilities::GetSystemCompileState(System, CompileState, DiagCtx);
		LogContextErrors(Name, DiagCtx);
		UE_LOG(LogSaoDeathVfxBake, Display, TEXT("[%s] Compile state: agg=%d errors=%d warnings=%d scripts=%d"),
			Name, static_cast<int32>(CompileState.AggregateStatus), CompileState.bHasErrors ? 1 : 0,
			CompileState.bHasWarnings ? 1 : 0, CompileState.Scripts.Num());
		for (const FNiagaraExt_ScriptCompileInfo& Sc : CompileState.Scripts)
		{
			if (!Sc.ErrorSummary.IsEmpty())
			{
				UE_LOG(LogSaoDeathVfxBake, Warning, TEXT("  [%s] Script [%s / %s] err=%s"),
					Name, *Sc.EmitterName.ToString(), *Sc.ScriptName.ToString(), *Sc.ErrorSummary);
			}
		}
	}

	/**
	 * NS_SaoDeathGlitch:
	 *   * GlitchSlicesBlue & GlitchSlicesTeal: точные горизонтальные цифровые срезы в bounds тела,
	 *     с рандомным Yaw [0..360], длиной/высотой из User.SliceScaleMin..Max и миганием ~24 Гц.
	 *   * GlitchSparks: чёткие цифровые микро-пиксели вокруг тех же bounds для живого VR-объёма.
	 */
	bool BakeGlitchSystem(UStaticMesh* SliceMesh, UMaterialInterface* SliceMat, UMaterialInterface* SparkMat, bool bReset)
	{
		if (bReset)
		{
			DeletePackageIfExists(GNiagaraGlitchPkg);
		}

		UNiagaraSystem* TemplateSys = LoadObject<UNiagaraSystem>(nullptr, GTemplateSysDirectional);
		UNiagaraEmitter* MeshEmTemplate = LoadObject<UNiagaraEmitter>(nullptr, GTemplateEmUpwardMesh);
		UNiagaraEmitter* OmniEmTemplate = LoadObject<UNiagaraEmitter>(nullptr, GTemplateEmOmniBurst);
		if (!TemplateSys || !MeshEmTemplate || !OmniEmTemplate)
		{
			UE_LOG(LogSaoDeathVfxBake, Error, TEXT("Niagara templates missing for Glitch"));
			return false;
		}

		UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, GNiagaraGlitchObj);
		if (!System)
		{
			FNiagaraExternalEditContext CreateCtx;
			System = UNiagaraExternalEditUtilities::CreateNiagaraSystem(GNiagaraGlitchName, GEffectsFolder, TemplateSys, CreateCtx);
			LogContextErrors(TEXT("CreateNiagaraSystem.Glitch"), CreateCtx);
		}
		if (!System)
		{
			return false;
		}

		{
			FNiagaraExternalEditContext RemCtx(System);
			UNiagaraExternalEditUtilities::RemoveEmitter(FNiagaraExt_StackItemReference(System, FName(TEXT("DirectionalBurst"))), RemCtx);
			UNiagaraExternalEditUtilities::RemoveEmitter(FNiagaraExt_StackItemReference(System, FName(TEXT("LocationBasedRibbon"))), RemCtx);
		}

		const FName EBlue(TEXT("GlitchSlicesBlue"));
		const FName ETeal(TEXT("GlitchSlicesTeal"));
		const FName ESparks(TEXT("GlitchSparks"));
		{
			FNiagaraExternalEditContext AddCtx(System);
			FNiagaraExt_EmitterTopology Topo;
			UNiagaraExternalEditUtilities::AddEmitter(MeshEmTemplate, EBlue, Topo, AddCtx);
			UNiagaraExternalEditUtilities::AddEmitter(MeshEmTemplate, ETeal, Topo, AddCtx);
			UNiagaraExternalEditUtilities::AddEmitter(OmniEmTemplate, ESparks, Topo, AddCtx);
			LogContextErrors(TEXT("Glitch.AddEmitters"), AddCtx);
		}

		AddUserVarVec3(System, TEXT("User.BoundsSize"), FVector3f(185.0f, 73.0f, 118.0f));
		AddUserVarVec3(System, TEXT("User.SliceScaleMin"), FVector3f(0.28f, 1.0f, 0.018f));
		AddUserVarVec3(System, TEXT("User.SliceScaleMax"), FVector3f(0.84f, 1.0f, 0.056f));
		AddUserVarFloat(System, TEXT("User.Duration"), 0.60f);
		AddUserVarColor(System, TEXT("User.BlueColor"), FLinearColor(0.01f, 0.12f, 1.0f, 0.95f));
		AddUserVarColor(System, TEXT("User.TealColor"), FLinearColor(0.0f, 0.90f, 0.82f, 0.95f));

		const FName SEmUpd(TEXT("EmitterUpdateScript"));
		const FName SPaSpn(TEXT("ParticleSpawnScript"));
		const FName SPaUpd(TEXT("ParticleUpdateScript"));

		auto ConfigureSliceEmitter = [&](FName EmName, FName ColorVarName, float RatePerSec, int32 SeedOffset)
		{
			// Убираем Burst, добавляем SpawnRate и BoxLocation.
			{
				FNiagaraExternalEditContext Ctx(System);
				UNiagaraExternalEditUtilities::RemoveModule(
					FNiagaraExt_StackItemReference(System, EmName, SEmUpd, TEXT("SpawnBurst_Instantaneous")), Ctx);
				LogContextErrors(TEXT("Glitch.RemBurst"), Ctx);
			}
			AddModuleAt(System, EmName, SEmUpd, TEXT("EmitterState"), GModSpawnRate, TEXT("Glitch.AddSpawnRate"));
			AddModuleAt(System, EmName, SPaSpn, TEXT("InitializeParticle"), GModBoxLocation, TEXT("Glitch.AddBoxLoc"));

			SetStackEnumBySuffix(MakeInputRef(System, EmName, SEmUpd, TEXT("EmitterState"), { TEXT("Life Cycle Mode") }),
				TEXT("Self"), TEXT("Glitch.LifeCycle"));
			SetStackEnumBySuffix(MakeInputRef(System, EmName, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Behavior") }),
				TEXT("Once"), TEXT("Glitch.LoopBehavior"));
			SetStackLinked(MakeInputRef(System, EmName, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Duration") }),
				TEXT("User.Duration"), FNiagaraTypeDefinition::GetFloatDef(), TEXT("Glitch.LoopDuration"));

			SetStackLocal(MakeInputRef(System, EmName, SEmUpd, TEXT("SpawnRate"), { TEXT("SpawnRate") }),
				FNiagaraFloat{ RatePerSec }, TEXT("Glitch.SpawnRate"));

			SetStackLinked(MakeInputRef(System, EmName, SPaSpn, TEXT("BoxLocation"), { TEXT("Box Size") }),
				TEXT("User.BoundsSize"), FNiagaraTypeDefinition::GetVec3Def(), TEXT("Glitch.BoxSize"));
			SetStackEnumBySuffix(MakeInputRef(System, EmName, SPaSpn, TEXT("BoxLocation"), { TEXT("Coordinate Space") }),
				TEXT("Local"), TEXT("Glitch.BoxSpace"));

			SetStackEnumBySuffix(MakeInputRef(System, EmName, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Mode") }),
				TEXT("Random"), TEXT("Glitch.LifeMode"));
			SetStackLocal(MakeInputRef(System, EmName, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Min") }),
				FNiagaraFloat{ 0.042f }, TEXT("Glitch.LifeMin"));
			SetStackLocal(MakeInputRef(System, EmName, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Max") }),
				FNiagaraFloat{ 0.072f }, TEXT("Glitch.LifeMax"));

			SetStackEnumBySuffix(MakeInputRef(System, EmName, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color Mode") }),
				TEXT("Direct Set"), TEXT("Glitch.ColorMode"));
			SetStackLinked(MakeInputRef(System, EmName, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color") }),
				ColorVarName, FNiagaraTypeDefinition::GetColorDef(), TEXT("Glitch.Color"));

			SetStackEnumBySuffix(MakeInputRef(System, EmName, SPaSpn, TEXT("InitializeParticle"), { TEXT("Mesh Scale Mode") }),
				TEXT("Non-Uniform"), TEXT("Glitch.ScaleMode"));
			SetStackDynamicInput(MakeInputRef(System, EmName, SPaSpn, TEXT("InitializeParticle"), { TEXT("Mesh Scale") }),
				GDynRandVec, TEXT("Glitch.ScaleDyn"));
			SetStackLinked(MakeInputRef(System, EmName, SPaSpn, TEXT("InitializeParticle"), { TEXT("Mesh Scale"), TEXT("Minimum") }),
				TEXT("User.SliceScaleMin"), FNiagaraTypeDefinition::GetVec3Def(), TEXT("Glitch.ScaleMin"));
			SetStackLinked(MakeInputRef(System, EmName, SPaSpn, TEXT("InitializeParticle"), { TEXT("Mesh Scale"), TEXT("Maximum") }),
				TEXT("User.SliceScaleMax"), FNiagaraTypeDefinition::GetVec3Def(), TEXT("Glitch.ScaleMax"));

			// Только Yaw-вращение (0..360 вокруг Z), чтобы полосы оставались строго горизонтальными.
			SetStackEnumBySuffix(MakeInputRef(System, EmName, SPaSpn, TEXT("InitialMeshOrientation"), { TEXT("Mesh Orientation Mode") }),
				TEXT("Orient to Vector"), TEXT("Glitch.OrientMode"));
			SetStackLocalVec3(MakeInputRef(System, EmName, SPaSpn, TEXT("InitialMeshOrientation"), { TEXT("Orientation Vector") }),
				FVector3f(1.0f, 0.0f, 0.0f), TEXT("Glitch.OrientVec"));
			SetStackEnumBySuffix(MakeInputRef(System, EmName, SPaSpn, TEXT("InitialMeshOrientation"), { TEXT("Orientation Coordinate Space") }),
				TEXT("Local"), TEXT("Glitch.OrientSpace"));
			SetStackLocalVec3(MakeInputRef(System, EmName, SPaSpn, TEXT("InitialMeshOrientation"), { TEXT("Mesh Axis To Orient") }),
				FVector3f(1.0f, 0.0f, 0.0f), TEXT("Glitch.MeshAxis"));
			SetStackLocal(MakeInputRef(System, EmName, SPaSpn, TEXT("InitialMeshOrientation"), { TEXT("Use Rotation Vector") }),
				FNiagaraBool{ true }, TEXT("Glitch.UseRotVec"));
			SetStackDynamicInput(MakeInputRef(System, EmName, SPaSpn, TEXT("InitialMeshOrientation"), { TEXT("Rotation") }),
				GDynRandVec, TEXT("Glitch.RotDyn"));
			SetStackLocalVec3(MakeInputRef(System, EmName, SPaSpn, TEXT("InitialMeshOrientation"), { TEXT("Rotation"), TEXT("Minimum") }),
				FVector3f(0.0f, 0.0f, SeedOffset * 0.1f), TEXT("Glitch.RotMin"));
			SetStackLocalVec3(MakeInputRef(System, EmName, SPaSpn, TEXT("InitialMeshOrientation"), { TEXT("Rotation"), TEXT("Maximum") }),
				FVector3f(0.0f, 0.0f, 360.0f + SeedOffset * 0.1f), TEXT("Glitch.RotMax"));
			SetStackEnumBySuffix(MakeInputRef(System, EmName, SPaSpn, TEXT("InitialMeshOrientation"), { TEXT("Rotation Coordinate Space") }),
				TEXT("Local"), TEXT("Glitch.RotSpace"));

			// Отключаем движение/вращение/уменьшение — только мигание на месте.
			FNiagaraExternalEditContext ModCtx(System);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EmName, SPaSpn, TEXT("AddVelocity")), false, ModCtx);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EmName, SPaUpd, TEXT("GravityForce")), false, ModCtx);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EmName, SPaUpd, TEXT("UpdateMeshOrientation")), false, ModCtx);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EmName, SPaUpd, TEXT("Drag")), false, ModCtx);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EmName, SPaUpd, TEXT("ScaleMeshSize")), false, ModCtx);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EmName, SPaUpd, TEXT("ScaleColor")), false, ModCtx);
			LogContextErrors(TEXT("Glitch.DisableModules"), ModCtx);
		};

		ConfigureSliceEmitter(EBlue, TEXT("User.BlueColor"), 170.0f, 0);
		ConfigureSliceEmitter(ETeal, TEXT("User.TealColor"), 185.0f, 77);

		// Микро-пиксели вокруг тела в фазе глитча.
		{
			FNiagaraExternalEditContext Ctx(System);
			UNiagaraExternalEditUtilities::RemoveModule(
				FNiagaraExt_StackItemReference(System, ESparks, SEmUpd, TEXT("SpawnBurst_Instantaneous")), Ctx);
			UNiagaraExternalEditUtilities::RemoveModule(
				FNiagaraExt_StackItemReference(System, ESparks, SPaSpn, TEXT("ShapeLocation")), Ctx);
		}
		AddModuleAt(System, ESparks, SEmUpd, TEXT("EmitterState"), GModSpawnRate, TEXT("GlitchSparks.AddSpawnRate"));
		AddModuleAt(System, ESparks, SPaSpn, TEXT("InitializeParticle"), GModBoxLocation, TEXT("GlitchSparks.AddBoxLoc"));

		SetStackEnumBySuffix(MakeInputRef(System, ESparks, SEmUpd, TEXT("EmitterState"), { TEXT("Life Cycle Mode") }),
			TEXT("Self"), TEXT("GlitchSparks.LifeCycle"));
		SetStackEnumBySuffix(MakeInputRef(System, ESparks, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Behavior") }),
			TEXT("Once"), TEXT("GlitchSparks.Loop"));
		SetStackLinked(MakeInputRef(System, ESparks, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Duration") }),
			TEXT("User.Duration"), FNiagaraTypeDefinition::GetFloatDef(), TEXT("GlitchSparks.LoopDuration"));
		SetStackLocal(MakeInputRef(System, ESparks, SEmUpd, TEXT("SpawnRate"), { TEXT("SpawnRate") }),
			FNiagaraFloat{ 110.0f }, TEXT("GlitchSparks.Rate"));

		SetStackLinked(MakeInputRef(System, ESparks, SPaSpn, TEXT("BoxLocation"), { TEXT("Box Size") }),
			TEXT("User.BoundsSize"), FNiagaraTypeDefinition::GetVec3Def(), TEXT("GlitchSparks.BoxSize"));
		SetStackEnumBySuffix(MakeInputRef(System, ESparks, SPaSpn, TEXT("BoxLocation"), { TEXT("Coordinate Space") }),
			TEXT("Local"), TEXT("GlitchSparks.BoxSpace"));

		SetStackLocal(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Min") }),
			FNiagaraFloat{ 0.045f }, TEXT("GlitchSparks.LifeMin"));
		SetStackLocal(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Max") }),
			FNiagaraFloat{ 0.095f }, TEXT("GlitchSparks.LifeMax"));
		SetStackEnumBySuffix(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color Mode") }),
			TEXT("Direct Set"), TEXT("GlitchSparks.ColorMode"));
		SetStackDynamicInput(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color") }),
			GDynRandColor, TEXT("GlitchSparks.ColorDyn"));
		SetStackLinked(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color"), TEXT("Minimum") }),
			TEXT("User.BlueColor"), FNiagaraTypeDefinition::GetColorDef(), TEXT("GlitchSparks.ColorMin"));
		SetStackLinked(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color"), TEXT("Maximum") }),
			TEXT("User.TealColor"), FNiagaraTypeDefinition::GetColorDef(), TEXT("GlitchSparks.ColorMax"));
		SetStackLocal(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Uniform Sprite Size Min") }),
			FNiagaraFloat{ 2.8f }, TEXT("GlitchSparks.SizeMin"));
		SetStackLocal(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Uniform Sprite Size Max") }),
			FNiagaraFloat{ 5.6f }, TEXT("GlitchSparks.SizeMax"));

		SetStackLocalVec3(MakeInputRef(System, ESparks, SPaUpd, TEXT("GravityForce"), { TEXT("Gravity") }),
			FVector3f::ZeroVector, TEXT("GlitchSparks.Gravity"));
		SetStackLocal(MakeInputRef(System, ESparks, SPaUpd, TEXT("Drag"), { TEXT("Drag") }),
			FNiagaraFloat{ 3.0f }, TEXT("GlitchSparks.Drag"));

		for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			FVersionedNiagaraEmitterData* EmData = Handle.GetEmitterData();
			if (!EmData)
			{
				continue;
			}
			System->Modify();
			EmData->bLocalSpace = true;
			if (Handle.GetName() == EBlue || Handle.GetName() == ETeal)
			{
				for (UNiagaraRendererProperties* Rend : EmData->GetRenderers())
				{
					if (UNiagaraMeshRendererProperties* MeshProps = Cast<UNiagaraMeshRendererProperties>(Rend))
					{
						MeshProps->Modify();
						MeshProps->Meshes.Reset();
						FNiagaraMeshRendererMeshProperties& Entry = MeshProps->Meshes.AddDefaulted_GetRef();
						Entry.Mesh = SliceMesh;
						Entry.Scale = FVector::OneVector;
						MeshProps->FacingMode = ENiagaraMeshFacingMode::Default;
						MeshProps->bOverrideMaterials = true;
						MeshProps->OverrideMaterials.Reset();
						FNiagaraMeshMaterialOverride& MatOvr = MeshProps->OverrideMaterials.AddDefaulted_GetRef();
						MatOvr.ExplicitMat = SliceMat;
						MeshProps->MaterialParameters.AttributeBindings.Reset();
						MeshProps->bCastShadows = false;
						MeshProps->PostEditChange();
					}
				}
			}
			else if (Handle.GetName() == ESparks)
			{
				for (UNiagaraRendererProperties* Rend : EmData->GetRenderers())
				{
					if (UNiagaraSpriteRendererProperties* SpriteProps = Cast<UNiagaraSpriteRendererProperties>(Rend))
					{
						SpriteProps->Modify();
						SpriteProps->Material = SparkMat;
						SpriteProps->bCastShadows = false;
						SpriteProps->PostEditChange();
					}
				}
			}
		}

		LogCompileDiagnostics(System, TEXT("NS_SaoDeathGlitch"));
		if (!SaveAssetPackage(System))
		{
			return false;
		}
		UE_LOG(LogSaoDeathVfxBake, Display, TEXT("Saved Niagara glitch asset cleanly: %s"), GNiagaraGlitchPkg);
		return true;
	}

	/**
	 * NS_SaoDeathShards:
	 *   * CrystalShards: гранёные полигональные осколки SM_SaoDeathShard с Fresnel-подсветкой,
	 *     разлётом от центра + лёгкой восходящей тягой и CurlNoise-завихрением SAO.
	 *   * DigitalSparks: рой бирюзовых цифровых ромб-искр с вихревым подъёмом.
	 *   * ShatterStreaks: короткая скоростная вспышка радиальных штрихов в момент распада.
	 */
	bool BakeShardsSystem(UStaticMesh* ShardMesh, UMaterialInterface* ShardMat, UMaterialInterface* SparkMat, bool bReset)
	{
		if (bReset)
		{
			DeletePackageIfExists(GNiagaraShardsPkg);
		}

		UNiagaraSystem* TemplateSys = LoadObject<UNiagaraSystem>(nullptr, GTemplateSysDirectional);
		UNiagaraEmitter* MeshEmTemplate = LoadObject<UNiagaraEmitter>(nullptr, GTemplateEmUpwardMesh);
		UNiagaraEmitter* OmniEmTemplate = LoadObject<UNiagaraEmitter>(nullptr, GTemplateEmOmniBurst);
		if (!TemplateSys || !MeshEmTemplate || !OmniEmTemplate)
		{
			UE_LOG(LogSaoDeathVfxBake, Error, TEXT("Niagara templates missing for Shards"));
			return false;
		}

		UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, GNiagaraShardsObj);
		if (!System)
		{
			FNiagaraExternalEditContext CreateCtx;
			System = UNiagaraExternalEditUtilities::CreateNiagaraSystem(GNiagaraShardsName, GEffectsFolder, TemplateSys, CreateCtx);
			LogContextErrors(TEXT("CreateNiagaraSystem.Shards"), CreateCtx);
		}
		if (!System)
		{
			return false;
		}

		{
			FNiagaraExternalEditContext RemCtx(System);
			UNiagaraExternalEditUtilities::RemoveEmitter(FNiagaraExt_StackItemReference(System, FName(TEXT("DirectionalBurst"))), RemCtx);
			UNiagaraExternalEditUtilities::RemoveEmitter(FNiagaraExt_StackItemReference(System, FName(TEXT("LocationBasedRibbon"))), RemCtx);
		}

		const FName EShards(TEXT("CrystalShards"));
		const FName ESparks(TEXT("DigitalSparks"));
		const FName EStreaks(TEXT("ShatterStreaks"));
		{
			FNiagaraExternalEditContext AddCtx(System);
			FNiagaraExt_EmitterTopology Topo;
			UNiagaraExternalEditUtilities::AddEmitter(MeshEmTemplate, EShards, Topo, AddCtx);
			UNiagaraExternalEditUtilities::AddEmitter(OmniEmTemplate, ESparks, Topo, AddCtx);
			UNiagaraExternalEditUtilities::AddEmitter(OmniEmTemplate, EStreaks, Topo, AddCtx);
			LogContextErrors(TEXT("Shards.AddEmitters"), AddCtx);
		}

		AddUserVarVec3(System, TEXT("User.BoundsSize"), FVector3f(160.0f, 70.0f, 110.0f));
		AddUserVarInt(System, TEXT("User.ShardCount"), 36);
		AddUserVarInt(System, TEXT("User.SparkCount"), 96);
		AddUserVarFloat(System, TEXT("User.LifeSeconds"), 1.20f);
		AddUserVarFloat(System, TEXT("User.BurstSpeed"), 210.0f);
		AddUserVarVec3(System, TEXT("User.ShardScale"), FVector3f(0.95f, 0.95f, 0.95f));
		AddUserVarColor(System, TEXT("User.ShardColor"), FLinearColor(0.0f, 0.90f, 0.85f, 0.95f));
		AddUserVarColor(System, TEXT("User.ShardEdgeColor"), FLinearColor(0.75f, 1.0f, 0.98f, 0.98f));

		const FName SEmUpd(TEXT("EmitterUpdateScript"));
		const FName SPaSpn(TEXT("ParticleSpawnScript"));
		const FName SPaUpd(TEXT("ParticleUpdateScript"));

		// --- 1. CrystalShards ---
		SetStackEnumBySuffix(MakeInputRef(System, EShards, SEmUpd, TEXT("EmitterState"), { TEXT("Life Cycle Mode") }),
			TEXT("Self"), TEXT("Shards.LifeCycle"));
		SetStackEnumBySuffix(MakeInputRef(System, EShards, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Behavior") }),
			TEXT("Once"), TEXT("Shards.Loop"));
		SetStackLinked(MakeInputRef(System, EShards, SEmUpd, TEXT("SpawnBurst_Instantaneous"), { TEXT("Spawn Count") }),
			TEXT("User.ShardCount"), FNiagaraTypeDefinition::GetIntDef(), TEXT("Shards.SpawnCount"));

		// Отключаем коническую скорость шаблона и ставим BoxLocation -> AddVelocityFromPoint (радиальный разлёт от центра тела).
		{
			FNiagaraExternalEditContext ModCtx(System);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EShards, SPaSpn, TEXT("AddVelocity")), false, ModCtx);
		}
		AddModuleAt(System, EShards, SPaSpn, TEXT("InitializeParticle"), GModBoxLocation, TEXT("Shards.AddBoxLoc"));
		AddModuleAt(System, EShards, SPaSpn, TEXT("BoxLocation"), GModAddVelFromPoint, TEXT("Shards.AddVelFromPt"));
		AddModuleAt(System, EShards, SPaUpd, TEXT("GravityForce"), GModCurlNoiseForce, TEXT("Shards.AddCurlNoise"));

		SetStackEnumBySuffix(MakeInputRef(System, EShards, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Mode") }),
			TEXT("Random"), TEXT("Shards.LifeMode"));
		SetStackHlsl(MakeInputRef(System, EShards, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Min") }),
			TEXT("User.LifeSeconds * 0.72"), TEXT("Shards.LifeMin"));
		SetStackLinked(MakeInputRef(System, EShards, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Max") }),
			TEXT("User.LifeSeconds"), FNiagaraTypeDefinition::GetFloatDef(), TEXT("Shards.LifeMax"));

		SetStackEnumBySuffix(MakeInputRef(System, EShards, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color Mode") }),
			TEXT("Direct Set"), TEXT("Shards.ColorMode"));
		SetStackDynamicInput(MakeInputRef(System, EShards, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color") }),
			GDynRandColor, TEXT("Shards.ColorDyn"));
		SetStackLinked(MakeInputRef(System, EShards, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color"), TEXT("Minimum") }),
			TEXT("User.ShardColor"), FNiagaraTypeDefinition::GetColorDef(), TEXT("Shards.ColorMin"));
		SetStackLinked(MakeInputRef(System, EShards, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color"), TEXT("Maximum") }),
			TEXT("User.ShardEdgeColor"), FNiagaraTypeDefinition::GetColorDef(), TEXT("Shards.ColorMax"));

		SetStackEnumBySuffix(MakeInputRef(System, EShards, SPaSpn, TEXT("InitializeParticle"), { TEXT("Mesh Scale Mode") }),
			TEXT("Random Uniform"), TEXT("Shards.ScaleMode"));
		SetStackLocal(MakeInputRef(System, EShards, SPaSpn, TEXT("InitializeParticle"), { TEXT("Mesh Uniform Scale Min") }),
			FNiagaraFloat{ 1.25f }, TEXT("Shards.ScaleMin"));
		SetStackLocal(MakeInputRef(System, EShards, SPaSpn, TEXT("InitializeParticle"), { TEXT("Mesh Uniform Scale Max") }),
			FNiagaraFloat{ 2.35f }, TEXT("Shards.ScaleMax"));

		SetStackLinked(MakeInputRef(System, EShards, SPaSpn, TEXT("BoxLocation"), { TEXT("Box Size") }),
			TEXT("User.BoundsSize"), FNiagaraTypeDefinition::GetVec3Def(), TEXT("Shards.BoxSize"));
		SetStackEnumBySuffix(MakeInputRef(System, EShards, SPaSpn, TEXT("BoxLocation"), { TEXT("Coordinate Space") }),
			TEXT("Local"), TEXT("Shards.BoxSpace"));

		SetStackDynamicInput(MakeInputRef(System, EShards, SPaSpn, TEXT("AddVelocityFromPoint"), { TEXT("Velocity Strength") }),
			GDynRandFloat, TEXT("Shards.VelStrDyn"));
		SetStackHlsl(MakeInputRef(System, EShards, SPaSpn, TEXT("AddVelocityFromPoint"), { TEXT("Velocity Strength"), TEXT("Minimum") }),
			TEXT("User.BurstSpeed * 0.50"), TEXT("Shards.VelStrMin"));
		SetStackHlsl(MakeInputRef(System, EShards, SPaSpn, TEXT("AddVelocityFromPoint"), { TEXT("Velocity Strength"), TEXT("Maximum") }),
			TEXT("User.BurstSpeed * 1.25"), TEXT("Shards.VelStrMax"));
		SetStackLocalVec3(MakeInputRef(System, EShards, SPaSpn, TEXT("AddVelocityFromPoint"), { TEXT("Origin Offset") }),
			FVector3f(0.0f, 0.0f, -18.0f), TEXT("Shards.VelOriginOffset"));

		// Лёгкая восходящая тяга + завихрение + торможение в воздухе: осколки закручиваются потоком SAO.
		SetStackLocalVec3(MakeInputRef(System, EShards, SPaUpd, TEXT("GravityForce"), { TEXT("Gravity") }),
			FVector3f(0.0f, 0.0f, 38.0f), TEXT("Shards.Gravity"));
		SetStackLocal(MakeInputRef(System, EShards, SPaUpd, TEXT("CurlNoiseForce"), { TEXT("Noise Strength") }),
			FNiagaraFloat{ 310.0f }, TEXT("Shards.CurlStr"));
		SetStackLocal(MakeInputRef(System, EShards, SPaUpd, TEXT("CurlNoiseForce"), { TEXT("Noise Frequency") }),
			FNiagaraFloat{ 0.025f }, TEXT("Shards.CurlFreq"));
		SetStackLocal(MakeInputRef(System, EShards, SPaUpd, TEXT("Drag"), { TEXT("Drag") }),
			FNiagaraFloat{ 2.1f }, TEXT("Shards.Drag"));
		SetStackHlsl(MakeInputRef(System, EShards, SPaUpd, TEXT("ScaleMeshSize"), { TEXT("Scale Factor") }),
			TEXT("User.ShardScale * (Particles.NormalizedAge < 0.35 ? 1.0 : lerp(1.0, 0.14, (Particles.NormalizedAge - 0.35) / 0.65))"), TEXT("Shards.ScaleFactor"));
		SetStackHlsl(MakeInputRef(System, EShards, SPaUpd, TEXT("ScaleColor"), { TEXT("Scale Alpha") }),
			TEXT("Particles.NormalizedAge < 0.45 ? 1.0 : saturate(1.0 - (Particles.NormalizedAge - 0.45) / 0.55)"), TEXT("Shards.FadeAlpha"));

		// --- 2. DigitalSparks (рой светящихся бирюзовых искр-ромбов) ---
		SetStackEnumBySuffix(MakeInputRef(System, ESparks, SEmUpd, TEXT("EmitterState"), { TEXT("Life Cycle Mode") }),
			TEXT("Self"), TEXT("Sparks.LifeCycle"));
		SetStackEnumBySuffix(MakeInputRef(System, ESparks, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Behavior") }),
			TEXT("Once"), TEXT("Sparks.Loop"));
		SetStackLinked(MakeInputRef(System, ESparks, SEmUpd, TEXT("SpawnBurst_Instantaneous"), { TEXT("Spawn Count") }),
			TEXT("User.SparkCount"), FNiagaraTypeDefinition::GetIntDef(), TEXT("Sparks.SpawnCount"));
		{
			FNiagaraExternalEditContext Ctx(System);
			UNiagaraExternalEditUtilities::RemoveModule(
				FNiagaraExt_StackItemReference(System, ESparks, SPaSpn, TEXT("ShapeLocation")), Ctx);
		}
		AddModuleAt(System, ESparks, SPaSpn, TEXT("InitializeParticle"), GModBoxLocation, TEXT("Sparks.AddBoxLoc"));
		AddModuleAt(System, ESparks, SPaUpd, TEXT("GravityForce"), GModCurlNoiseForce, TEXT("Sparks.AddCurlNoise"));

		SetStackLinked(MakeInputRef(System, ESparks, SPaSpn, TEXT("BoxLocation"), { TEXT("Box Size") }),
			TEXT("User.BoundsSize"), FNiagaraTypeDefinition::GetVec3Def(), TEXT("Sparks.BoxSize"));
		SetStackEnumBySuffix(MakeInputRef(System, ESparks, SPaSpn, TEXT("BoxLocation"), { TEXT("Coordinate Space") }),
			TEXT("Local"), TEXT("Sparks.BoxSpace"));

		SetStackHlsl(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Min") }),
			TEXT("User.LifeSeconds * 0.42"), TEXT("Sparks.LifeMin"));
		SetStackHlsl(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Max") }),
			TEXT("User.LifeSeconds * 0.92"), TEXT("Sparks.LifeMax"));
		SetStackEnumBySuffix(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color Mode") }),
			TEXT("Direct Set"), TEXT("Sparks.ColorMode"));
		SetStackDynamicInput(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color") }),
			GDynRandColor, TEXT("Sparks.ColorDyn"));
		SetStackLinked(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color"), TEXT("Minimum") }),
			TEXT("User.ShardColor"), FNiagaraTypeDefinition::GetColorDef(), TEXT("Sparks.ColorMin"));
		SetStackLinked(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color"), TEXT("Maximum") }),
			TEXT("User.ShardEdgeColor"), FNiagaraTypeDefinition::GetColorDef(), TEXT("Sparks.ColorMax"));
		SetStackLocal(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Uniform Sprite Size Min") }),
			FNiagaraFloat{ 3.0f }, TEXT("Sparks.SizeMin"));
		SetStackLocal(MakeInputRef(System, ESparks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Uniform Sprite Size Max") }),
			FNiagaraFloat{ 6.4f }, TEXT("Sparks.SizeMax"));

		SetStackLocal(MakeInputRef(System, ESparks, SPaSpn, TEXT("AddVelocity"), { TEXT("Velocity Speed"), TEXT("Minimum") }),
			FNiagaraFloat{ 75.0f }, TEXT("Sparks.VelMin"));
		SetStackLocal(MakeInputRef(System, ESparks, SPaSpn, TEXT("AddVelocity"), { TEXT("Velocity Speed"), TEXT("Maximum") }),
			FNiagaraFloat{ 225.0f }, TEXT("Sparks.VelMax"));
		SetStackLocalVec3(MakeInputRef(System, ESparks, SPaUpd, TEXT("GravityForce"), { TEXT("Gravity") }),
			FVector3f(0.0f, 0.0f, 85.0f), TEXT("Sparks.Gravity"));
		SetStackLocal(MakeInputRef(System, ESparks, SPaUpd, TEXT("CurlNoiseForce"), { TEXT("Noise Strength") }),
			FNiagaraFloat{ 380.0f }, TEXT("Sparks.CurlStr"));
		SetStackLocal(MakeInputRef(System, ESparks, SPaUpd, TEXT("CurlNoiseForce"), { TEXT("Noise Frequency") }),
			FNiagaraFloat{ 0.03f }, TEXT("Sparks.CurlFreq"));
		SetStackLocal(MakeInputRef(System, ESparks, SPaUpd, TEXT("Drag"), { TEXT("Drag") }),
			FNiagaraFloat{ 2.6f }, TEXT("Sparks.Drag"));

		// --- 3. ShatterStreaks (быстрые радиальные цифровые штрихи в момент исчезновения тела) ---
		SetStackEnumBySuffix(MakeInputRef(System, EStreaks, SEmUpd, TEXT("EmitterState"), { TEXT("Life Cycle Mode") }),
			TEXT("Self"), TEXT("Streaks.LifeCycle"));
		SetStackEnumBySuffix(MakeInputRef(System, EStreaks, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Behavior") }),
			TEXT("Once"), TEXT("Streaks.Loop"));
		SetStackLocal(MakeInputRef(System, EStreaks, SEmUpd, TEXT("SpawnBurst_Instantaneous"), { TEXT("Spawn Count") }),
			FNiagaraInt32{ 16 }, TEXT("Streaks.SpawnCount"));
		SetStackLocal(MakeInputRef(System, EStreaks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Min") }),
			FNiagaraFloat{ 0.16f }, TEXT("Streaks.LifeMin"));
		SetStackLocal(MakeInputRef(System, EStreaks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Max") }),
			FNiagaraFloat{ 0.28f }, TEXT("Streaks.LifeMax"));
		SetStackEnumBySuffix(MakeInputRef(System, EStreaks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color Mode") }),
			TEXT("Direct Set"), TEXT("Streaks.ColorMode"));
		SetStackLinked(MakeInputRef(System, EStreaks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color") }),
			TEXT("User.ShardEdgeColor"), FNiagaraTypeDefinition::GetColorDef(), TEXT("Streaks.Color"));
		SetStackEnumBySuffix(MakeInputRef(System, EStreaks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Sprite Size Mode") }),
			TEXT("Random Non-Uniform"), TEXT("Streaks.SizeMode"));
		SetStackLocalVec2(MakeInputRef(System, EStreaks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Sprite Size Min") }),
			FVector2f(2.2f, 16.0f), TEXT("Streaks.SizeMin"));
		SetStackLocalVec2(MakeInputRef(System, EStreaks, SPaSpn, TEXT("InitializeParticle"), { TEXT("Sprite Size Max") }),
			FVector2f(4.2f, 34.0f), TEXT("Streaks.SizeMax"));
		SetStackLocal(MakeInputRef(System, EStreaks, SPaSpn, TEXT("ShapeLocation"), { TEXT("Sphere Radius") }),
			FNiagaraFloat{ 24.0f }, TEXT("Streaks.Radius"));
		SetStackLocal(MakeInputRef(System, EStreaks, SPaSpn, TEXT("AddVelocity"), { TEXT("Velocity Speed"), TEXT("Minimum") }),
			FNiagaraFloat{ 260.0f }, TEXT("Streaks.VelMin"));
		SetStackLocal(MakeInputRef(System, EStreaks, SPaSpn, TEXT("AddVelocity"), { TEXT("Velocity Speed"), TEXT("Maximum") }),
			FNiagaraFloat{ 480.0f }, TEXT("Streaks.VelMax"));
		SetStackLocalVec3(MakeInputRef(System, EStreaks, SPaUpd, TEXT("GravityForce"), { TEXT("Gravity") }),
			FVector3f::ZeroVector, TEXT("Streaks.Gravity"));
		SetStackLocal(MakeInputRef(System, EStreaks, SPaUpd, TEXT("Drag"), { TEXT("Drag") }),
			FNiagaraFloat{ 3.5f }, TEXT("Streaks.Drag"));

		// Привязка bLocalSpace и рендереров.
		for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			FVersionedNiagaraEmitterData* EmData = Handle.GetEmitterData();
			if (!EmData)
			{
				continue;
			}
			System->Modify();
			EmData->bLocalSpace = true;
			if (Handle.GetName() == EShards)
			{
				for (UNiagaraRendererProperties* Rend : EmData->GetRenderers())
				{
					if (UNiagaraMeshRendererProperties* MeshProps = Cast<UNiagaraMeshRendererProperties>(Rend))
					{
						MeshProps->Modify();
						MeshProps->Meshes.Reset();
						FNiagaraMeshRendererMeshProperties& Entry = MeshProps->Meshes.AddDefaulted_GetRef();
						Entry.Mesh = ShardMesh;
						Entry.Scale = FVector::OneVector;
						MeshProps->FacingMode = ENiagaraMeshFacingMode::Default;
						MeshProps->bOverrideMaterials = true;
						MeshProps->OverrideMaterials.Reset();
						FNiagaraMeshMaterialOverride& MatOvr = MeshProps->OverrideMaterials.AddDefaulted_GetRef();
						MatOvr.ExplicitMat = ShardMat;
						MeshProps->MaterialParameters.AttributeBindings.Reset();
						MeshProps->bCastShadows = false;
						MeshProps->PostEditChange();
					}
				}
			}
			else if (Handle.GetName() == ESparks)
			{
				for (UNiagaraRendererProperties* Rend : EmData->GetRenderers())
				{
					if (UNiagaraSpriteRendererProperties* SpriteProps = Cast<UNiagaraSpriteRendererProperties>(Rend))
					{
						SpriteProps->Modify();
						SpriteProps->Alignment = ENiagaraSpriteAlignment::Unaligned;
						SpriteProps->Material = SparkMat;
						SpriteProps->bCastShadows = false;
						SpriteProps->PostEditChange();
					}
				}
			}
			else if (Handle.GetName() == EStreaks)
			{
				for (UNiagaraRendererProperties* Rend : EmData->GetRenderers())
				{
					if (UNiagaraSpriteRendererProperties* SpriteProps = Cast<UNiagaraSpriteRendererProperties>(Rend))
					{
						SpriteProps->Modify();
						SpriteProps->Alignment = ENiagaraSpriteAlignment::VelocityAligned;
						SpriteProps->Material = SparkMat;
						SpriteProps->bCastShadows = false;
						SpriteProps->PostEditChange();
					}
				}
			}
		}

		LogCompileDiagnostics(System, TEXT("NS_SaoDeathShards"));
		if (!SaveAssetPackage(System))
		{
			return false;
		}
		UE_LOG(LogSaoDeathVfxBake, Display, TEXT("Saved Niagara shards asset cleanly: %s"), GNiagaraShardsPkg);
		return true;
	}
} // namespace
} // namespace SaoDeathVfxBake

int32 USaoDeathVfxBakeCommandlet::Main(const FString& Params)
{
	using namespace SaoDeathVfxBake;

	FModuleManager::Get().LoadModuleChecked(TEXT("NiagaraEditor"));

	const bool bReset = FParse::Param(*Params, TEXT("Reset"));

	if (FParse::Param(*Params, TEXT("DumpOnly")))
	{
		UNiagaraSystem* GlitchSys = LoadObject<UNiagaraSystem>(nullptr, GNiagaraGlitchObj);
		UNiagaraSystem* ShardsSys = LoadObject<UNiagaraSystem>(nullptr, GNiagaraShardsObj);
		DumpSystem(GlitchSys, TEXT("NS_SaoDeathGlitch"));
		DumpSystem(ShardsSys, TEXT("NS_SaoDeathShards"));
		return 0;
	}

	if (bReset)
	{
		DeletePackageIfExists(TEXT("/Game/SaoAssets/Effects/Materials/M_SaoGlitchSliceTeal"));
	}

	UMaterial* GlitchMat = BakeGlitchSliceMaterial(bReset);
	UMaterial* ShardMat = BakeDeathShardMaterial(bReset);
	UMaterial* SparkMat = BakeDeathSparkMaterial(bReset);
	if (!GlitchMat || !ShardMat || !SparkMat)
	{
		UE_LOG(LogSaoDeathVfxBake, Error, TEXT("Failed to bake materials"));
		return 1;
	}

	UStaticMesh* GlitchMesh = BakeGlitchSliceMesh(GlitchMat, bReset);
	UStaticMesh* ShardMesh = BakeDeathShardMesh(ShardMat, bReset);
	if (!GlitchMesh || !ShardMesh)
	{
		UE_LOG(LogSaoDeathVfxBake, Error, TEXT("Failed to bake meshes"));
		return 2;
	}

	if (!BakeGlitchSystem(GlitchMesh, GlitchMat, SparkMat, bReset))
	{
		UE_LOG(LogSaoDeathVfxBake, Error, TEXT("Failed to bake NS_SaoDeathGlitch"));
		return 3;
	}

	if (!BakeShardsSystem(ShardMesh, ShardMat, SparkMat, bReset))
	{
		UE_LOG(LogSaoDeathVfxBake, Error, TEXT("Failed to bake NS_SaoDeathShards"));
		return 4;
	}

	return 0;
}
#else
int32 USaoDeathVfxBakeCommandlet::Main(const FString&)
{
	return 0;
}
#endif
