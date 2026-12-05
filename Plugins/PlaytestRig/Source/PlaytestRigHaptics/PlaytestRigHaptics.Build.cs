// Copyright quizy. Все права зарезервированы.

using UnrealBuildTool;

public class PlaytestRigHaptics : ModuleRules
{
	public PlaytestRigHaptics(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"InputDevice",
				// Внешнее input-устройство регистрируется через платформенное
				// приложение (FWindowsApplication::AddExternalInputDevice).
				"ApplicationCore",
				"Slate",
				"SlateCore",
				"PlaytestRig",
			});
	}
}