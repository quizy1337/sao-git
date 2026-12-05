// Copyright quizy. Все права зарезервированы.

#include "PlaytestRigToolset.h"

#include "PlaytestRig.h"

#include "HAL/FileManager.h"
#include "IPythonScriptPlugin.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	bool ParseSide(const FString& Text, EPlaytestRigSide& OutSide)
	{
		if (Text.StartsWith(TEXT("l"), ESearchCase::IgnoreCase))
		{
			OutSide = EPlaytestRigSide::Left;
			return true;
		}
		if (Text.StartsWith(TEXT("r"), ESearchCase::IgnoreCase))
		{
			OutSide = EPlaytestRigSide::Right;
			return true;
		}
		return false;
	}

	FString PoseText(const FVector& Location, const FRotator& Rotation)
	{
		return FString::Printf(TEXT("loc=(%.1f, %.1f, %.1f) rot=(%.1f, %.1f, %.1f)"),
			Location.X, Location.Y, Location.Z, Rotation.Pitch, Rotation.Yaw, Rotation.Roll);
	}
}

FString UPlaytestRigToolset::GetStatus()
{
	return FPlaytestRig::Get().Status();
}

FString UPlaytestRigToolset::SetHead(float X, float Y, float Z, float Pitch, float Yaw, float Roll)
{
	FPlaytestRig::Get().SetHead(FVector(X, Y, Z), FRotator(Pitch, Yaw, Roll));
	return FString::Printf(TEXT("ok: head %s"), *PoseText(FVector(X, Y, Z), FRotator(Pitch, Yaw, Roll)));
}

FString UPlaytestRigToolset::SetHand(const FString& Side, float X, float Y, float Z, float Pitch, float Yaw, float Roll)
{
	EPlaytestRigSide ParsedSide;
	if (!ParseSide(Side, ParsedSide))
	{
		return FString::Printf(TEXT("error: side must be L/Left or R/Right, got '%s'"), *Side);
	}

	FPlaytestRig::Get().SetHand(ParsedSide, FVector(X, Y, Z), FRotator(Pitch, Yaw, Roll));
	return FString::Printf(TEXT("ok: hand %s %s"), *Side,
		*PoseText(FVector(X, Y, Z), FRotator(Pitch, Yaw, Roll)));
}

FString UPlaytestRigToolset::SetHandTracked(const FString& Side, bool bTracked)
{
	EPlaytestRigSide ParsedSide;
	if (!ParseSide(Side, ParsedSide))
	{
		return FString::Printf(TEXT("error: side must be L/Left or R/Right, got '%s'"), *Side);
	}

	FPlaytestRig::Get().SetHandTracked(ParsedSide, bTracked);
	return FString::Printf(TEXT("ok: hand %s tracked=%s"), *Side, bTracked ? TEXT("true") : TEXT("false"));
}

FString UPlaytestRigToolset::SetAxis(const FString& Key, float Value)
{
	if (Key.IsEmpty())
	{
		return TEXT("error: key is empty");
	}

	FPlaytestRig::Get().SetAxis(FName(*Key), Value);
	return FString::Printf(TEXT("ok: axis %s=%.3f"), *Key, Value);
}

FString UPlaytestRigToolset::ClearAxis(const FString& Key)
{
	if (Key.IsEmpty())
	{
		return TEXT("error: key is empty");
	}

	FPlaytestRig::Get().ClearAxis(FName(*Key));
	return FString::Printf(TEXT("ok: axis %s released"), *Key);
}

FString UPlaytestRigToolset::PressKey(const FString& Key)
{
	if (Key.IsEmpty())
	{
		return TEXT("error: key is empty");
	}

	FPlaytestRig::Get().SetKey(FName(*Key), true);
	return FString::Printf(TEXT("ok: key %s down"), *Key);
}

FString UPlaytestRigToolset::ReleaseKey(const FString& Key)
{
	if (Key.IsEmpty())
	{
		return TEXT("error: key is empty");
	}

	FPlaytestRig::Get().SetKey(FName(*Key), false);
	return FString::Printf(TEXT("ok: key %s up"), *Key);
}

