// Copyright Epic Games, Inc. All Rights Reserved.

#include "Menu/SaoMenuHandGestureComponent.h"

#include "Components/SkinnedMeshComponent.h"
#include "Features/IModularFeatures.h"
#include "IHandTracker.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoMenuGesture, Log, All);

USaoMenuHandGestureComponent::USaoMenuHandGestureComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

void USaoMenuHandGestureComponent::SetFingertipSource(EControllerHand Hand,
	USceneComponent* HandMesh, FName IndexTipBone)
{
	FSaoMenuSwipeHand& State = Hands[HandIndex(Hand)];
	State.Mesh = HandMesh;
	State.BoneName = IndexTipBone;
	State.bHasLastSample = false;

	UE_LOG(LogSaoMenuGesture, Log, TEXT("fingertip source %s: mesh=%s bone=%s"),
		Hand == EControllerHand::Left ? TEXT("left") : TEXT("right"),
		HandMesh ? *HandMesh->GetName() : TEXT("none"),
		*IndexTipBone.ToString());
}

void USaoMenuHandGestureComponent::SetSwipePoseActive(bool bActive)
{
	if (bSwipePoseActive == bActive)
	{
		return;
	}
	bSwipePoseActive = bActive;

	// Свежая поза — свежий отсчёт: взводим обе руки, якорь поставит первый сэмпл.
	// Так свайп, начатый сразу после нажатия грипа, не теряется.
	ResetHandStates(/*bArm=*/bActive);
}

void USaoMenuHandGestureComponent::ResetHandStates(bool bArm)
{
	for (FSaoMenuSwipeHand& State : Hands)
	{
		State.bArmed = bArm;
		State.bHasLastSample = false;
	}
}

IHandTracker* USaoMenuHandGestureComponent::GetTracker() const
{
	if (!IModularFeatures::Get().IsModularFeatureAvailable(IHandTracker::GetModularFeatureName()))
	{
		return nullptr;
	}
	return &IModularFeatures::Get().GetModularFeature<IHandTracker>(IHandTracker::GetModularFeatureName());
}

bool USaoMenuHandGestureComponent::IsHandTrackingAvailable() const
{
	const IHandTracker* Tracker = GetTracker();
	return Tracker && Tracker->IsHandTrackingStateValid();
}

bool USaoMenuHandGestureComponent::SampleHandWorld(EControllerHand Hand, FVector& OutWorld) const
{
	const FSaoMenuSwipeHand& State = Hands[HandIndex(Hand)];

	// Основной путь: кость указательного пальца на видимой кисти. Кисть видна
	// только пока её контроллер трекается (это выставляет пешка), поэтому скрытая
	// кисть = данных нет: иначе детектор поедет по устаревшей позе.
	if (const USceneComponent* Mesh = State.Mesh.Get())
	{
		if (!Mesh->IsVisible() || State.BoneName.IsNone())
		{
			return false;
		}
		const USkinnedMeshComponent* Skinned = Cast<USkinnedMeshComponent>(Mesh);
		if (!Skinned)
		{
			return false;
		}
		OutWorld = Skinned->GetBoneLocation(State.BoneName, EBoneSpaces::WorldSpace);
		return true;
	}

	// Запасной путь: hand tracking. Плагин OpenXRHandTracking сам переводит позу
	// в мир (умножает на GetTrackingToWorldTransform), второй раз трансформ
	// применять нельзя — это была ошибка: точка уезжала на смещение пешки.
	IHandTracker* Tracker = GetTracker();
	if (!Tracker || !Tracker->IsHandTrackingStateValid())
	{
		return false;
	}

	FTransform KeypointTransform;
	float Radius = 0.0f;
	if (!Tracker->GetKeypointState(Hand, EHandKeypoint::IndexTip, KeypointTransform, Radius))
	{
		return false;
	}
	OutWorld = KeypointTransform.GetLocation();
	return true;
}

