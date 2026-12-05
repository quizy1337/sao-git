// Copyright quizy. Все права зарезервированы.

#include "Input/PlaytestRigInput.h"

#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "InputKeyEventArgs.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	/** Ключ, который уже ругались отправлять: чтобы не засорять лог каждый кадр. */
	TSet<FName> GWarnedKeys;

	void SendKey(class UPlayerInput* Input, const FName& KeyName, const EInputEvent Event, float Value, int32 NumSamples)
	{
		if (Input == nullptr || KeyName.IsNone())
		{
			return;
		}

		const FKey Key(KeyName);
		if (!Key.IsValid())
		{
			if (!GWarnedKeys.Contains(KeyName))
			{
				GWarnedKeys.Add(KeyName);
				UE_LOG(LogPlaytestRig, Warning, TEXT("PlaytestRig: неизвестный ключ '%s'"), *KeyName.ToString());
			}
			return;
		}

		// CreateSimulated — штатный путь «ввод не от живого устройства»: он помечает
		// событие как simulated и сам ставит NumSamples=1 для аналоговых ключей.
		Input->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Value, NumSamples));
	}
}

UWorld* PlaytestRigInput::ResolveWorld()
{
	if (GEngine == nullptr)
	{
		return nullptr;
	}

	UWorld* PIE = nullptr;
	UWorld* Game = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::PIE && Context.World() != nullptr)
		{
			PIE = Context.World();
			break;
		}
		if (Context.WorldType == EWorldType::Game && Context.World() != nullptr)
		{
			Game = Context.World();
		}
	}

	return (PIE != nullptr) ? PIE : Game;
}

UPlayerInput* PlaytestRigInput::ResolvePlayerInput()
{
	UWorld* World = ResolveWorld();
	if (World == nullptr)
	{
		return nullptr;
	}

	APlayerController* PlayerController = World->GetFirstPlayerController();
	return (PlayerController != nullptr) ? PlayerController->PlayerInput : nullptr;
}

void PlaytestRigInput::Push(FPlaytestRigState& State, float DeltaTime)
{
	UPlayerInput* Input = ResolvePlayerInput();
	if (Input == nullptr)
	{
		return;
	}

	// Оси повторяем каждый кадр: PlayerInput сбрасывает аккумулятор аналоговых
	// значений после обработки, и без повторной отправки стик «прыгнет» в ноль.
	for (const TPair<FName, float>& Pair : State.Axes)
	{
		// Грип — это ButtonAxis (аналоговая ось, изображающая нажатую кнопку,
		// FKey::IsButtonAxis, InputCoreTypes.h:188). Драйвер в шлеме шлёт по ней
		// Pressed/Released, а не IE_Axis: если гнать значение как обычную ось,
		// Enhanced Input действие не активирует (проверено: Grip_Axis=1.0 →
		// gripAlpha=0.00, а Grip_Click → gripAlpha=1.00). Поэтому button-axis
		// отправляем как нажатие/отпускание.
		const FKey AxisKey(Pair.Key);
		if (AxisKey.IsValid() && AxisKey.IsButtonAxis())
		{
			const bool bDown = Pair.Value > 0.5f;

			// FindRef помечен [[nodiscard]] — значение нужно присвоить (C4834).
			const bool bWasDown = State.KeysSent.FindRef(Pair.Key);
			if (bWasDown != bDown)
			{
				SendKey(Input, Pair.Key, bDown ? IE_Pressed : IE_Released, 1.0f, 0);
				State.KeysSent.FindOrAdd(Pair.Key) = bDown;
			}
			continue;
		}

		SendKey(Input, Pair.Key, IE_Axis, Pair.Value, 1);
	}

	// Цифровые клавиши шлём только на границе состояния: удержание PlayerInput
	// помнит сам, а лишние IE_Pressed каждый кадр дали бы автоповтор.
	for (const TPair<FName, bool>& Pair : State.Keys)
	{
		// FindRef помечен [[nodiscard]] — значение надо именно присвоить, иначе C4834.
		const bool bWasSent = State.KeysSent.FindRef(Pair.Key);
		if (bWasSent == Pair.Value)
		{
			continue;
		}

		SendKey(Input, Pair.Key, Pair.Value ? IE_Pressed : IE_Released, 1.0f, 0);
		State.KeysSent.FindOrAdd(Pair.Key) = Pair.Value;
	}

	// Импульсы: нажать → подождать → отпустить.
	for (int32 Index = State.Pulses.Num() - 1; Index >= 0; --Index)
	{
		FPlaytestRigPulse& Pulse = State.Pulses[Index];
		Pulse.Remaining -= DeltaTime;
		if (Pulse.Remaining <= 0.0)
		{
			State.Keys.FindOrAdd(Pulse.Key) = false;
			State.Pulses.RemoveAt(Index);
		}
	}
}

