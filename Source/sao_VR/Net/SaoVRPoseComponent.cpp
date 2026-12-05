// Copyright Epic Games, Inc. All Rights Reserved.

#include "Net/SaoVRPoseComponent.h"

#include "Engine/EngineBaseTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Logging/SaoLogMacros.h"
#include "Net/UnrealNetwork.h"

bool FSaoVRPoseSnapshot::ValidateAgainst(const FSaoVRPoseSnapshot& Prev, const FSaoVRPoseSnapshot& Next)
{
	// Снимок без флага валидности позы не несёт: принимать нечего.
	if (!Next.bValid)
	{
		return false;
	}

	// Первый принятый снимок: базы для оценки скорости ещё нет, берём как есть.
	if (!Prev.bValid)
	{
		return true;
	}

	// Шаг времени. Ноль и отрицательное значение — нарушение порядка: unreliable-транспорт
	// может переставить пакеты, а буфер интерполяции обязан оставаться монотонным.
	const double StepSeconds = Next.ServerTimeSeconds - Prev.ServerTimeSeconds;
	if (StepSeconds <= 0.0)
	{
		return false;
	}

	// Долгую паузу (загрузка, лаг) не превращаем в разрешение на произвольный скачок.
	const double BoundedStepSeconds = FMath::Min(StepSeconds, MaxValidateStepSeconds);

	// Голова: 10 м/с с запасом покрывает бег и резкий присед, но не перенос через полкарты.
	if (FVector::Dist(Prev.HeadLocation, Next.HeadLocation) > MaxHeadSpeedCmPerSec * BoundedStepSeconds)
	{
		return false;
	}

	// Кисти: 40 м/с — рывок руки в ударе; выше этого — уже телепорт.
	if (FVector::Dist(Prev.LeftHandLocation, Next.LeftHandLocation) > MaxHandSpeedCmPerSec * BoundedStepSeconds)
	{
		return false;
	}

	if (FVector::Dist(Prev.RightHandLocation, Next.RightHandLocation) > MaxHandSpeedCmPerSec * BoundedStepSeconds)
	{
		return false;
	}

	return true;
}

USaoVRPoseComponent::USaoVRPoseComponent()
{
	// Копим время сами: TickInterval = 0, а отправка привязана к SendIntervalSeconds (25 Гц),
	// поэтому частота кадров на трафик не влияет.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.0f;

	// Без этого не работают ни Server-RPC, ни Replicated-свойство.
	SetIsReplicatedByDefault(true);
}

void USaoVRPoseComponent::BeginPlay()
{
	Super::BeginPlay();

	// Фиксированный буфер: дальше PushSnapshot память не выделяет.
	History.Reserve(MaxHistoryEntries);
}

void USaoVRPoseComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(USaoVRPoseComponent, ServerPose);
}

void USaoVRPoseComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const UWorld* World = GetWorld();
	if (!World || GetNetMode() == NM_Standalone)
	{
		// Одиночная игра или компонент вне мира: сетевой слой не нужен, выходим сразу.
		return;
	}

	SendAccumulator += DeltaTime;
	if (SendAccumulator < SendIntervalSeconds)
	{
		return;
	}

	SendAccumulator -= SendIntervalSeconds;

	// Один снимок за тик: после лага остаток сбрасываем, иначе уйдёт пачка пакетов.
	if (SendAccumulator >= SendIntervalSeconds)
	{
		SendAccumulator = 0.0f;
	}

	const AActor* Owner = GetOwner();
	const bool bIsAuthority = Owner != nullptr && Owner->GetLocalRole() == ROLE_Authority;
	if (!bIsAuthority && LastCaptured.bValid)
	{
		// Шлёт только владелец рига; на сервере отправлять некому, он сам приёмник.
		// До первого CaptureFromRig снимка нет — RPC не тратим впустую.
		ServerSendPose(LastCaptured);
	}

	// Свой буфер ведём только на авторитете. Причина — часы: у клиента LastCaptured
	// штампуется его собственными часами, а History обязан жить в серверной шкале,
	// иначе OnRep-снимки и локальные снимки не складываются в монотонный ряд и скобка
	// для интерполяции не находится. Клиент заполняет History исключительно из OnRep.
	if (bIsAuthority)
	{
		PushSnapshot(LastCaptured);
	}
}

