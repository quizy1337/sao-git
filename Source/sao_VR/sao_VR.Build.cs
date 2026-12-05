// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class sao_VR : ModuleRules
{
	public sao_VR(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// HeadMountedDisplay даёт IHandTracker (жест «свайп вниз» для меню) и
		// HeadMountedDisplayTypes для MotionController/EControllerHand.
		// GameplayAbilities — скиллы на GAS (ASC на пешке, UGameplayAbility, GameplayEffect
		// для кулдауна, native GameplayTags). ProceduralMeshComponent — шлейф меча:
		// лента строится процедурно в рантайме, текстового ассета для неё нет.
		// CustomizableObject — модульный аватар игрока на Mutable (UE 5.8, плагин Mutable).
		// ControlRig/IKRig — ретаргет 4-направленной локомоции на SK_MannequinsXR и полный
		// VR IK тела (голова, плечи, руки к контроллерам) с Foot IK для ступенек и склонов.
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "HeadMountedDisplay", "GameplayAbilities", "GameplayTasks", "GameplayTags", "ProceduralMeshComponent", "Niagara", "CustomizableObject", "ControlRig", "IKRig" });

		// Чтобы включать файлы из подпапок модуля как "Menu/SaoVRMenuActor.h"
		PublicIncludePaths.AddRange(new string[] { ModuleDirectory });

		// VR menu: Slate/UMG for the in-world menu panel (painted by a UUserWidget),
		// OpenXRHandTracking is used through the IHandTracker modular feature
		// (its module loads with the plugin, no link-time dependency needed).
		// RHI/RenderCore — перф-харнесс SaoPerf: RHIGetGPUFrameCycles, GRenderThreadTime,
		// GNumDrawCallsRHI. Это только измерения, на рендер-путь не влияет.
		PrivateDependencyModuleNames.AddRange(new string[] { "UMG", "Slate", "SlateCore", "RHI", "RenderCore", "Json", "MeshDescription", "StaticMeshDescription" });

		// Правка графа материала неба (командлет SaoSkyStencilFix) — только в редакторе:
		// UMaterialEditingLibrary живёт в MaterialEditor, в game-таргете его нет.
		if (Target.bBuildEditor)
		{
			// CustomizableObjectEditor/MutableTools — только редактор: сборка графа Mutable
			// и генерация превью выполняются в редакторе, в game-таргете их нет.
			PrivateDependencyModuleNames.AddRange(new string[] { "MaterialEditor", "NiagaraEditor", "CustomizableObjectEditor", "MutableTools" });
		}
	}
}