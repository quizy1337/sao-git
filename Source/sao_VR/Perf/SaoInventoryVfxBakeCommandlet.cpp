// Copyright Epic Games, Inc. All Rights Reserved.

#include "Perf/SaoInventoryVfxBakeCommandlet.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StaticMesh.h"
#include "HAL/FileManager.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "NiagaraDataInterface.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEditorModule.h"
#include "NiagaraExternalSystemEditorUtilities.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoInventoryBake, Log, All);

// Named namespace (not anonymous at file scope) so helper names shared with the
// death VFX commandlet never collide in one unity translation unit.
namespace SaoInventoryVfxBake
{
namespace
{
	const TCHAR* const GEffectsFolder = TEXT("/Game/SaoAssets/Effects/VFX");

	const TCHAR* const GMeshShardPkg = TEXT("/Game/SaoAssets/Effects/Meshes/SM_SaoDeathShard");
	const TCHAR* const GMeshShardObj = TEXT("/Game/SaoAssets/Effects/Meshes/SM_SaoDeathShard.SM_SaoDeathShard");
	const TCHAR* const GMatShardPkg = TEXT("/Game/SaoAssets/Effects/Materials/M_SaoDeathShard");
	const TCHAR* const GMatShardObj = TEXT("/Game/SaoAssets/Effects/Materials/M_SaoDeathShard.M_SaoDeathShard");
	/** Static Mesh Data Interface class, resolved by name: its header lives in Niagara/Internal and is not exposed. */
	const TCHAR* const GStaticMeshDIClassPath = TEXT("/Script/Niagara.NiagaraDataInterfaceStaticMesh");
	const TCHAR* const GMatCrystalPkg = TEXT("/Game/SaoAssets/Effects/Materials/M_SaoInventoryCrystal");

	const TCHAR* const GNiagaraName = TEXT("NS_SaoInventoryAbsorb");
	const TCHAR* const GNiagaraPkg = TEXT("/Game/SaoAssets/Effects/VFX/NS_SaoInventoryAbsorb");
	const TCHAR* const GNiagaraObj = TEXT("/Game/SaoAssets/Effects/VFX/NS_SaoInventoryAbsorb.NS_SaoInventoryAbsorb");

	const TCHAR* const GTemplateSysDirectional = TEXT("/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst.DirectionalBurst");
	const TCHAR* const GTemplateEmUpwardMesh = TEXT("/Niagara/DefaultAssets/Templates/Emitters/UpwardMeshBurst.UpwardMeshBurst");

	const TCHAR* const GModStaticMeshLocation = TEXT("/Niagara/Modules/Spawn/Location/StaticMeshLocation.StaticMeshLocation");
	const TCHAR* const GModPointAttraction = TEXT("/Niagara/Modules/Update/Forces/V2/PointAttractionForce.PointAttractionForce");
	const TCHAR* const GModVortexForce = TEXT("/Niagara/Modules/Update/Forces/VortexForce.VortexForce");
	const TCHAR* const GModKillParticles = TEXT("/Niagara/Modules/Update/Lifetime/KillParticles.KillParticles");

	const TCHAR* const GDynRandVec = TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeVector.RandomRangeVector");

	// Blue HDR crystal tint for the absorb swarm (linear; additive on HDR target).
	const FLinearColor GCrystalColor(0.10f, 0.60f, 2.50f, 1.0f);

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
			UE_LOG(LogSaoInventoryBake, Error, TEXT("Failed to save package %s"), *FileName);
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
			UE_LOG(LogSaoInventoryBake, Warning, TEXT("[%s] %s"), StepName, *Err.ToString());
		}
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

	void SetStackHlsl(const FNiagaraExt_StackItemReference& Ref, const FString& Expr, const TCHAR* Tag)
	{
		FNiagaraExt_StackInputValue Val;
		FNiagaraExt_StackInputData_HlslExpression& Hlsl = Val.InitializeAs<FNiagaraExt_StackInputData_HlslExpression>();
		Hlsl.HlslExpression = Expr;
		FNiagaraExternalEditContext Ctx(Ref);
		UNiagaraExternalEditUtilities::SetStackInputData(Ref, Val, Ctx);
		LogContextErrors(Tag, Ctx);
	}