bool USaoMenuHandGestureComponent::GetKeypointLocation(EControllerHand Hand,
	EHandKeypoint Keypoint, FVector& OutWorld) const
{
	IHandTracker* Tracker = GetTracker();
	if (!Tracker || !Tracker->IsHandTrackingStateValid())
	{
		return false;
	}

	FTransform KeypointTransform;
	float Radius = 0.0f;
	if (!Tracker->GetKeypointState(Hand, Keypoint, KeypointTransform, Radius))
	{
		return false;
	}

	// Уже мировые координаты (см. комментарий в SampleHandWorld).
	OutWorld = KeypointTransform.GetLocation();
	return true;
}

bool USaoMenuHandGestureComponent::GetFingertipLocation(EControllerHand Hand, FVector& OutWorld) const
{
	return SampleHandWorld(Hand, OutWorld);
}

bool USaoMenuHandGestureComponent::SampleFingertipHand(EControllerHand& OutHand, FVector& OutWorld) const
{
	if (SampleHandWorld(EControllerHand::Right, OutWorld))
	{
		OutHand = EControllerHand::Right;
		return true;
	}
	if (SampleHandWorld(EControllerHand::Left, OutWorld))
	{
		OutHand = EControllerHand::Left;
		return true;
	}
	return false;
}

bool USaoMenuHandGestureComponent::DetectSwipeOnSample(FSaoMenuSwipeHand& State,
	EControllerHand Hand, const FVector& Sample, double NowTime)
{
	if (!State.bHasLastSample)
	{
		State.LastSample = Sample;
		State.LastSampleTime = NowTime;
		State.bHasLastSample = true;
		return false;
	}

	const double Age = NowTime - State.LastSampleTime;
	const FVector Delta = Sample - State.LastSample;

	// Свайп: заметное движение вниз, короткий отрезок времени, малый боковой снос.
	const bool bDownEnough = (-Delta.Z) >= SwipeDistanceCm;
	const bool bFastEnough = Age > 0.0 && Age <= SwipeMaxDuration;
	const bool bSideOk = (FMath::Abs(Delta.Y) + FMath::Abs(Delta.X)) <= SwipeMaxSideDriftCm;

	bool bFired = false;
	if (State.bArmed && bDownEnough && bFastEnough && bSideOk)
	{
		// Старт свайпа — текущий якорь: ровно та точка, откуда рука пошла вниз.
		// По ней пешка поставит меню (quizy: «открываться с места начала свайпа»).
		const FVector SwipeStart = State.LastSample;
		UE_LOG(LogSaoMenuGesture, Log,
			TEXT("swipe down: %s %.1f cm in %.0f ms (grip pose held), start=(%.1f %.1f %.1f)"),
			Hand == EControllerHand::Left ? TEXT("left") : TEXT("right"), -Delta.Z, Age * 1000.0,
			SwipeStart.X, SwipeStart.Y, SwipeStart.Z);
		State.bArmed = false;
		bFired = true;
		OnSwipeDown.Broadcast(Hand, SwipeStart);
	}

	// Перевзводим, когда палец перестал идти вниз, — иначе один жест даст серию.
	if (!State.bArmed && Delta.Z >= -1.0f)
	{
		State.bArmed = true;
	}

	// Медленное движение не копим: окно истекло — якорь на текущую точку.
	if (Age > SwipeMaxDuration)
	{
		State.LastSample = Sample;
		State.LastSampleTime = NowTime;
	}

	return bFired;
}

void USaoMenuHandGestureComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const double NowTime = FPlatformTime::Seconds();

	// Отладочный самотест идёт своим путём: не зависит от трекинга контроллеров.
	if (bDebugSwipeTest)
	{
		RunDebugSwipeStep(NowTime);
		return;
	}

	// Позу «грип зажат, триггер не тронут» считает Enhanced Input в пешке
	// (IA_MenuGrip / IA_MenuTrigger) и передаёт сюда через SetSwipePoseActive.
	// Без позы жест не взводится: иначе обычный взмах рукой открывал бы меню.
	if (!bSwipePoseActive)
	{
		ResetHandStates(/*bArm=*/false);
		return;
	}

	// Обе руки считаются независимо: свайп можно делать любой (раньше побеждала
	// правая — левый жест игнорировался, если правая рука трекалась).
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const EControllerHand Hand = HandFromIndex(Index);
		FVector Sample;
		if (!SampleHandWorld(Hand, Sample))
		{
			Hands[Index].bHasLastSample = false;
			continue;
		}
		DetectSwipeOnSample(Hands[Index], Hand, Sample, NowTime);
	}
}