void USaoVRPoseComponent::CaptureFromRig(const FVector& HeadLoc, const FRotator& HeadRot,
	const FVector& LeftLoc, const FRotator& LeftRot,
	const FVector& RightLoc, const FRotator& RightRot,
	float LeftGrip, float LeftTrigger, float RightGrip, float RightTrigger)
{
	const UWorld* World = GetWorld();

	LastCaptured.ServerTimeSeconds = World ? World->GetTimeSeconds() : 0.0;

	LastCaptured.HeadLocation = HeadLoc;
	LastCaptured.HeadRotation = HeadRot;
	LastCaptured.LeftHandLocation = LeftLoc;
	LastCaptured.LeftHandRotation = LeftRot;
	LastCaptured.RightHandLocation = RightLoc;
	LastCaptured.RightHandRotation = RightRot;

	// Источники осей бывают шумные (аналоговый курок, хват) — держим строго 0..1.
	LastCaptured.LeftGrip = FMath::Clamp(LeftGrip, 0.0f, 1.0f);
	LastCaptured.LeftTrigger = FMath::Clamp(LeftTrigger, 0.0f, 1.0f);
	LastCaptured.RightGrip = FMath::Clamp(RightGrip, 0.0f, 1.0f);
	LastCaptured.RightTrigger = FMath::Clamp(RightTrigger, 0.0f, 1.0f);

	// Без мира время снимка неизвестно, и такой снимок нельзя ни отправить, ни разложить
	// по буферу — помечаем невалидным, сервер и PushSnapshot его отбросят.
	LastCaptured.bValid = World != nullptr;
}

void USaoVRPoseComponent::ServerSendPose_Implementation(FSaoVRPoseSnapshot Pose)
{
	if (!Pose.bValid)
	{
		return;
	}

	// Порядок здесь принципиален: ВАЛИДАЦИЯ -> ШТАМП -> ХРАНЕНИЕ.
	//
	// 1) Валидация — до перештамповки и строго в часах отправителя. Скорость имеет смысл
	//    только когда Prev и Next измерены одной и той же шкалой, а ServerPose уже несёт
	//    серверный штамп. Поэтому из ServerPose берём только позиции предыдущей принятой
	//    позы, а время подставляем из последнего клиентского снимка.
	FSaoVRPoseSnapshot Baseline = ServerPose;
	Baseline.ServerTimeSeconds = LastAcceptedSenderTimeSeconds;

	if (!FSaoVRPoseSnapshot::ValidateAgainst(Baseline, Pose))
	{
		// Отказ — событие редкое и диагностически важное, но не повод флудить лог:
		// троттлинг раз в секунду, формат строки вычисляется только если она проходит.
		SAO_LOG_THROTTLED(LogSaoNetwork, Warning, 1.0,
			TEXT("ServerSendPose: поза отклонена (невалидный снимок или скачок быстрее порога)"));
		return;
	}

	LastAcceptedSenderTimeSeconds = Pose.ServerTimeSeconds;

	// 2) Штамп — серверные часы. Дальше поза расходится по всем клиентам, и единственная
	//    шкала, общая для всех, — серверная; клиентский штамп у каждого свой.
	const UWorld* World = GetWorld();
	Pose.ServerTimeSeconds = World ? World->GetTimeSeconds() : 0.0;

	// 3) Хранение — уже в серверном домене времени.
	ServerPose = Pose;

	// Сервер не получает OnRep для собственных изменений, поэтому буфер обновляем вручную:
	// иначе серверная логика не увидела бы позу этого игрока.
	PushSnapshot(ServerPose);
}

void USaoVRPoseComponent::OnRep_ServerPose()
{
	PushSnapshot(ServerPose);
}

void USaoVRPoseComponent::PushSnapshot(const FSaoVRPoseSnapshot& Pose)
{
	if (!Pose.bValid)
	{
		return;
	}

	// Устаревший снимок (перестановка пакетов, эхо собственной позы через сервер)
	// не пускаем: буфер обязан быть монотонным, иначе скобка в интерполяции не найдётся.
	if (History.Num() > 0 && Pose.ServerTimeSeconds <= History.Last().ServerTimeSeconds)
	{
		return;
	}

	History.Add(Pose);

	if (History.Num() > MaxHistoryEntries)
	{
		// Reserve(MaxHistoryEntries) в BeginPlay: сдвиг без выделения и без усадки массива.
		History.RemoveAt(0, EAllowShrinking::No);
	}

	LastServerTimeSeconds = Pose.ServerTimeSeconds;

	// Локальный момент получения: единственное, что нужно, чтобы посчитать «сейчас»
	// в серверной шкале (см. SampleInterpolatedPose). Новых полей в сети не добавляет.
	const UWorld* World = GetWorld();
	if (World)
	{
		LastReceiveWorldSeconds = World->GetTimeSeconds();
	}
}