	void SetStackDynamicInput(const FNiagaraExt_StackItemReference& Ref, const TCHAR* DynScriptPath, const TCHAR* Tag)
	{
		UNiagaraScript* DynScript = LoadObject<UNiagaraScript>(nullptr, DynScriptPath);
		if (!DynScript)
		{
			UE_LOG(LogSaoInventoryBake, Warning, TEXT("[%s] DynamicInput not found: %s"), Tag, DynScriptPath);
			return;
		}
		FNiagaraExt_StackInputValue Val;
		FNiagaraExt_StackInputData_DynamicInput& Dyn = Val.InitializeAs<FNiagaraExt_StackInputData_DynamicInput>();
		Dyn.DynamicInputAsset = DynScript;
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
			UE_LOG(LogSaoInventoryBake, Warning, TEXT("[%s] input is not an enum"), Tag);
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
		FString AllEntries;
		for (int32 i = 0; i < CurEnum->Enum->NumEnums() - 1; ++i)
		{
			AllEntries += FString::Printf(TEXT("%s('%s') "),
				*CurEnum->Enum->GetNameByIndex(i).ToString(),
				*CurEnum->Enum->GetDisplayNameTextByIndex(i).ToString());
		}
		UE_LOG(LogSaoInventoryBake, Warning, TEXT("[%s] enum '%s' not found on %s; available: %s"),
			Tag, *ValueSuffix, *CurEnum->Enum->GetName(), *AllEntries);
	}