FString UPlaytestRigToolset::PulseKey(const FString& Key, float Seconds)
{
	if (Key.IsEmpty())
	{
		return TEXT("error: key is empty");
	}

	FPlaytestRig::Get().PulseKey(FName(*Key), Seconds);
	return FString::Printf(TEXT("ok: key %s pulse %.2f s"), *Key, Seconds);
}

FString UPlaytestRigToolset::RunScenario(const FString& NameOrPath)
{
	FString Error;
	if (!FPlaytestRig::Get().RunScenario(NameOrPath, Error))
	{
		return FString::Printf(TEXT("error: %s"), Error.IsEmpty() ? TEXT("scenario not started") : *Error);
	}

	return FString::Printf(TEXT("ok: scenario '%s' started; report will be in Saved/Playtests"), *NameOrPath);
}

FString UPlaytestRigToolset::StopScenario()
{
	FPlaytestRig::Get().StopScenario();
	return TEXT("ok: scenario stopped");
}

FString UPlaytestRigToolset::RunScript(const FString& Path)
{
	if (Path.IsEmpty())
	{
		return TEXT("error: пустой путь к скрипту");
	}

	if (FPaths::IsRelative(Path))
	{
		return FString::Printf(TEXT("error: нужен абсолютный путь, получено '%s'"), *Path);
	}

	if (!FPaths::FileExists(Path))
	{
		return FString::Printf(TEXT("error: файла нет: %s"), *Path);
	}

	TArray<uint8> Header;
	if (FFileHelper::LoadFileToArray(Header, *Path, FILEREAD_Silent) && Header.Num() > 0)
	{
		// Дешёвая проверка, что это Python, а не случайный файл.
		const bool bLooksPython = Header.ContainsByPredicate([](uint8 Byte)
		{
			return Byte == '\n' || Byte == '#';
		});
		if (!bLooksPython)
		{
			return FString::Printf(TEXT("error: файл не похож на python-скрипт: %s"), *Path);
		}
	}

	FPlaytestRig::Get().StartScript(Path);
	return FString::Printf(TEXT("ok: script queued: %s\nдальше опрашивай GetScriptResult"), *Path);
}

FString UPlaytestRigToolset::GetScriptResult()
{
	return FPlaytestRig::Get().GetScriptStatusLine();
}

FString UPlaytestRigToolset::StopScript()
{
	FPlaytestRig::Get().StopScript();

	// Python-раннер живёт отдельно: просим его остановиться, чтобы он перестал
	// слать команды в игру, иначе скрипт продолжил бы «играть» после отмены.
	if (IPythonScriptPlugin* Python = IPythonScriptPlugin::Get())
	{
		Python->ExecPythonCommand(TEXT("import playtest_runner; playtest_runner.stop()"));
	}

	return TEXT("ok: script stop requested");
}

FString UPlaytestRigToolset::TakeScreenshot(const FString& Name)
{
	FPlaytestRig::Get().TakeScreenshot(Name);

	FString FileName = Name.IsEmpty() ? FString(TEXT("<auto>")) : Name;
	if (!FileName.EndsWith(TEXT(".png"), ESearchCase::IgnoreCase) && !Name.IsEmpty())
	{
		FileName += TEXT(".png");
	}

	return FString::Printf(TEXT("ok: Saved/Playtests/Shots/%s"), *FileName);
}

FString UPlaytestRigToolset::Exec(const FString& Command)
{
	if (Command.IsEmpty())
	{
		return TEXT("error: command is empty");
	}

	const bool bOk = FPlaytestRig::Get().ExecConsoleCommand(Command);
	return FString::Printf(TEXT("%s: %s"), bOk ? TEXT("ok") : TEXT("error"), *Command);
}

FString UPlaytestRigToolset::Reset()
{
	FPlaytestRig::Get().ResetAll();
	return TEXT("ok: playtest rig reset (poses, axes, keys, scenario)");
}
