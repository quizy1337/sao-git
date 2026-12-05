// Copyright quizy. Все права зарезервированы.

#include "PlaytestRigLibrary.h"

#include "PlaytestRig.h"
#include "PlaytestRigState.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "MotionControllerComponent.h"
#include "Components/ActorComponent.h"

UWorld* UPlaytestRigLibrary::GetGameWorld()
{
	if (GEngine == nullptr)
	{
		return nullptr;
	}

	// Мир ищем так же, как инжектор ввода: сначала PIE, потом -game.
	UWorld* Game = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.World() == nullptr)
		{
			continue;
		}
		if (Context.WorldType == EWorldType::PIE)
		{
			return Context.World();
		}
		if (Context.WorldType == EWorldType::Game)
		{
			Game = Context.World();
		}
	}

	return Game;
}

APawn* UPlaytestRigLibrary::GetPlayerPawn()
{
	UWorld* World = GetGameWorld();
	if (World == nullptr)
	{
		return nullptr;
	}

	APlayerController* PlayerController = World->GetFirstPlayerController();
	return (PlayerController != nullptr) ? PlayerController->GetPawnOrSpectator() : nullptr;
}

FVector UPlaytestRigLibrary::GetPlayerLocation()
{
	const APawn* Pawn = GetPlayerPawn();
	return (Pawn != nullptr) ? Pawn->GetActorLocation() : FVector::ZeroVector;
}

float UPlaytestRigLibrary::GetPlayerYaw()
{
	const APawn* Pawn = GetPlayerPawn();
	return (Pawn != nullptr) ? Pawn->GetActorRotation().Yaw : 0.0f;
}

TArray<AActor*> UPlaytestRigLibrary::FindActorsByClass(UClass* ActorClass)
{
	TArray<AActor*> Out;
	UWorld* World = GetGameWorld();
	if (World == nullptr || ActorClass == nullptr)
	{
		return Out;
	}

	for (TActorIterator<AActor> It(World, ActorClass); It; ++It)
	{
		Out.Add(*It);
	}

	return Out;
}

bool UPlaytestRigLibrary::ExecCommand(const FString& Command)
{
	UWorld* World = GetGameWorld();
	if (World == nullptr || GEngine == nullptr || Command.IsEmpty())
	{
		return false;
	}

	// Основа — наш собственный исполнитель: он умеет и UFUNCTION(Exec) на пешке,
	// и зарегистрированные консольные команды (см. FPlaytestRig::ExecConsoleCommand).
	return FPlaytestRig::Get().ExecConsoleCommand(Command);
}

FString UPlaytestRigLibrary::GetActorProperty(AActor* Actor, const FString& PropertyName)
{
	if (Actor == nullptr || PropertyName.IsEmpty())
	{
		return TEXT("n/a");
	}

	const FName Name(*PropertyName);
	FProperty* Property = Actor->GetClass()->FindPropertyByName(Name);
	if (Property == nullptr)
	{
		return TEXT("n/a");
	}

	const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Actor);

	if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property))
	{
		return BoolProperty->GetPropertyValue(ValuePtr) ? TEXT("true") : TEXT("false");
	}
	if (const FFloatProperty* FloatProperty = CastField<FFloatProperty>(Property))
	{
		return FString::SanitizeFloat(FloatProperty->GetPropertyValue(ValuePtr));
	}
	if (const FDoubleProperty* DoubleProperty = CastField<FDoubleProperty>(Property))
	{
		return FString::SanitizeFloat(DoubleProperty->GetPropertyValue(ValuePtr));
	}
	if (const FIntProperty* IntProperty = CastField<FIntProperty>(Property))
	{
		return FString::FromInt(IntProperty->GetPropertyValue(ValuePtr));
	}
	if (const FInt64Property* Int64Property = CastField<FInt64Property>(Property))
	{
		return FString::Printf(TEXT("%lld"), Int64Property->GetPropertyValue(ValuePtr));
	}
	if (const FNameProperty* NameProperty = CastField<FNameProperty>(Property))
	{
		return NameProperty->GetPropertyValue(ValuePtr).ToString();
	}
	if (const FStrProperty* StrProperty = CastField<FStrProperty>(Property))
	{
		return StrProperty->GetPropertyValue(ValuePtr);
	}

	return TEXT("unsupported");
}

void UPlaytestRigLibrary::SetScriptResult(bool bPassed, const FString& Report)
{
	FPlaytestRig::Get().SetScriptResult(bPassed, Report);
}

void UPlaytestRigLibrary::MarkScriptRunning()
{
	if (FPlaytestRigState* State = FPlaytestRig::Get().GetMutableState())
	{
		State->ScriptStatus = TEXT("running");
	}
}

float UPlaytestRigLibrary::DistanceCm(const FVector& A, const FVector& B)
{
	return FVector::Dist(A, B);
}

FVector UPlaytestRigLibrary::GetCameraLocation()
{
	UWorld* World = GetGameWorld();
	if (World == nullptr)
	{
		return FVector::ZeroVector;
	}

	if (APlayerController* PlayerController = World->GetFirstPlayerController())
	{
		FVector Location;
		FRotator Rotation;
		PlayerController->GetPlayerViewPoint(Location, Rotation);
		return Location;
	}

	return FVector::ZeroVector;
}

FRotator UPlaytestRigLibrary::GetCameraRotation()
{
	UWorld* World = GetGameWorld();
	if (World == nullptr)
	{
		return FRotator::ZeroRotator;
	}

	if (APlayerController* PlayerController = World->GetFirstPlayerController())
	{
		FVector Location;
		FRotator Rotation;
		PlayerController->GetPlayerViewPoint(Location, Rotation);
		return Rotation;
	}

	return FRotator::ZeroRotator;
}