	void AddModuleAt(UNiagaraSystem* System, FName Emitter, FName Script, FName InsertAfterModule,
		const TCHAR* ModuleAssetPath, const TCHAR* Tag)
	{
		UNiagaraScript* ModScript = LoadObject<UNiagaraScript>(nullptr, ModuleAssetPath);
		if (!ModScript)
		{
			UE_LOG(LogSaoInventoryBake, Warning, TEXT("[%s] Module asset missing: %s"), Tag, ModuleAssetPath);
			return;
		}
		FNiagaraExt_ModuleTopology ModTopo;
		FNiagaraExternalEditContext Ctx(System);
		UNiagaraExternalEditUtilities::AddModule(
			FNiagaraExt_StackItemReference(System, Emitter, Script, InsertAfterModule),
			ModScript, ModTopo, Ctx);
		LogContextErrors(Tag, Ctx);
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

	/**
	 * User.ItemMesh as a Static Mesh Data Interface user parameter.
	 * The runtime overrides the DI instance itself with
	 * UNiagaraFunctionLibrary::OverrideSystemUserVariableStaticMesh(Component, "User.ItemMesh", Mesh),
	 * so the DI must live on the user parameter (not inside the module).
	 */
	void AddUserVarStaticMeshDI(UNiagaraSystem* System, FName Name)
	{
		UClass* DiClass = FindObject<UClass>(nullptr, GStaticMeshDIClassPath);
		if (!DiClass)
		{
			UE_LOG(LogSaoInventoryBake, Error, TEXT("Static Mesh Data Interface class not found: %s"), GStaticMeshDIClassPath);
			return;
		}
		FNiagaraExt_UserVariable Var;
		Var.Name = Name;
		Var.Type = FNiagaraTypeDefinition(DiClass);
		// Registered straight on the exposed (user) parameter store, NOT through
		// UNiagaraExternalEditUtilities::AddUserVariable: the ExternalEdit path pushes a DI
		// value into the parameter store, which Niagara rejects with an Error log
		// ("We do not support setting data interfaces in SetParameter_InternalUseOnly()").
		// AddParameter(bInitialize = true) allocates the DI instance of the right class in the
		// store's DataInterfaces array, which is exactly what the runtime override
		// (OverrideSystemUserVariableStaticMesh) retargets.
		FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
		const FNiagaraVariable DiVar(Var.Type, Name);
		Store.AddParameter(DiVar, /*bInitialize*/ true, /*bTriggerRebind*/ true);
		if (!Store.GetDataInterface(DiVar))
		{
			Store.SetDataInterface(NewObject<UNiagaraDataInterface>(System, DiClass), DiVar);
		}
		System->MarkPackageDirty();
		UE_LOG(LogSaoInventoryBake, Display, TEXT("User param '%s' registered as %s (DI instance: %s)"),
			*Name.ToString(), GStaticMeshDIClassPath,
			Store.GetDataInterface(DiVar) ? TEXT("yes") : TEXT("NO"));
	}
/** Fallback crystal material: used only when M_SaoDeathShard is absent. Blue additive, Particles.Color driven. */
	UMaterial* BakeFallbackCrystalMaterial(bool bReset)
	{
		if (bReset)
		{
			DeletePackageIfExists(GMatCrystalPkg);
		}
		UPackage* Pkg = CreatePackage(GMatCrystalPkg);
		if (!Pkg)
		{
			return nullptr;
		}
		Pkg->FullyLoad();
		UMaterial* Mat = FindObject<UMaterial>(Pkg, TEXT("M_SaoInventoryCrystal"));
		if (!Mat)
		{
			Mat = NewObject<UMaterial>(Pkg, FName(TEXT("M_SaoInventoryCrystal")), RF_Public | RF_Standalone);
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

		auto* ParticleColor = Cast<UMaterialExpressionParticleColor>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionParticleColor::StaticClass(), -420, -220));
		auto* VertexColor = Cast<UMaterialExpressionVertexColor>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionVertexColor::StaticClass(), -420, -380));
		auto* ColorMul = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -200, -280));
		auto* Intensity = Cast<UMaterialExpressionScalarParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionScalarParameter::StaticClass(), -200, -100));
		Intensity->ParameterName = FName(TEXT("CrystalIntensity"));
		Intensity->DefaultValue = 3.4f;
		auto* FinalEmissive = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), 80, -200));
		auto* OpacityMul = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionMultiply::StaticClass(), -140, 120));
		auto* FinalOpacity = Cast<UMaterialExpressionClamp>(
			UMaterialEditingLibrary::CreateMaterialExpression(Mat, UMaterialExpressionClamp::StaticClass(), 80, 120));

		if (!UMaterialEditingLibrary::ConnectMaterialExpressions(ParticleColor, TEXT(""), ColorMul, TEXT("A")))
		{
			UE_LOG(LogSaoInventoryBake, Error, TEXT("[Mat] color A connect failed"));
		}
		UMaterialEditingLibrary::ConnectMaterialExpressions(VertexColor, TEXT(""), ColorMul, TEXT("B"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(ColorMul, TEXT(""), FinalEmissive, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Intensity, TEXT(""), FinalEmissive, TEXT("B"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(ParticleColor, TEXT("A"), OpacityMul, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(VertexColor, TEXT("A"), OpacityMul, TEXT("B"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(OpacityMul, TEXT(""), FinalOpacity, TEXT(""));
		UMaterialEditingLibrary::ConnectMaterialProperty(FinalEmissive, TEXT(""), MP_EmissiveColor);
		UMaterialEditingLibrary::ConnectMaterialProperty(FinalOpacity, TEXT(""), MP_Opacity);

		Mat->PostEditChange();
		UMaterialEditingLibrary::RecompileMaterial(Mat);
		return SaveAssetPackage(Mat) ? Mat : nullptr;
	}

	void DumpScriptStack(UNiagaraSystem* System, FName EmitterName, const FNiagaraExt_ScriptStackTopology& Stack)
	{
		if (Stack.Modules.IsEmpty())
		{
			return;
		}
		UE_LOG(LogSaoInventoryBake, Display, TEXT("  [%s / %s] modules=%d"),
			*EmitterName.ToString(), *Stack.ScriptName.ToString(), Stack.Modules.Num());
		for (const FNiagaraExt_ModuleTopology& Mod : Stack.Modules)
		{
			UE_LOG(LogSaoInventoryBake, Display, TEXT("    Module '%s' enabled=%d"),
				*Mod.ModuleName.ToString(), Mod.Enabled ? 1 : 0);
		}
	}

	void DumpSystem(UNiagaraSystem* Sys, const TCHAR* Label)
	{
		if (!Sys)
		{
			return;
		}
		UE_LOG(LogSaoInventoryBake, Display, TEXT("====== DUMP %s ======"), Label);
		FNiagaraExternalEditContext Ctx(Sys);
		FNiagaraExt_UserVariables UVars;
		UNiagaraExternalEditUtilities::GetUserVariables(Sys, UVars, Ctx);
		for (const FNiagaraExt_UserVariable& V : UVars.UserVariables)
		{
			UE_LOG(LogSaoInventoryBake, Display, TEXT("  UserVar '%s' (%s)"),
				*V.Name.ToString(), *V.Type.GetName());
		}
		FNiagaraExt_SystemSummary Summary;
		UNiagaraExternalEditUtilities::GetSystemSummary(Sys, Summary, Ctx);
		for (const FNiagaraExt_EmitterSummary& Em : Summary.Emitters)
		{
			FNiagaraExt_StackItemReference EmRef(Sys, Em.EmitterName);
			FNiagaraExternalEditContext EmCtx(Sys);
			FNiagaraExt_EmitterTopology Topo;
			UNiagaraExternalEditUtilities::GetEmitterTopology(EmRef, Topo, EmCtx);
			UE_LOG(LogSaoInventoryBake, Display, TEXT("  Emitter '%s'"), *Em.EmitterName.ToString());
			DumpScriptStack(Sys, Em.EmitterName, Topo.EmitterUpdateScript);
			DumpScriptStack(Sys, Em.EmitterName, Topo.ParticleSpawnScript);
			DumpScriptStack(Sys, Em.EmitterName, Topo.ParticleUpdateScript);
		}
	}

	/**
	 * NS_SaoInventoryAbsorb:
	 *   * InventoryAbsorb: кристаллы SM_SaoDeathShard рождаются на поверхности предмета
	 *     (StaticMeshLocation + User.ItemMesh DI), стоят ~0.12 c, затем их засасывает
	 *     в User.AttractorPosition (PointAttractionForce + VortexForce), с уменьшением
	 *     масштаба и затуханием; пожизненный Kill по User.Duration.
	 */
	bool BakeInventorySystem(UStaticMesh* ShardMesh, UMaterialInterface* CrystalMat, bool bReset)
	{
		if (bReset)
		{
			DeletePackageIfExists(GNiagaraPkg);
		}

		UNiagaraSystem* TemplateSys = LoadObject<UNiagaraSystem>(nullptr, GTemplateSysDirectional);
		UNiagaraEmitter* MeshEmTemplate = LoadObject<UNiagaraEmitter>(nullptr, GTemplateEmUpwardMesh);
		if (!TemplateSys || !MeshEmTemplate)
		{
			UE_LOG(LogSaoInventoryBake, Error, TEXT("Niagara templates missing for InventoryAbsorb"));
			return false;
		}

		UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, GNiagaraObj);
		if (!System)
		{
			FNiagaraExternalEditContext CreateCtx;
			System = UNiagaraExternalEditUtilities::CreateNiagaraSystem(GNiagaraName, GEffectsFolder, TemplateSys, CreateCtx);
			LogContextErrors(TEXT("CreateNiagaraSystem.Inventory"), CreateCtx);
		}
		if (!System)
		{
			return false;
		}

		{
			FNiagaraExternalEditContext RemCtx(System);
			UNiagaraExternalEditUtilities::RemoveEmitter(
				FNiagaraExt_StackItemReference(System, FName(TEXT("DirectionalBurst"))), RemCtx);
			UNiagaraExternalEditUtilities::RemoveEmitter(
				FNiagaraExt_StackItemReference(System, FName(TEXT("LocationBasedRibbon"))), RemCtx);
			LogContextErrors(TEXT("Inventory.RemoveTemplateEmitters"), RemCtx);
		}

		const FName EAbsorb(TEXT("InventoryAbsorb"));
		{
			FNiagaraExternalEditContext AddCtx(System);
			FNiagaraExt_EmitterTopology Topo;
			UNiagaraExternalEditUtilities::AddEmitter(MeshEmTemplate, EAbsorb, Topo, AddCtx);
			LogContextErrors(TEXT("Inventory.AddEmitter"), AddCtx);
		}

		// User parameter contract shared with USaoInventoryAbsorbEffectComponent.
		AddUserVarStaticMeshDI(System, TEXT("User.ItemMesh"));
		AddUserVarVec3(System, TEXT("User.AttractorPosition"), FVector3f::ZeroVector);
		AddUserVarFloat(System, TEXT("User.Duration"), 1.0f);
		AddUserVarInt(System, TEXT("User.ParticleCount"), 1100);
		AddUserVarFloat(System, TEXT("User.ShardSize"), 0.9f);

		const FName SEmUpd(TEXT("EmitterUpdateScript"));
		const FName SPaSpn(TEXT("ParticleSpawnScript"));
		const FName SPaUpd(TEXT("ParticleUpdateScript"));

		// ---- Emitter update: one shot burst sized by User.ParticleCount ----
		SetStackEnumBySuffix(MakeInputRef(System, EAbsorb, SEmUpd, TEXT("EmitterState"), { TEXT("Life Cycle Mode") }),
			TEXT("Self"), TEXT("Inv.LifeCycle"));
		SetStackEnumBySuffix(MakeInputRef(System, EAbsorb, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Behavior") }),
			TEXT("Once"), TEXT("Inv.Loop"));
		SetStackLinked(MakeInputRef(System, EAbsorb, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Duration") }),
			TEXT("User.Duration"), FNiagaraTypeDefinition::GetFloatDef(), TEXT("Inv.LoopDuration"));
		SetStackLinked(MakeInputRef(System, EAbsorb, SEmUpd, TEXT("SpawnBurst_Instantaneous"), { TEXT("Spawn Count") }),
			TEXT("User.ParticleCount"), FNiagaraTypeDefinition::GetIntDef(), TEXT("Inv.SpawnCount"));

		// ---- Particle spawn: surface sampling from User.ItemMesh ----
		{
			FNiagaraExternalEditContext ModCtx(System);
			UNiagaraExternalEditUtilities::SetModuleEnabled(
				FNiagaraExt_StackItemReference(System, EAbsorb, SPaSpn, TEXT("AddVelocity")), false, ModCtx);
			LogContextErrors(TEXT("Inv.DisableAddVelocity"), ModCtx);
		}
		AddModuleAt(System, EAbsorb, SPaSpn, TEXT("InitializeParticle"), GModStaticMeshLocation, TEXT("Inv.AddStaticMeshLocation"));

		// Lifetime pinned to User.Duration so the attract phase always ends inside one shot.
		SetStackEnumBySuffix(MakeInputRef(System, EAbsorb, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Mode") }),
			TEXT("Random"), TEXT("Inv.LifeMode"));
		SetStackLinked(MakeInputRef(System, EAbsorb, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Min") }),
			TEXT("User.Duration"), FNiagaraTypeDefinition::GetFloatDef(), TEXT("Inv.LifeMin"));
		SetStackLinked(MakeInputRef(System, EAbsorb, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Max") }),
			TEXT("User.Duration"), FNiagaraTypeDefinition::GetFloatDef(), TEXT("Inv.LifeMax"));

		SetStackEnumBySuffix(MakeInputRef(System, EAbsorb, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color Mode") }),
			TEXT("Direct Set"), TEXT("Inv.ColorMode"));
		SetStackHlsl(MakeInputRef(System, EAbsorb, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color") }),
			TEXT("float4(0.10, 0.60, 2.50, 1.0)"), TEXT("Inv.Color"));

		// SM_SaoDeathShard is ~10 cm long on Z, so uniform scale = ShardSize / 10.
		// "Random Uniform" is the mode that actually exposes the uniform scale inputs.
		SetStackEnumBySuffix(MakeInputRef(System, EAbsorb, SPaSpn, TEXT("InitializeParticle"), { TEXT("Mesh Scale Mode") }),
			TEXT("Random Uniform"), TEXT("Inv.ScaleMode"));
		SetStackHlsl(MakeInputRef(System, EAbsorb, SPaSpn, TEXT("InitializeParticle"), { TEXT("Mesh Uniform Scale Min") }),
			TEXT("max(0.02, User.ShardSize * 0.1)"), TEXT("Inv.ScaleMin"));
		SetStackHlsl(MakeInputRef(System, EAbsorb, SPaSpn, TEXT("InitializeParticle"), { TEXT("Mesh Uniform Scale Max") }),
			TEXT("max(0.02, User.ShardSize * 0.1)"), TEXT("Inv.ScaleMax"));

		// The module must read the user parameter DI, never a locally embedded mesh.
		UClass* DiClass = FindObject<UClass>(nullptr, GStaticMeshDIClassPath);
		if (!DiClass)
		{
			UE_LOG(LogSaoInventoryBake, Error, TEXT("Static Mesh DI class missing, cannot bind: %s"), GStaticMeshDIClassPath);
			return false;
		}
		SetStackLinked(MakeInputRef(System, EAbsorb, SPaSpn, TEXT("StaticMeshLocation"), { TEXT("Static Mesh") }),
			TEXT("User.ItemMesh"), FNiagaraTypeDefinition(DiClass), TEXT("Inv.StaticMeshDI"));
		SetStackEnumBySuffix(MakeInputRef(System, EAbsorb, SPaSpn, TEXT("StaticMeshLocation"), { TEXT("Mesh Sampling Type") }),
			TEXT("Triangles"), TEXT("Inv.SamplingType"));
		// "Destination Space" is a static switch (not an enum); it stays on Simulation,
		// which is what a local-space emitter needs.
		SetStackLocal(MakeInputRef(System, EAbsorb, SPaSpn, TEXT("StaticMeshLocation"), { TEXT("Write To Particle Position") }),
			FNiagaraBool{ true }, TEXT("Inv.WriteParticlePosition"));

		// ---- Particle update: hold ~0.12 s, then suck into User.AttractorPosition ----
		AddModuleAt(System, EAbsorb, SPaUpd, TEXT("GravityForce"), GModPointAttraction, TEXT("Inv.AddPointAttraction"));
		AddModuleAt(System, EAbsorb, SPaUpd, TEXT("PointAttractionForce"), GModVortexForce, TEXT("Inv.AddVortex"));
		AddModuleAt(System, EAbsorb, SPaUpd, TEXT("VortexForce"), GModKillParticles, TEXT("Inv.AddKill"));

		SetStackLocalVec3(MakeInputRef(System, EAbsorb, SPaUpd, TEXT("GravityForce"), { TEXT("Gravity") }),
			FVector3f::ZeroVector, TEXT("Inv.Gravity"));
		SetStackLocal(MakeInputRef(System, EAbsorb, SPaUpd, TEXT("Drag"), { TEXT("Drag") }),
			FNiagaraFloat{ 1.2f }, TEXT("Inv.Drag"));

		SetStackLinked(MakeInputRef(System, EAbsorb, SPaUpd, TEXT("PointAttractionForce"), { TEXT("Attractor Position") }),
			TEXT("User.AttractorPosition"), FNiagaraTypeDefinition::GetVec3Def(), TEXT("Inv.AttractorPos"));
		SetStackHlsl(MakeInputRef(System, EAbsorb, SPaUpd, TEXT("PointAttractionForce"), { TEXT("Attraction Strength") }),
			TEXT("saturate((Particles.NormalizedAge - 0.22 / max(User.Duration, 0.25)) * 6.0) * 1600.0"),
			TEXT("Inv.AttractionStrength"));
		SetStackLocal(MakeInputRef(System, EAbsorb, SPaUpd, TEXT("PointAttractionForce"), { TEXT("Falloff Exponent") }),
			FNiagaraFloat{ 1.0f }, TEXT("Inv.FalloffExp"));
		SetStackLocal(MakeInputRef(System, EAbsorb, SPaUpd, TEXT("PointAttractionForce"), { TEXT("Attraction Radius") }),
			FNiagaraFloat{ 4000.0f }, TEXT("Inv.AttractionRadius"));

		// Swirl around the attractor: fails soft (warning only) if the input type differs.
		SetStackLinked(MakeInputRef(System, EAbsorb, SPaUpd, TEXT("VortexForce"), { TEXT("Vortex Origin") }),
			TEXT("User.AttractorPosition"), FNiagaraTypeDefinition::GetVec3Def(), TEXT("Inv.VortexOrigin"));
		SetStackLocalVec3(MakeInputRef(System, EAbsorb, SPaUpd, TEXT("VortexForce"), { TEXT("Vortex Axis") }),
			FVector3f(0.0f, 0.0f, 1.0f), TEXT("Inv.VortexAxis"));
		SetStackHlsl(MakeInputRef(System, EAbsorb, SPaUpd, TEXT("VortexForce"), { TEXT("Vortex Force Amount") }),
			TEXT("saturate((Particles.NormalizedAge - 0.22 / max(User.Duration, 0.25)) * 4.0) * 900.0"),
			TEXT("Inv.VortexAmount"));

		SetStackHlsl(MakeInputRef(System, EAbsorb, SPaUpd, TEXT("ScaleMeshSize"), { TEXT("Scale Factor") }),
			TEXT("User.ShardSize * 0.1 * saturate(1.0 - (Particles.NormalizedAge - 0.35) / 0.65)"),
			TEXT("Inv.ScaleFactor"));
		SetStackHlsl(MakeInputRef(System, EAbsorb, SPaUpd, TEXT("ScaleColor"), { TEXT("Scale Alpha") }),
			TEXT("Particles.NormalizedAge < 0.55 ? 1.0 : saturate(1.0 - (Particles.NormalizedAge - 0.55) / 0.45)"),
			TEXT("Inv.FadeAlpha"));

		// ---- Local space + mesh renderer ----
		for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			FVersionedNiagaraEmitterData* EmData = Handle.GetEmitterData();
			if (!EmData)
			{
				continue;
			}
			System->Modify();
			EmData->bLocalSpace = true;
			// GPU sim: the Static Mesh DI has no bAllowCPUAccess requirement on the target
			// mesh here, so arbitrary inventory item meshes can be sampled without editing them.
			EmData->SimTarget = ENiagaraSimTarget::GPUComputeSim;
			if (Handle.GetName() != EAbsorb)
			{
				continue;
			}
			for (UNiagaraRendererProperties* Rend : EmData->GetRenderers())
			{
				UNiagaraMeshRendererProperties* MeshProps = Cast<UNiagaraMeshRendererProperties>(Rend);
				if (!MeshProps)
				{
					continue;
				}
				MeshProps->Modify();
				MeshProps->Meshes.Reset();
				FNiagaraMeshRendererMeshProperties& Entry = MeshProps->Meshes.AddDefaulted_GetRef();
				Entry.Mesh = ShardMesh;
				Entry.Scale = FVector::OneVector;
				MeshProps->FacingMode = ENiagaraMeshFacingMode::Default;
				MeshProps->bOverrideMaterials = true;
				MeshProps->OverrideMaterials.Reset();
				FNiagaraMeshMaterialOverride& MatOvr = MeshProps->OverrideMaterials.AddDefaulted_GetRef();
				MatOvr.ExplicitMat = CrystalMat;
				MeshProps->MaterialParameters.AttributeBindings.Reset();
				MeshProps->bCastShadows = false;
				MeshProps->PostEditChange();
			}
		}

		// ---- Compile, verify, save ----
		System->RequestCompile(false);
		System->WaitForCompilationComplete(true, true);
		{
			FNiagaraExternalEditContext DiagCtx(System);
			FNiagaraExt_SystemCompileState CompileState;
			UNiagaraExternalEditUtilities::GetSystemCompileState(System, CompileState, DiagCtx);
			LogContextErrors(TEXT("Inv.Compile"), DiagCtx);
			UE_LOG(LogSaoInventoryBake, Display, TEXT("[NS_SaoInventoryAbsorb] agg=%d errors=%d warnings=%d scripts=%d"),
				static_cast<int32>(CompileState.AggregateStatus), CompileState.bHasErrors ? 1 : 0,
				CompileState.bHasWarnings ? 1 : 0, CompileState.Scripts.Num());
			for (const FNiagaraExt_ScriptCompileInfo& Sc : CompileState.Scripts)
			{
				if (!Sc.ErrorSummary.IsEmpty())
				{
					UE_LOG(LogSaoInventoryBake, Warning, TEXT("  Script [%s / %s] err=%s"),
						*Sc.EmitterName.ToString(), *Sc.ScriptName.ToString(), *Sc.ErrorSummary);
				}
			}
			if (CompileState.bHasErrors)
			{
				UE_LOG(LogSaoInventoryBake, Error, TEXT("NS_SaoInventoryAbsorb compiled with errors; not saving"));
				return false;
			}
		}
		if (System->HasOutstandingCompilationRequests())
		{
			System->WaitForCompilationComplete(true, true);
		}

		if (!SaveAssetPackage(System))
		{
			return false;
		}
		UE_LOG(LogSaoInventoryBake, Display, TEXT("Saved Niagara asset: %s"), GNiagaraPkg);
		return true;
	}
} // namespace
} // namespace SaoInventoryVfxBake

int32 USaoInventoryVfxBakeCommandlet::Main(const FString& Params)
{
	using namespace SaoInventoryVfxBake;

	FModuleManager::Get().LoadModuleChecked(TEXT("NiagaraEditor"));

	const bool bReset = FParse::Param(*Params, TEXT("Reset"));

	if (FParse::Param(*Params, TEXT("DumpOnly")))
	{
		DumpSystem(LoadObject<UNiagaraSystem>(nullptr, GNiagaraObj), TEXT("NS_SaoInventoryAbsorb"));
		return 0;
	}

	UStaticMesh* ShardMesh = LoadObject<UStaticMesh>(nullptr, GMeshShardObj);
	if (!ShardMesh)
	{
		UE_LOG(LogSaoInventoryBake, Error, TEXT("Missing mesh: %s"), GMeshShardObj);
		return 1;
	}

	// M_SaoDeathShard already drives Particles.Color; only fall back when it is absent.
	UMaterialInterface* CrystalMat = LoadObject<UMaterialInterface>(nullptr, GMatShardObj);
	if (!CrystalMat)
	{
		UE_LOG(LogSaoInventoryBake, Warning, TEXT("M_SaoDeathShard missing, baking %s"), GMatCrystalPkg);
		CrystalMat = BakeFallbackCrystalMaterial(bReset);
	}
	if (!CrystalMat)
	{
		UE_LOG(LogSaoInventoryBake, Error, TEXT("No usable crystal material"));
		return 2;
	}

	if (!BakeInventorySystem(ShardMesh, CrystalMat, bReset))
	{
		UE_LOG(LogSaoInventoryBake, Error, TEXT("Failed to bake NS_SaoInventoryAbsorb"));
		return 3;
	}

	return 0;
}
#else
int32 USaoInventoryVfxBakeCommandlet::Main(const FString&)
{
	return 0;
}
#endif