bool USaoVRPoseComponent::SampleInterpolatedPose(float InterpDelaySeconds, FSaoVRPoseSnapshot& OutPose) const
{
	if (History.Num() < 2)
	{
		return false;
	}

	// «Сейчас» в СЕРВЕРНОЙ шкале времени: штамп самого свежего снимка плюс сколько прошло
	// с момента его получения по локальным часам. После перештамповки в
	// ServerSendPose_Implementation все записи History — серверные, поэтому шкала одна
	// у всех участников, и GetInterpDelaySeconds() означает реальную задержку
	// воспроизведения, одинаковую для любого удалённого игрока. Накопленное сетевое
	// запаздывание уже входит в «сейчас»: раньше оно молча добавлялось к задержке.
	// Локальные часы и часы сервера идут с одинаковой скоростью — смещения не набирается.
	double NowServerTime = LastServerTimeSeconds;
	if (const UWorld* World = GetWorld())
	{
		NowServerTime = LastServerTimeSeconds
			+ FMath::Max(0.0, World->GetTimeSeconds() - LastReceiveWorldSeconds);
	}

	const double TargetTime = NowServerTime - FMath::Max(0.0, static_cast<double>(InterpDelaySeconds));

	const int32 NewestIndex = History.Num() - 1;

	// Цель за пределами буфера (задержка больше истории или снимков ещё мало) — отдаём
	// ближайший край. Возвращаем true: поза валидна, просто без сглаживания.
	if (TargetTime <= History[0].ServerTimeSeconds)
	{
		OutPose = History[0];
		return true;
	}

	if (TargetTime >= History[NewestIndex].ServerTimeSeconds)
	{
		OutPose = History[NewestIndex];
		return true;
	}

	// Идём с конца: цель почти всегда у хвоста буфера.
	for (int32 Index = NewestIndex - 1; Index >= 0; --Index)
	{
		const FSaoVRPoseSnapshot& Older = History[Index];
		if (TargetTime < Older.ServerTimeSeconds)
		{
			continue;
		}

		const FSaoVRPoseSnapshot& Newer = History[Index + 1];
		const double SpanSeconds = Newer.ServerTimeSeconds - Older.ServerTimeSeconds;
		const double Alpha = SpanSeconds > 0.0
			? FMath::Clamp((TargetTime - Older.ServerTimeSeconds) / SpanSeconds, 0.0, 1.0)
			: 1.0;

		// Скаляры (грип/курок) и флаг берём из младшего снимка, координаты — сглаживаем.
		OutPose = Older;
		OutPose.ServerTimeSeconds = TargetTime;

		OutPose.HeadLocation = FMath::Lerp(FVector(Older.HeadLocation), FVector(Newer.HeadLocation), Alpha);
		OutPose.HeadRotation = FQuat::Slerp(Older.HeadRotation.Quaternion(), Newer.HeadRotation.Quaternion(), Alpha).Rotator();

		OutPose.LeftHandLocation = FMath::Lerp(FVector(Older.LeftHandLocation), FVector(Newer.LeftHandLocation), Alpha);
		OutPose.LeftHandRotation = FQuat::Slerp(Older.LeftHandRotation.Quaternion(), Newer.LeftHandRotation.Quaternion(), Alpha).Rotator();

		OutPose.RightHandLocation = FMath::Lerp(FVector(Older.RightHandLocation), FVector(Newer.RightHandLocation), Alpha);
		OutPose.RightHandRotation = FQuat::Slerp(Older.RightHandRotation.Quaternion(), Newer.RightHandRotation.Quaternion(), Alpha).Rotator();

		OutPose.LeftGrip = FMath::Lerp(Older.LeftGrip, Newer.LeftGrip, static_cast<float>(Alpha));
		OutPose.LeftTrigger = FMath::Lerp(Older.LeftTrigger, Newer.LeftTrigger, static_cast<float>(Alpha));
		OutPose.RightGrip = FMath::Lerp(Older.RightGrip, Newer.RightGrip, static_cast<float>(Alpha));
		OutPose.RightTrigger = FMath::Lerp(Older.RightTrigger, Newer.RightTrigger, static_cast<float>(Alpha));

		OutPose.bValid = true;
		return true;
	}

	// Недостижимо: при TargetTime внутри диапазона скобка всегда находится.
	OutPose = History[NewestIndex];
	return true;
}