void USaoMenuHandGestureComponent::DebugRunSwipeTest()
{
	bDebugSwipeTest = true;
	DebugSwipeStep = 0;
	bDebugSwipeFired = false;

	// Старт — там же, где сейчас палец (если данных нет, берём точку у пешки:
	// детектору важен только ход вниз по мировой Z, а меню потом встанет сюда).
	FVector Start = FVector(0.0f, 0.0f, 120.0f);
	if (!SampleHandWorld(EControllerHand::Right, Start))
	{
		const AActor* OwnerActor = GetOwner();
		Start = (OwnerActor ? OwnerActor->GetActorLocation() : FVector::ZeroVector)
			+ FVector(0.0f, 0.0f, 60.0f);
	}
	DebugSwipeStart = Start;

	UE_LOG(LogSaoMenuGesture, Log, TEXT("swipe self-test: start (%.1f %.1f %.1f)"),
		Start.X, Start.Y, Start.Z);
}

void USaoMenuHandGestureComponent::RunDebugSwipeStep(double NowTime)
{
	const EControllerHand Hand = EControllerHand::Right;
	FSaoMenuSwipeHand& State = Hands[HandIndex(Hand)];

	if (DebugSwipeStep == 0)
	{
		// Кадр 1: якорь, как в настоящем детекторе после нажатия грипа.
		State.bArmed = true;
		State.bHasLastSample = true;
		State.LastSample = DebugSwipeStart;
		State.LastSampleTime = NowTime;
		DebugSwipeStep = 1;
		return;
	}

	// Кадр 2: 25 см вниз — заведомо больше порога 18 см, время между тиками
	// порядка 10–30 мс, то есть укладывается в окно 0.4 с.
	const FVector End = DebugSwipeStart + FVector(0.0f, 0.0f, -25.0f);
	bDebugSwipeFired = DetectSwipeOnSample(State, Hand, End, NowTime);

	bDebugSwipeTest = false;
	DebugSwipeStep = 0;
	State.bHasLastSample = false;
	State.bArmed = false;

	UE_LOG(LogSaoMenuGesture, Log, TEXT("swipe self-test: %s"),
		bDebugSwipeFired ? TEXT("PASS (меню должно открыться)") : TEXT("FAIL (свайп не распознан)"));
}

FString USaoMenuHandGestureComponent::DescribeState() const
{
	const bool bHasMeshSource = Hands[0].Mesh.IsValid() || Hands[1].Mesh.IsValid();

	FString Out = FString::Printf(TEXT("pose=%s source=%s menu=%s"),
		bSwipePoseActive ? TEXT("grip") : TEXT("off"),
		bHasMeshSource ? TEXT("hand mesh (index_03)") : TEXT("hand tracker"),
		bDebugSwipeTest ? TEXT("self-test") : TEXT("normal"));

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FSaoMenuSwipeHand& State = Hands[Index];
		const USkinnedMeshComponent* Skinned = Cast<USkinnedMeshComponent>(State.Mesh.Get());
		const TCHAR* HandName = Index == 0 ? TEXT("L") : TEXT("R");

		if (Skinned && !State.BoneName.IsNone())
		{
			// Кость показываем всегда, даже у скрытой кисти: в PIE без трекинга
			// контроллеров это единственный способ увидеть, что источник живой.
			const FVector Raw = Skinned->GetBoneLocation(State.BoneName, EBoneSpaces::WorldSpace);
			FVector Tip = FVector::ZeroVector;
			const bool bOk = SampleHandWorld(HandFromIndex(Index), Tip);
			Out += FString::Printf(TEXT(" | %s vis=%d bone=(%.1f %.1f %.1f) tip=%s"),
				HandName, Skinned->IsVisible() ? 1 : 0, Raw.X, Raw.Y, Raw.Z,
				bOk ? TEXT("ok") : TEXT("none"));
		}
		else
		{
			Out += FString::Printf(TEXT(" | %s mesh=none tip=none"), HandName);
		}
	}

	return Out;
}