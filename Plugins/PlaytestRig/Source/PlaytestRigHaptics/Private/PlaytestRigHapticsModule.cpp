// Copyright quizy. Все права зарезервированы.

#include "CoreMinimal.h"

#include "GenericPlatform/GenericApplicationMessageHandler.h"
#include "IInputDevice.h"
#include "IHapticDevice.h"
#include "Modules/ModuleManager.h"
#include "Containers/Ticker.h"

#include "PlaytestRig.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsApplication.h"
#endif

/**
 * Перехват вибрации контроллеров.
 *
 * Как оно устроено в движке: игра вызывает APlayerController::PlayHapticEffect,
 * тот копит эффект и в тике шлёт IInputInterface::SetHapticFeedbackValues
 * (PlayerController.cpp:4857-4869). На Windows это
 * FWindowsApplication::SetHapticFeedbackValues (WindowsApplication.cpp:4316),
 * который перебирает ВНЕШНИЕ input-устройства и зовёт у каждого
 * IHapticDevice::SetHapticFeedbackValues — именно там и появляется амплитуда.
 *
 * Поэтому наш перехватчик — не просто IInputDevice: он наследует IHapticDevice,
 * возвращает себя из GetHapticDevice() и добавляется в платформенное приложение
 * через AddExternalInputDevice. Тогда без настоящего шлема вибрация не пропадает
 * в пустоту: плагин пишет её в лог и в состояние, а тест это проверяет.
 */
class FPlaytestRigHapticDevice final : public IInputDevice, public IHapticDevice
{
public:
	explicit FPlaytestRigHapticDevice(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler)
		: MessageHandler(InMessageHandler)
	{
	}

	virtual ~FPlaytestRigHapticDevice() override = default;

	// ----------------------------------------------------------- IInputDevice

	virtual void Tick(float /*DeltaTime*/) override {}

	virtual void SendControllerEvents() override {}

	virtual void SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler) override
	{
		MessageHandler = InMessageHandler;
	}

	virtual bool Exec(UWorld* /*InWorld*/, const TCHAR* /*Cmd*/, FOutputDevice& /*Ar*/) override
	{
		return false;
	}

	virtual void SetChannelValue(int32 ControllerId, FForceFeedbackChannelType ChannelType, float Value) override
	{
		// Часть путей уходит мимо IHapticDevice — не теряем и их.
		if (FMath::IsNearlyZero(Value))
		{
			return;
		}

		const TCHAR* Side = TEXT("hmd");
		if (ChannelType == FForceFeedbackChannelType::LEFT_LARGE || ChannelType == FForceFeedbackChannelType::LEFT_SMALL)
		{
			Side = TEXT("left");
		}
		else if (ChannelType == FForceFeedbackChannelType::RIGHT_LARGE || ChannelType == FForceFeedbackChannelType::RIGHT_SMALL)
		{
			Side = TEXT("right");
		}

		FPlaytestRig::Get().RecordHaptic(Side, Value);
	}

	virtual void SetChannelValues(int32 /*ControllerId*/, const FForceFeedbackValues& Values) override
	{
		const float Left = FMath::Max(Values.LeftLarge, Values.LeftSmall);
		const float Right = FMath::Max(Values.RightLarge, Values.RightSmall);

		if (Left > 0.001f)
		{
			FPlaytestRig::Get().RecordHaptic(TEXT("left"), Left);
		}
		if (Right > 0.001f)
		{
			FPlaytestRig::Get().RecordHaptic(TEXT("right"), Right);
		}
	}

	virtual bool SupportsForceFeedback(int32 /*ControllerId*/) override { return true; }

	/** Вот это и делает устройство «моторизованным» для движка. */
	virtual IHapticDevice* GetHapticDevice() override { return this; }

	// ----------------------------------------------------------- IHapticDevice

	virtual void SetHapticFeedbackValues(int32 /*ControllerId*/, int32 Hand, const FHapticFeedbackValues& Values) override
	{
		if (Values.Amplitude <= 0.001f)
		{
			return;
		}

		// Hand: 0 — левая, 1 — правая (EControllerHand), встречается и HMD/Gun.
		const TCHAR* Side = TEXT("hmd");
		switch (Hand)
		{
		case 0:
			Side = TEXT("left");
			break;
		case 1:
			Side = TEXT("right");
			break;
		default:
			Side = TEXT("other");
			break;
		}

		FPlaytestRig::Get().RecordHaptic(Side, Values.Amplitude);
	}

	/** Диапазон частот, который «поддерживает» виртуальный мотор (как у Oculus Touch). */
	virtual void GetHapticFrequencyRange(float& MinFrequency, float& MaxFrequency) const override
	{
		MinFrequency = 0.1f;
		MaxFrequency = 1000.0f;
	}

	/** Амплитуда эффектов уже в 0..1 — масштаб единичный. */
	virtual float GetHapticAmplitudeScale() const override
	{
		return 1.0f;
	}

private:
	TSharedRef<FGenericApplicationMessageHandler> MessageHandler;
};

/**
 * Модуль подключает устройство к платформенному приложению. Делается отложенно:
 * на PostConfigInit Slate ещё не поднят, а окно приложения появляется позже.
 */
class FPlaytestRigHapticsModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		RetryHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateRaw(this, &FPlaytestRigHapticsModule::TryRegister), 0.5f);
	}

	virtual void ShutdownModule() override
	{
		if (RetryHandle.IsValid())
		{
			FTSTicker::RemoveTicker(RetryHandle);
			RetryHandle.Reset();
		}
	}

private:
	bool TryRegister(float /*DeltaTime*/)
	{
		if (bRegistered)
		{
			return false;
		}

		TSharedPtr<FGenericApplicationMessageHandler> MessageHandler = GetMessageHandler();
		if (!MessageHandler.IsValid())
		{
			return true; // приложение ещё не готово — попробуем позже
		}

		RegisterDevice(MessageHandler.ToSharedRef());
		bRegistered = true;

		UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: haptic capture device registered (haptics visible in log)"));
		return false;
	}

#if PLATFORM_WINDOWS
	static TSharedPtr<FGenericApplicationMessageHandler> GetMessageHandler()
	{
		if (!FSlateApplication::IsInitialized())
		{
			return nullptr;
		}

		const TSharedPtr<GenericApplication> App = FSlateApplication::Get().GetPlatformApplication();
		if (!App.IsValid())
		{
			return nullptr;
		}

		FWindowsApplication* WindowsApp = static_cast<FWindowsApplication*>(App.Get());
		return WindowsApp ? TSharedPtr<FGenericApplicationMessageHandler>(WindowsApp->GetMessageHandler()) : nullptr;
	}

	static void RegisterDevice(const TSharedRef<FGenericApplicationMessageHandler>& MessageHandler)
	{
		const TSharedPtr<GenericApplication> App = FSlateApplication::Get().GetPlatformApplication();
		FWindowsApplication* WindowsApp = App.IsValid() ? static_cast<FWindowsApplication*>(App.Get()) : nullptr;
		if (WindowsApp == nullptr)
		{
			return;
		}

		WindowsApp->AddExternalInputDevice(MakeShared<FPlaytestRigHapticDevice>(MessageHandler));
	}
#else
	static TSharedPtr<FGenericApplicationMessageHandler> GetMessageHandler() { return nullptr; }
	static void RegisterDevice(const TSharedRef<FGenericApplicationMessageHandler>& /*MessageHandler*/) {}
#endif

	FTSTicker::FDelegateHandle RetryHandle;
	bool bRegistered = false;
};

IMPLEMENT_MODULE(FPlaytestRigHapticsModule, PlaytestRigHaptics)