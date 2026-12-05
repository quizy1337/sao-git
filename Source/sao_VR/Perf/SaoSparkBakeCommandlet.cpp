// Copyright Epic Games, Inc. All Rights Reserved.

#include "SaoSparkBakeCommandlet.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "NiagaraDataInterfaceCurve.h"
#include "NiagaraEditorModule.h"
#include "NiagaraExternalSystemEditorUtilities.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoSparkBake, Log, All);

// Named namespace outside the anonymous one: identical helper names in several
// commandlets otherwise collide in one unity TU (C2084/C2373/C2995).
namespace SaoSparkBake
{
namespace
{
	const TCHAR* GTemplateBurstPath = TEXT("/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst.DirectionalBurst");
	const TCHAR* GTargetAssetFolder = TEXT("/Game/SaoAssets/Combat/VFX");
	const TCHAR* GTargetAssetName = TEXT("NS_SaoSparks");
	const TCHAR* GTargetPackageName = TEXT("/Game/SaoAssets/Combat/VFX/NS_SaoSparks");
	const TCHAR* GTargetObjectPath = TEXT("/Game/SaoAssets/Combat/VFX/NS_SaoSparks.NS_SaoSparks");

	FString DescribeInputValue(const FNiagaraExt_StackInputValue& Val)
	{
		if (!Val.IsValid())
		{
			return TEXT("<invalid>");
		}
		if (const FNiagaraFloat* F = Val.GetPtr<FNiagaraFloat>())
		{
			return FString::Printf(TEXT("float(%.3f)"), F->Value);
		}
		if (const FNiagaraInt32* I = Val.GetPtr<FNiagaraInt32>())
		{
			return FString::Printf(TEXT("int32(%d)"), I->Value);
		}
		if (const FNiagaraBool* B = Val.GetPtr<FNiagaraBool>())
		{
			return FString::Printf(TEXT("bool(%d)"), B->GetValue() ? 1 : 0);
		}
		if (Val.GetScriptStruct() == FNiagaraTypeDefinition::GetVec3Def().GetScriptStruct())
		{
			const FVector3f* V3 = reinterpret_cast<const FVector3f*>(Val.GetMemory());
			return FString::Printf(TEXT("vec3(%.2f, %.2f, %.2f)"), V3->X, V3->Y, V3->Z);
		}
		if (Val.GetScriptStruct() == FNiagaraTypeDefinition::GetVec2Def().GetScriptStruct())
		{
			const FVector2f* V2 = reinterpret_cast<const FVector2f*>(Val.GetMemory());
			return FString::Printf(TEXT("vec2(%.2f, %.2f)"), V2->X, V2->Y);
		}
		if (const FLinearColor* C = Val.GetPtr<FLinearColor>())
		{
			return FString::Printf(TEXT("color(%.2f, %.2f, %.2f, %.2f)"), C->R, C->G, C->B, C->A);
		}
		if (const FNiagaraExt_StackInputData_Enum* E = Val.GetPtr<FNiagaraExt_StackInputData_Enum>())
		{
			return FString::Printf(TEXT("enum(%s::%s)"),
				E->Enum ? *E->Enum->GetName() : TEXT("?"), *E->EnumName.ToString());
		}
		if (const FNiagaraExt_StackInputData_Linked* L = Val.GetPtr<FNiagaraExt_StackInputData_Linked>())
		{
			return FString::Printf(TEXT("linked(%s)"), *L->LinkedVariable.Name.ToString());
		}
		if (const FNiagaraExt_StackInputData_DynamicInput* D = Val.GetPtr<FNiagaraExt_StackInputData_DynamicInput>())
		{
			return FString::Printf(TEXT("dynamic(%s)"), *GetNameSafe(D->DynamicInputAsset));
		}
		if (const FNiagaraExt_StackInputData_DataInterface* DI = Val.GetPtr<FNiagaraExt_StackInputData_DataInterface>())
		{
			return FString::Printf(TEXT("DI(%s)"), *DI->PropertyValues.Left(120));
		}
		if (const FNiagaraExt_StackInputData_HlslExpression* H = Val.GetPtr<FNiagaraExt_StackInputData_HlslExpression>())
		{
			return FString::Printf(TEXT("hlsl(%s)"), *H->HlslExpression);
		}
		return Val.GetScriptStruct() ? Val.GetScriptStruct()->GetName() : TEXT("<other>");
	}

