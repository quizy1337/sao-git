// Copyright quizy. Все права зарезервированы.

using UnrealBuildTool;

public class PlaytestRigMCP : ModuleRules
{
	public PlaytestRigMCP(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				// Сам плагин: драйвер виртуального игрока.
				"PlaytestRig",
				// Реестр тулсетов Unreal MCP. Плагин-компаньон существует именно
				// ради этого: ToolsetRegistry — экспериментальный, NoRedist, и в
				// чужой установке движка его может не быть. Здесь зависимость
				// жёсткая по праву: кто ставит PlaytestRigMCP, тот и ToolsetRegistry.
				"ToolsetRegistry",
				// Остановка playtest-скрипта из MCP: просим Python-раннер замолчать.
				"PythonScriptPlugin",
			});
	}
}