float UPlaytestRigLibrary::GetAngleToActor(AActor* Actor)
{
	if (Actor == nullptr)
	{
		return 180.0f;
	}

	const FVector CameraLocation = GetCameraLocation();
	const FRotator CameraRotation = GetCameraRotation();
	const FVector ToActor = (Actor->GetActorLocation() - CameraLocation).GetSafeNormal();

	if (ToActor.IsNearlyZero())
	{
		return 0.0f;
	}

	const float Dot = FVector::DotProduct(CameraRotation.Vector(), ToActor);
	return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Dot, -1.0f, 1.0f)));
}

bool UPlaytestRigLibrary::IsActorInView(AActor* Actor, float MaxAngleDeg, float MaxDistanceCm)
{
	if (Actor == nullptr)
	{
		return false;
	}

	if (GetAngleToActor(Actor) > MaxAngleDeg)
	{
		return false;
	}

	if (MaxDistanceCm > 0.0f)
	{
		const float Distance = FVector::Dist(GetCameraLocation(), Actor->GetActorLocation());
		if (Distance > MaxDistanceCm)
		{
			return false;
		}
	}

	return true;
}

FVector UPlaytestRigLibrary::GetHandLocation(bool bRight)
{
	APawn* Pawn = GetPlayerPawn();
	if (Pawn == nullptr)
	{
		return FVector::ZeroVector;
	}

	// Кисть висит на MotionController-компоненте пешки; берём тот, чей
	// MotionSource совпадает с правой/левой рукой (IMotionController::RightHandSourceId).
	const FName WantedSource = bRight ? FName(TEXT("Right")) : FName(TEXT("Left"));

	TInlineComponentArray<UMotionControllerComponent*> Controllers(Pawn);
	for (UMotionControllerComponent* Controller : Controllers)
	{
		if (Controller != nullptr && Controller->GetTrackingMotionSource() == WantedSource)
		{
			return Controller->GetComponentLocation();
		}
	}

	return FVector::ZeroVector;
}

bool UPlaytestRigLibrary::IsHandInView(bool bRight, float MaxAngleDeg)
{
	const FVector HandLocation = GetHandLocation(bRight);
	const FVector CameraLocation = GetCameraLocation();

	if (HandLocation.IsNearlyZero() || CameraLocation.IsNearlyZero())
	{
		return false;
	}

	const FVector ToHand = HandLocation - CameraLocation;
	if (ToHand.IsNearlyZero())
	{
		return false;
	}

	// Перед камерой или за ней: скалярное произведение с направлением взгляда.
	const FRotator CameraRotation = GetCameraRotation();
	const float Dot = FVector::DotProduct(CameraRotation.Vector(), ToHand.GetSafeNormal());
	if (Dot <= 0.0f)
	{
		return false;
	}

	const float AngleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Dot, -1.0f, 1.0f)));
	return AngleDeg <= MaxAngleDeg;
}

float UPlaytestRigLibrary::GetCameraFOV()
{
	UWorld* World = GetGameWorld();
	if (World == nullptr)
	{
		return 0.0f;
	}

	if (APlayerController* PlayerController = World->GetFirstPlayerController())
	{
		if (PlayerController->PlayerCameraManager != nullptr)
		{
			return PlayerController->PlayerCameraManager->GetFOVAngle();
		}
	}

	return 0.0f;
}

FVector2D UPlaytestRigLibrary::ProjectToScreen(const FVector& WorldLocation)
{
	UWorld* World = GetGameWorld();
	if (World == nullptr)
	{
		return FVector2D(-1.0, -1.0);
	}

	APlayerController* PlayerController = World->GetFirstPlayerController();
	if (PlayerController == nullptr)
	{
		return FVector2D(-1.0, -1.0);
	}

	FVector2D ScreenPosition;
	if (!PlayerController->ProjectWorldLocationToScreen(WorldLocation, ScreenPosition, /*bPlayerViewportRelative*/ true))
	{
		// За камерой — проекции нет.
		return FVector2D(-1.0, -1.0);
	}

	// ProjectWorldLocationToScreen отдаёт пиксели; переводим в доли экрана 0..1.
	int32 SizeX = 0;
	int32 SizeY = 0;
	PlayerController->GetViewportSize(SizeX, SizeY);
	if (SizeX <= 0 || SizeY <= 0)
	{
		return FVector2D(-1.0, -1.0);
	}

	return FVector2D(ScreenPosition.X / static_cast<double>(SizeX), ScreenPosition.Y / static_cast<double>(SizeY));
}

bool UPlaytestRigLibrary::IsPointInView(const FVector& WorldLocation, float Margin)
{
	const FVector2D Screen = ProjectToScreen(WorldLocation);
	if (Screen.X < 0.0 || Screen.Y < 0.0)
	{
		return false;
	}

	const double Lo = FMath::Clamp(static_cast<double>(Margin), 0.0, 0.5);
	const double Hi = 1.0 - Lo;
	return Screen.X >= Lo && Screen.X <= Hi && Screen.Y >= Lo && Screen.Y <= Hi;
}

FVector2D UPlaytestRigLibrary::GetHandScreenPosition(bool bRight)
{
	// Кисть может быть нулевой, если пешки ещё нет, — тогда и проекции нет.
	const FVector HandLocation = GetHandLocation(bRight);
	if (HandLocation.IsNearlyZero())
	{
		return FVector2D(-1.0, -1.0);
	}

	return ProjectToScreen(HandLocation);
}