	void DumpDynamicChain(const FNiagaraExt_StackItemReference& InputRef, const FString& Prefix)
	{
		FNiagaraExternalEditContext Ctx(InputRef);
		FNiagaraExt_DynamicInputChainRef ChainRef;
		UNiagaraExternalEditUtilities::GetDynamicInputChain(InputRef, ChainRef, Ctx);
		if (Ctx.HasErrors())
		{
			return;
		}
		const FNiagaraExt_DynamicInputChain& Chain = ChainRef.Get();
		for (const FNiagaraExt_DynamicInputChainRef& ChildRef : Chain.Inputs)
		{
			const FNiagaraExt_DynamicInputChain& Child = ChildRef.Get();
			if (!Child.bIsVisible)
			{
				continue;
			}
			UE_LOG(LogSaoSparkBake, Display, TEXT("%s  -> child '%s' (edit=%d) = %s"),
				*Prefix, *Child.Name.ToString(), Child.bIsEditable ? 1 : 0, *DescribeInputValue(Child.Value));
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
		UE_LOG(LogSaoSparkBake, Display, TEXT("  [%s / %s] modules=%d"),
			*EmitterName.ToString(), *Stack.ScriptName.ToString(), Stack.Modules.Num());
		for (const FNiagaraExt_ModuleTopology& Mod : Stack.Modules)
		{
			UE_LOG(LogSaoSparkBake, Display, TEXT("    Module '%s' enabled=%d"), *Mod.ModuleName.ToString(), Mod.Enabled ? 1 : 0);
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
				UE_LOG(LogSaoSparkBake, Display, TEXT("      Input '%s' (type=%s edit=%d sw=%d dyn=%d) = %s"),
					*Inp.Name.ToString(), *Inp.Type.GetName(),
					Inp.bIsEditable ? 1 : 0, Inp.bIsStaticSwitch ? 1 : 0, Inp.bIsDynamic ? 1 : 0,
					*DescribeInputValue(Val));
				if (Inp.bIsDynamic)
				{
					DumpDynamicChain(Ref, TEXT("      "));
				}
			}
		}
	}

