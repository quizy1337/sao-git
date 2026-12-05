// Copyright quizy. Все права зарезервированы.

#include "Modules/ModuleManager.h"

#include "Containers/Ticker.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

#include "PlaytestRigToolset.h"

DEFINE_LOG_CATEGORY_STATIC(LogPlaytestRigMCP, Log, All);

/**
 * Editor-only модуль плагина-компаньона PlaytestRigMCP: регистрирует набор
 * инструментов Unreal MCP.
 *
 * Это отдельный плагин, а не модуль PlaytestRig, из-за ToolsetRegistry: он
 * Editor-only (ToolsetRegistry.uplugin: "EditorOnly": true) и NoRedist, в чужой
 * установке движка его может не быть. Ядро PlaytestRig не должно из-за этого
 * не собираться. Кто ставит компаньон — получает MCP-инструменты.
 *
 * Важно: UToolsetRegistry::IsAvailable() смотрит на UEditorSubsystem, которого
 * в момент StartupModule ещё нет. Поэтому регистрация отложенная — тикер
 * пробует каждые полсекунды, пока редактор не поднимет подсистему. MCP-плагин
 * слушает OnToolsetRegistered() и сам перерегистрирует инструменты (см.
 * ModelContextProtocolEditor.cpp:52-61), так что поздняя регистрация видна.
 */
class FPlaytestRigMCPModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		RetryHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateRaw(this, &FPlaytestRigMCPModule::TryRegisterToolset), 0.5f);
	}

	virtual void ShutdownModule() override
	{
		if (RetryHandle.IsValid())
		{
			FTSTicker::RemoveTicker(RetryHandle);
			RetryHandle.Reset();
		}

		// Снимаем регистрацию по своему флагу и БЕЗ гарда IsAvailable(): этот
		// гард сам ходит в UToolsetRegistrySubsystem и при уже снятой подсистеме
		// возвращает false, оставляя в реестре TSubclassOf на UClass
		// выгружаемого модуля. UnregisterToolsetClass сам проверяет
		// UObjectInitialized() и наличие подсистемы (UToolsetRegistry.cpp:65-76),
		// поэтому лишний гард только вредит.
		if (bRegistered)
		{
			UToolsetRegistry::UnregisterToolsetClass(UPlaytestRigToolset::StaticClass());
			bRegistered = false;
		}
	}

private:
	bool TryRegisterToolset(float /*DeltaTime*/)
	{
		if (!UToolsetRegistry::IsAvailable())
		{
			return true; // подсистемы ещё нет — пробуем в следующий раз
		}

		// Регистрация идемпотентна: при повторном входе (hot-reload, повторный
		// тик) старая регистрация снимается, иначе в реестре остался бы handler
		// от прежнего класса и MCP звал бы «мёртвый» тулсет.
		if (UToolsetRegistry::IsToolsetClassRegistered(UPlaytestRigToolset::StaticClass()))
		{
			UToolsetRegistry::UnregisterToolsetClass(UPlaytestRigToolset::StaticClass());
		}

		UToolsetRegistry::RegisterToolsetClass(UPlaytestRigToolset::StaticClass());

		// RegisterToolsetClass возвращает void и молча ничего не делает, если
		// класс не является валидным тулсетом. Поэтому вердикт берём из реестра,
		// а не из факта вызова: иначе тикер снимался бы по ложному успеху.
		if (!UToolsetRegistry::IsToolsetClassRegistered(UPlaytestRigToolset::StaticClass()))
		{
			UE_LOG(LogPlaytestRigMCP, Warning,
				TEXT("PlaytestRig: MCP toolset UPlaytestRigToolset не зарегистрирован (реестр не подтвердил класс) — попробую снова"));
			return true; // оставляем тикер: подсистема может быть ещё не готова
		}

		bRegistered = true;

		UE_LOG(LogPlaytestRigMCP, Log, TEXT("PlaytestRig: MCP toolset UPlaytestRigToolset registered"));
		return false; // зарегистрировали — тикер больше не нужен
	}

	FTSTicker::FDelegateHandle RetryHandle;
	bool bRegistered = false;
};

IMPLEMENT_MODULE(FPlaytestRigMCPModule, PlaytestRigMCP)