int32 PlaytestRigInput::ReleaseAll(FPlaytestRigState& State)
{
	UPlayerInput* Input = ResolvePlayerInput();
	if (Input == nullptr)
	{
		// Мир/контроллер ещё не готов: отпускать некуда. Состояние плагина всё равно
		// будет очищено вызывающим кодом, падать и врать в лог «отпущено» нельзя.
		UE_LOG(LogPlaytestRig, Warning,
			TEXT("PlaytestRig: release-all пропущен — PlayerInput недоступен (мир ещё не готов)"));
		return 0;
	}

	int32 Sent = 0;

	// 1. Всё, что РЕАЛЬНО было нажато: цифровые клавиши и ButtonAxis (Grip/Trigger
	// драйвер шлёт как Pressed/Released, см. Push). KeysSent — источник правды о том,
	// что ушло в игру, поэтому отпускаем ровно это, а не то, что просят удерживать
	// в текущем состоянии (сброс может прийти уже после правки State).
	TArray<FName> HeldKeys;
	for (const TPair<FName, bool>& Pair : State.KeysSent)
	{
		if (Pair.Value)
		{
			HeldKeys.Add(Pair.Key);
		}
	}
	// Порядок — по имени: одинаковый результат в логе и в отчёте на любом прогоне.
	HeldKeys.Sort([](const FName& A, const FName& B) { return A.ToString() < B.ToString(); });

	for (const FName& KeyName : HeldKeys)
	{
		SendKey(Input, KeyName, IE_Released, 1.0f, 0);
		++Sent;
	}

	// После отпускания журнал пуст: повторный Reset не пришлёт лишних Released.
	State.KeysSent.Reset();

	// 2. Аналоговые оси: вернуть в ноль. ButtonAxis сюда не попадают — их уже
	// отпустил шаг 1, а IE_Axis по ним Enhanced Input не активирует.
	TArray<FName> ActiveAxes;
	for (const TPair<FName, float>& Pair : State.Axes)
	{
		const FKey AxisKey(Pair.Key);
		if (AxisKey.IsValid() && !AxisKey.IsButtonAxis() && !FMath::IsNearlyZero(Pair.Value))
		{
			ActiveAxes.Add(Pair.Key);
		}
	}
	ActiveAxes.Sort([](const FName& A, const FName& B) { return A.ToString() < B.ToString(); });

	for (const FName& AxisName : ActiveAxes)
	{
		SendKey(Input, AxisName, IE_Axis, 0.0f, 1);
		++Sent;
	}

	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: release-all -> %d событий (%d клавиш/кнопок, %d осей)"),
		Sent, HeldKeys.Num(), ActiveAxes.Num());
	return Sent;
}

void PlaytestRigInput::TakeScreenshot(const FString& Name)
{
	const FString Directory = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Playtests"), TEXT("Shots"));
	IFileManager::Get().MakeDirectory(*Directory, /*Tree*/ true);

	FString FileName = Name;
	if (FileName.IsEmpty())
	{
		FileName = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	}
	if (!FileName.EndsWith(TEXT(".png"), ESearchCase::IgnoreCase))
	{
		FileName += TEXT(".png");
	}

	const FString FullPath = FPaths::Combine(Directory, FileName);
	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: screenshot '%s'"), *FullPath);
	FScreenshotRequest::RequestScreenshot(FullPath, /*bShowUI*/ false, /*bAddFilenameSuffix*/ false);
}

FString PlaytestRigInput::Describe(const FPlaytestRigState& State)
{
	FString Out;

	Out += TEXT("  axes:");
	if (State.Axes.Num() == 0)
	{
		Out += TEXT(" none");
	}
	for (const TPair<FName, float>& Pair : State.Axes)
	{
		Out += FString::Printf(TEXT(" %s=%.2f"), *Pair.Key.ToString(), Pair.Value);
	}
	Out += TEXT("\n  keys:");
	if (State.Keys.Num() == 0)
	{
		Out += TEXT(" none");
	}
	for (const TPair<FName, bool>& Pair : State.Keys)
	{
		Out += FString::Printf(TEXT(" %s=%s"), *Pair.Key.ToString(), Pair.Value ? TEXT("down") : TEXT("up"));
	}
	Out += TEXT("\n");

	return Out;
}