	void LogContextErrors(const TCHAR* StepName, const FNiagaraExternalEditContext& Ctx)
	{
		for (const FText& Err : Ctx.Errors)
		{
			UE_LOG(LogSaoSparkBake, Warning, TEXT("[%s] %s"), StepName, *Err.ToString());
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
			UE_LOG(LogSaoSparkBake, Warning, TEXT("[%s] input is not an enum"), Tag);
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
		UE_LOG(LogSaoSparkBake, Warning, TEXT("[%s] enum '%s' not found on %s; available: %s"),
			Tag, *ValueSuffix, *CurEnum->Enum->GetName(), *AllEntries);
	}
} // namespace
} // namespace SaoSparkBake

int32 USaoSparkBakeCommandlet::Main(const FString& Params)
{
	using namespace SaoSparkBake;

	FModuleManager::Get().LoadModuleChecked(TEXT("NiagaraEditor"));

	const bool bDumpOnly = FParse::Param(*Params, TEXT("DumpOnly"));
	const bool bReset = FParse::Param(*Params, TEXT("Reset"));

	if (bReset)
	{
		const FString ExistingFile = FPackageName::LongPackageNameToFilename(
			GTargetPackageName, FPackageName::GetAssetPackageExtension());
		if (IFileManager::Get().FileExists(*ExistingFile))
		{
			IFileManager::Get().Delete(*ExistingFile);
		}
	}

	UNiagaraSystem* Template = LoadObject<UNiagaraSystem>(nullptr, GTemplateBurstPath);
	if (!Template)
	{
		UE_LOG(LogSaoSparkBake, Error, TEXT("Template not found: %s"), GTemplateBurstPath);
		return 1;
	}

	auto DumpSystem = [](UNiagaraSystem* Sys, const TCHAR* Label)
	{
		UE_LOG(LogSaoSparkBake, Display, TEXT("====== DUMP %s ======"), Label);
		{
			FNiagaraExt_StackItemReference SysSpawnRef(Sys, NAME_None, TEXT("SystemSpawnScript"));
			FNiagaraExternalEditContext SysCtx(Sys);
			FNiagaraExt_ScriptStackTopology SysSpawnTopo;
			UNiagaraExternalEditUtilities::GetScriptStackTopology(SysSpawnRef, SysSpawnTopo, SysCtx);
			DumpScriptStack(Sys, NAME_None, SysSpawnTopo);

			FNiagaraExt_StackItemReference SysUpdRef(Sys, NAME_None, TEXT("SystemUpdateScript"));
			FNiagaraExt_ScriptStackTopology SysUpdTopo;
			UNiagaraExternalEditUtilities::GetScriptStackTopology(SysUpdRef, SysUpdTopo, SysCtx);
			DumpScriptStack(Sys, NAME_None, SysUpdTopo);
		}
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
	};

	if (bDumpOnly)
	{
		DumpSystem(Template, TEXT("TEMPLATE DirectionalBurst"));
		return 0;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, GTargetObjectPath);
	if (!System)
	{
		FNiagaraExternalEditContext CreateCtx;
		System = UNiagaraExternalEditUtilities::CreateNiagaraSystem(GTargetAssetName, GTargetAssetFolder, Template, CreateCtx);
		LogContextErrors(TEXT("CreateNiagaraSystem"), CreateCtx);
	}
	if (!System)
	{
		UE_LOG(LogSaoSparkBake, Error, TEXT("Failed to create or load %s"), GTargetObjectPath);
		return 2;
	}

	DumpSystem(System, TEXT("BEFORE EDIT"));

	// Пользовательские параметры для управления из ASaoSparkBurst.
	AddUserVarInt(System, TEXT("User.SpawnCount"), 22);
	AddUserVarFloat(System, TEXT("User.SparkSpeed"), 620.0f);
	AddUserVarFloat(System, TEXT("User.SparkLifetime"), 0.44f);
	AddUserVarColor(System, TEXT("User.SparkColor"), FLinearColor(18.0f, 6.0f, 0.8f, 1.0f));

	const FName EBurst(TEXT("DirectionalBurst"));
	const FName ERibbon(TEXT("LocationBasedRibbon"));
	const FName SEmUpd(TEXT("EmitterUpdateScript"));
	const FName SPaSpn(TEXT("ParticleSpawnScript"));
	const FName SPaUpd(TEXT("ParticleUpdateScript"));

	// 1. Одноразовый жизненный цикл эмиттеров: по завершении взрыва компонент сам останавливается -> Destroy().
	SetStackEnumBySuffix(MakeInputRef(System, EBurst, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Behavior") }),
		TEXT("Once"), TEXT("Burst.LoopBehavior"));
	SetStackEnumBySuffix(MakeInputRef(System, ERibbon, SEmUpd, TEXT("EmitterState"), { TEXT("Loop Behavior") }),
		TEXT("Once"), TEXT("Ribbon.LoopBehavior"));

	// 2. Количество частиц в залпе из User.SpawnCount.
	SetStackLinked(MakeInputRef(System, EBurst, SEmUpd, TEXT("SpawnBurst_Instantaneous"), { TEXT("Spawn Count") }),
		TEXT("User.SpawnCount"), FNiagaraTypeDefinition::GetIntDef(), TEXT("Burst.SpawnCount"));

	// 3. Цвет искр (горячий оранжево-золотой HDR) и размер/время жизни.
	SetStackEnumBySuffix(MakeInputRef(System, EBurst, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color Mode") }),
		TEXT("Direct Set"), TEXT("Init.ColorMode"));
	SetStackLinked(MakeInputRef(System, EBurst, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color") }),
		TEXT("User.SparkColor"), FNiagaraTypeDefinition::GetColorDef(), TEXT("Init.Color"));
	SetStackLocal(MakeInputRef(System, EBurst, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Max") }),
		FNiagaraFloat{ 0.44f }, TEXT("Init.LifeMax"));
	SetStackLinked(MakeInputRef(System, EBurst, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Max") }),
		TEXT("User.SparkLifetime"), FNiagaraTypeDefinition::GetFloatDef(), TEXT("Init.LifeMaxLink"));
	SetStackLocal(MakeInputRef(System, EBurst, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime Min") }),
		FNiagaraFloat{ 0.22f }, TEXT("Init.LifeMin"));

	// 4. Конус разлёта вдоль локальной +X (нормаль отскока передаётся через вращение актёра).
	SetStackEnumBySuffix(MakeInputRef(System, EBurst, SPaSpn, TEXT("AddVelocityInCone"), { TEXT("Cone Axis Coordinate Space") }),
		TEXT("Local"), TEXT("Vel.CoordSpace"));
	SetStackLocalVec3(MakeInputRef(System, EBurst, SPaSpn, TEXT("AddVelocityInCone"), { TEXT("Cone Axis") }),
		FVector3f(1.0f, 0.0f, 0.0f), TEXT("Vel.ConeAxis"));
	SetStackLocal(MakeInputRef(System, EBurst, SPaSpn, TEXT("AddVelocityInCone"), { TEXT("Cone Angle") }),
		FNiagaraFloat{ 72.0f }, TEXT("Vel.ConeAngle"));
	SetStackLinked(MakeInputRef(System, EBurst, SPaSpn, TEXT("AddVelocityInCone"), { TEXT("Velocity Strength"), TEXT("Maximum") }),
		TEXT("User.SparkSpeed"), FNiagaraTypeDefinition::GetFloatDef(), TEXT("Vel.SpeedMax"));

	// 5. Гравитация, размер искр (тонкие штрихи) и частота шлейфа.
	SetStackLocalVec3(MakeInputRef(System, EBurst, SPaUpd, TEXT("GravityForce"), { TEXT("Gravity") }),
		FVector3f(0.0f, 0.0f, -980.0f), TEXT("Gravity"));
	SetStackLocalVec2(MakeInputRef(System, EBurst, SPaSpn, TEXT("InitializeParticle"), { TEXT("Sprite Size Min") }),
		FVector2f(1.3f, 4.5f), TEXT("Init.SpriteSizeMin"));
	SetStackLocalVec2(MakeInputRef(System, EBurst, SPaSpn, TEXT("InitializeParticle"), { TEXT("Sprite Size Max") }),
		FVector2f(2.2f, 10.0f), TEXT("Init.SpriteSizeMax"));
	SetStackLocal(MakeInputRef(System, EBurst, SPaUpd, TEXT("GenerateLocationEvent"), { TEXT("Event Send Rate") }),
		FNiagaraFloat{ 60.0f }, TEXT("Event.Rate"));

	// 6. Тёплый оранжевый цвет коротких ленточных хвостов за искрами.
	SetStackLocal(MakeInputRef(System, ERibbon, SPaSpn, TEXT("InitializeParticle"), { TEXT("Color") }),
		FLinearColor(12.0f, 4.0f, 0.4f, 1.0f), TEXT("Ribbon.Color"));
	SetStackLocal(MakeInputRef(System, ERibbon, SPaSpn, TEXT("InitializeParticle"), { TEXT("Lifetime") }),
		FNiagaraFloat{ 0.09f }, TEXT("Ribbon.Life"));
	SetStackEnumBySuffix(MakeInputRef(System, ERibbon, SPaSpn, TEXT("InitializeParticle"), { TEXT("Ribbon Width Mode") }),
		TEXT("Direct Set"), TEXT("Ribbon.WidthMode"));
	SetStackLocal(MakeInputRef(System, ERibbon, SPaSpn, TEXT("InitializeParticle"), { TEXT("Ribbon Width") }),
		FNiagaraFloat{ 1.8f }, TEXT("Ribbon.Width"));

	// 7. Ориентируем спрайты вдоль вектора скорости, чтобы быстрые искры вытягивались в штрихи.
	{
		FNiagaraExt_StackItemReference SpriteRendRef(System, EBurst);
		SpriteRendRef.RendererIndex = 0;
		FNiagaraExt_RendererData RData;
		RData.PropertyValues = TEXT("{\"Alignment\":\"VelocityAligned\"}");
		FNiagaraExternalEditContext RCtx(SpriteRendRef);
		UNiagaraExternalEditUtilities::SetRendererData(SpriteRendRef, RData, RCtx);
		LogContextErrors(TEXT("SpriteRenderer.Alignment"), RCtx);
	}

	System->RequestCompile(false);
	System->WaitForCompilationComplete(true, true);

	{
		FNiagaraExternalEditContext DiagCtx(System);
		FNiagaraExt_SystemCompileState CompileState;
		UNiagaraExternalEditUtilities::GetSystemCompileState(System, CompileState, DiagCtx);
		LogContextErrors(TEXT("GetSystemCompileState"), DiagCtx);
		UE_LOG(LogSaoSparkBake, Display, TEXT("Compile state: agg=%d errors=%d warnings=%d scripts=%d"),
			static_cast<int32>(CompileState.AggregateStatus), CompileState.bHasErrors ? 1 : 0,
			CompileState.bHasWarnings ? 1 : 0, CompileState.Scripts.Num());
		for (const FNiagaraExt_ScriptCompileInfo& Sc : CompileState.Scripts)
		{
			if (!Sc.ErrorSummary.IsEmpty())
			{
				UE_LOG(LogSaoSparkBake, Warning, TEXT("  Script [%s / %s] err=%s"),
					*Sc.EmitterName.ToString(), *Sc.ScriptName.ToString(), *Sc.ErrorSummary);
			}
		}
	}

	System->MarkPackageDirty();
	UPackage* Pkg = System->GetOutermost();
	const FString FileName = FPackageName::LongPackageNameToFilename(Pkg->GetName(), FPackageName::GetAssetPackageExtension());
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FileName), true);
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	SaveArgs.SaveFlags = SAVE_NoError;
	if (!UPackage::SavePackage(Pkg, System, *FileName, SaveArgs))
	{
		UE_LOG(LogSaoSparkBake, Error, TEXT("Failed to save package %s"), *FileName);
		return 3;
	}

	FAssetRegistryModule::AssetCreated(System);
	UE_LOG(LogSaoSparkBake, Display, TEXT("Saved Niagara spark asset cleanly: %s"), *FileName);
	return 0;
}
#else
int32 USaoSparkBakeCommandlet::Main(const FString&)
{
	return 0;
}
#endif
