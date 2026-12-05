// Copyright quizy. Все права зарезервированы.

using System;
using System.IO;
using System.Text.RegularExpressions;
using UnrealBuildTool;

public class PlaytestRig : ModuleRules
{
	/**
	 * Включён ли плагин PythonScriptPlugin для текущей цели.
	 *
	 * Зачем проверять именно включённость, а не наличие каталога: UBT собирает
	 * правила модулей только для плагинов, попавших в набор цели. Плагин, лежащий
	 * на диске, но не включённый, модульных правил не даёт, и зависимость от
	 * модуля валит сборку ошибкой RulesAssembly.CreateModuleRules
	 * («Could not find definition for module …», RulesAssembly.cs:495-497).
	 *
	 * И почему ещё не спасает "Optional": true в .uplugin: UBT трактует
	 * optional-ссылку как «не включать» (Plugins.cs:702 — bEnabled меняется
	 * только для НЕ-optional ссылки). То есть optional-ссылка защищает от
	 * «плагина нет», но не включает плагин.
	 *
	 * Поэтому: явное включение в проекте (то, что реально видит UBT) →
	 * включённость по умолчанию в дескрипторе → -EnablePlugins.
	 * Явное выключение (Target.DisablePlugins) главнее всего.
	 */
	static bool IsPluginEnabledForTarget(ReadOnlyTargetRules Target, string PluginName)
	{
		foreach (string Disabled in Target.DisablePlugins)
		{
			if (string.Equals(Disabled, PluginName, StringComparison.OrdinalIgnoreCase))
			{
				return false;
			}
		}

		foreach (string Enabled in Target.EnablePlugins)
		{
			if (string.Equals(Enabled, PluginName, StringComparison.OrdinalIgnoreCase))
			{
				return true;
			}
		}

		// Явное включение в .uproject: { "Name": "PythonScriptPlugin", "Enabled": true }
		if (Target.ProjectFile != null)
		{
			string ProjectPath = Target.ProjectFile.FullName;
			if (File.Exists(ProjectPath))
			{
				string ProjectText = File.ReadAllText(ProjectPath);
				string Pattern = "\"Name\"\\s*:\\s*\"" + Regex.Escape(PluginName) + "\"\\s*,\\s*\"Enabled\"\\s*:\\s*true";
				if (Regex.IsMatch(ProjectText, Pattern))
				{
					return true;
				}
			}
		}

		// Включённость по умолчанию в дескрипторе — движок, его плагины и плагины проекта.
		string[] DescriptorRoots = new string[]
		{
			Path.Combine(EngineDirectory, "Plugins", "Experimental"),
			Path.Combine(EngineDirectory, "Plugins", "Runtime"),
			(Target.ProjectFile != null) ? Path.Combine(Target.ProjectFile.Directory.FullName, "Plugins") : string.Empty,
		};
		foreach (string Root in DescriptorRoots)
		{
			if (string.IsNullOrEmpty(Root))
			{
				continue;
			}
			string Descriptor = Path.Combine(Root, PluginName, PluginName + ".uplugin");
			if (File.Exists(Descriptor) &&
				Regex.IsMatch(File.ReadAllText(Descriptor), "\"EnabledByDefault\"\\s*:\\s*true"))
			{
				return true;
			}
		}

		return false;
	}

	public PlaytestRig(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				// Виртуальный шлем: интерфейсы XR-системы и IMotionController.
				"HeadMountedDisplay",
				// FHeadMountedDisplayBase — готовый каркас IXRTrackingSystem.
				"XRBase",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Json",
				"JsonUtilities",
				"ApplicationCore",
				"RenderCore",
				"RHI",
				"Projects",
			});

		// Python — ОДИН ИЗ ДВУХ каналов управления, и он необязателен.
		//
		// Причина: модуль PythonScriptPlugin объявлен как "UncookedOnly", поэтому
		// пакетная (shipping) сборка игры его не содержит. Жёсткая зависимость
		// ломала бы упаковку любого проекта, который подключил наш плагин, —
		// то есть ровно то, что мешало плагину быть переносимым.
		//
		// В редакторных целях (и в `-game`, который поднимает редакторные модули)
		// канал живёт: bBuildEditor == true. В собранной игре остаются сценарии
		// JSON, консольные команды, позы и ввод — они от Python не зависят.
		//
		// ВАЖНО: "Optional": true в .uplugin спасает только PluginManager — он молча
		// пропускает отсутствующую ссылку (Projects\Private\PluginManager.cpp:2478-2482)
		// и НЕ включает плагин (UBT: Plugins.cs:702 — optional-ссылка не делает плагин
		// включённым). UBT же ищет МОДУЛЬ по имени среди включённых плагинов, поэтому
		// в проекте без включающего PythonScriptPlugin редакторная сборка упала бы.
		bool bWithPython = Target.bBuildEditor && IsPluginEnabledForTarget(Target, "PythonScriptPlugin");
		if (bWithPython)
		{
			PrivateDependencyModuleNames.Add("PythonScriptPlugin");
		}

		// Макрос определяется ВСЕГДА, 1 или 0. Если его не определить вовсе,
		// `#if PLAYTESTRIG_WITH_PYTHON` даёт C4668 («не задано как
		// макроопределение»), а в UE это ошибка сборки, а не предупреждение —
		// проверено сборкой без включённого PythonScriptPlugin.
		PrivateDefinitions.Add(bWithPython ? "PLAYTESTRIG_WITH_PYTHON=1" : "PLAYTESTRIG_WITH_PYTHON=0");
	}
}
