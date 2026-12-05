// Copyright Epic Games, Inc. All Rights Reserved.

#include "Boar/SaoBoarAIController.h"

#include "Boar/SaoBoarCharacter.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"

namespace
{
	/** Радиус, в котором кабан считается «дома» и не выходит из Return. */
	constexpr float HomeArriveRadiusCm = 120.0f;

	/** Разница дистанций, при которой кабан перестаёт идти вплотную к игроку. */
	constexpr float AttackStandoffSlackCm = 20.0f;

	/** Имя состояния для лога: UEnum-вызов тут не нужен, а локальная версия дешевле. */
	const TCHAR* BoarStateName(ESaoBoarState State)
	{
		switch (State)
		{
		case ESaoBoarState::Idle:	return TEXT("Idle");
		case ESaoBoarState::Patrol:	return TEXT("Patrol");
		case ESaoBoarState::Chase:	return TEXT("Chase");
		case ESaoBoarState::Attack:	return TEXT("Attack");
		case ESaoBoarState::Return:	return TEXT("Return");
		case ESaoBoarState::Dead:	return TEXT("Dead");
		default:					return TEXT("?");
		}
	}
}

ASaoBoarAIController::ASaoBoarAIController()
{
	// Мозг тикает сам, но Character по culling выключает его вместе со своим
	// тиком: дальше 25 м от игрока не тикает ни тело, ни FSM.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	// Контроллер не должен прилипать к пешке: он точка логики, а не часть тела.
	bAttachToPawn = false;
}

void ASaoBoarAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	Boar = Cast<ASaoBoarCharacter>(InPawn);
	if (!Boar.IsValid())
	{
		UE_LOG(LogSaoBoar, Warning, TEXT("%s: под контролем не кабан, а %s — FSM отключена"),
			*GetNameSafe(this), *GetNameSafe(InPawn));
		return;
	}

	HomeLocation = Boar->GetHomeLocation();
	BuildPatrolPoints();
	EnterState(ESaoBoarState::Idle);
}

void ASaoBoarAIController::OnUnPossess()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WindupTimer);
		World->GetTimerManager().ClearTimer(CooldownTimer);
	}
	Boar = nullptr;
	Super::OnUnPossess();
}

void ASaoBoarAIController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Основной путь — TickBrain из ASaoBoarCharacter::Tick. Если кто-то включит
	// тик контроллера, двойного счёта не будет: TickBrain идемпотентен по кадру
	// не полностью, поэтому здесь оставляем только аварийный вызов.
	if (!bDrivenByCharacter)
	{
		TickBrain(DeltaSeconds);
	}
}

void ASaoBoarAIController::TickBrain(float DeltaSeconds)
{
	LastDeltaSeconds = DeltaSeconds;

	ASaoBoarCharacter* B = Boar.Get();
	if (!B)
	{
		return;
	}

	// Смерть важнее любых состояний: мёртвый кабан не ходит и не кусается.
	if (B->IsDead())
	{
		if (State != ESaoBoarState::Dead)
		{
			NotifyBoarDied();
		}
		return;
	}

	if (!B->IsBrainAwake())
	{
		// Страховка: тик уже должен был выключиться вместе с телом.
		return;
	}

	// Агро общее для всех состояний, кроме боя: игрок вошёл в радиус погони и
	// виден -> бросаем патруль/возврат.
	if (State != ESaoBoarState::Chase && State != ESaoBoarState::Attack)
	{
		if (B->IsPlayerWithin(B->GetChaseRadiusCm()) && B->HasLineOfSightToPlayer())
		{
			EnterState(ESaoBoarState::Chase);
		}
	}

	UpdateStuck(DeltaSeconds);

	switch (State)
	{
	case ESaoBoarState::Idle:		TickIdle(DeltaSeconds);		break;
	case ESaoBoarState::Patrol:		TickPatrol(DeltaSeconds);	break;
	case ESaoBoarState::Chase:		TickChase(DeltaSeconds);	break;
	case ESaoBoarState::Attack:		TickAttack(DeltaSeconds);	break;
	case ESaoBoarState::Return:		TickReturn(DeltaSeconds);	break;
	case ESaoBoarState::Dead:
	default:
		break;
	}
}

void ASaoBoarAIController::TickIdle(float DeltaSeconds)
{
	(void)DeltaSeconds;
	ASaoBoarCharacter* B = Boar.Get();
	if (!B)
	{
		return;
	}

	B->SetLookTarget(nullptr);

	const UWorld* World = GetWorld();
	if (!World || World->GetTimeSeconds() < NextDecisionTime)
	{
		return;
	}

	if (PatrolPoints.Num() > 0)
	{
		EnterState(ESaoBoarState::Patrol);
	}
	else
	{
		// Патруля нет (точек не построили) — просто ждём следующего решения.
		NextDecisionTime = World->GetTimeSeconds() + IdleSeconds;
	}
}

void ASaoBoarAIController::TickPatrol(float DeltaSeconds)
{
	(void)DeltaSeconds;
	ASaoBoarCharacter* B = Boar.Get();
	if (!B || PatrolPoints.Num() == 0)
	{
		EnterState(ESaoBoarState::Idle);
		return;
	}

	PatrolIndex = FMath::Clamp(PatrolIndex, 0, PatrolPoints.Num() - 1);
	B->SetLookTarget(nullptr);   // морда по вектору движения

	if (MoveTowards(PatrolPoints[PatrolIndex]))
	{
		PatrolIndex = (PatrolIndex + 1) % PatrolPoints.Num();
		EnterState(ESaoBoarState::Idle);
		return;
	}

	// Упёрся в стену дольше терпения: без NavMesh обходить нечем, поэтому
	// просто меняем точку и идём дальше.
	if (StuckAccumSeconds > StuckSecondsToGiveUp)
	{
		PatrolIndex = (PatrolIndex + 1) % PatrolPoints.Num();
		StuckAccumSeconds = 0.0f;
		UE_LOG(LogSaoBoar, Verbose, TEXT("%s: застрял на патруле, беру точку %d"),
			*GetNameSafe(B), PatrolIndex);
	}
}

void ASaoBoarAIController::TickChase(float DeltaSeconds)
{
	ASaoBoarCharacter* B = Boar.Get();
	if (!B)
	{
		return;
	}

	AActor* Player = B->GetPlayerTarget();
	if (!Player)
	{
		B->SetLookTarget(nullptr);
		EnterState(ESaoBoarState::Return);
		return;
	}

	B->SetLookTarget(Player);

	const float Distance = B->GetPlayerDistanceCm();
	if (Distance > B->GetChaseRadiusCm() * LoseTargetMultiplier)
	{
		UE_LOG(LogSaoBoar, Verbose, TEXT("%s: цель потеряна (%.0f см)"), *GetNameSafe(B), Distance);
		B->SetLookTarget(nullptr);
		EnterState(ESaoBoarState::Return);
		return;
	}

	// Удар только вплотную и по прямой видимости; кулдаун держит темп.
	if (bAttackCooldownReady
		&& Distance <= B->GetAttackReachCm()
		&& B->HasLineOfSightToPlayer())
	{
		EnterState(ESaoBoarState::Attack);
		return;
	}

	// Если до цели осталось меньше вытянутой руки — не влезаем в неё, стоим.
	if (Distance <= B->GetAttackReachCm() - AttackStandoffSlackCm)
	{
		return;
	}

	// Обход препятствия: если кабан упёрся (скорость почти ноль), идём боком,
// иначе он навсегда застревает за кольцом декора вокруг площади.
	if (StuckAccumSeconds > 0.35f)
	{
		FVector ToTarget = Player->GetActorLocation() - B->GetActorLocation();
		ToTarget.Z = 0.0f;
		const FVector Forward = ToTarget.GetSafeNormal();
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward).GetSafeNormal();
		const UWorld* World = B->GetWorld();
		const double TimeSeconds = World ? World->GetTimeSeconds() : 0.0;
		const float Sign = (FMath::Fmod(TimeSeconds, 2.0) < 1.0) ? 1.0f : -1.0f;
		MoveTowards(B->GetActorLocation() + Side * Sign * 400.0f);
		return;
	}

	MoveTowards(Player->GetActorLocation());
	(void)DeltaSeconds;
}

void ASaoBoarAIController::TickAttack(float DeltaSeconds)
{
	// Атака — это два таймера (замах и кулдаун) и никакого движения.
	(void)DeltaSeconds;
}

void ASaoBoarAIController::TickReturn(float DeltaSeconds)
{
	(void)DeltaSeconds;
	ASaoBoarCharacter* B = Boar.Get();
	if (!B)
	{
		return;
	}

	B->SetLookTarget(nullptr);

	if (MoveTowards(HomeLocation))
	{
		EnterState(ESaoBoarState::Idle);
		return;
	}

	if (StuckAccumSeconds > StuckSecondsToGiveUp)
	{
		// Дом недостижим (препятствие): остаёмся стоять, не долбясь в стену.
		UE_LOG(LogSaoBoar, Verbose, TEXT("%s: не могу вернуться домой, стою"), *GetNameSafe(B));
		EnterState(ESaoBoarState::Idle);
	}
}

bool ASaoBoarAIController::MoveTowards(const FVector& Destination)
{
	ASaoBoarCharacter* B = Boar.Get();
	if (!B)
	{
		return true;
	}

	FVector Delta = Destination - B->GetActorLocation();
	Delta.Z = 0.0f;

	const float Distance = static_cast<float>(Delta.Size());
	if (Distance <= ArriveRadiusCm)
	{
		return true;
	}

	UCharacterMovementComponent* Move = B->GetCharacterMovement();
	if (Move && Move->MovementMode == MOVE_None)
	{
		// Движение отключено (например, SaoBoar.Freeze или смерть) — не смещаем.
		return false;
	}

	// При наличии контроллера двигаемся только через AddMovementInput: CharacterMovement
	// сам разгоняет и тормозит кабана в пределах MaxWalkSpeed со свипами по полу и стенам.
	const FVector Direction = Delta / Distance;
	if (B->GetController() != nullptr && Move)
	{
		B->AddMovementInput(Direction, 1.0f);
	}
	else if (B->GetController() == nullptr && LastDeltaSeconds > KINDA_SMALL_NUMBER)
	{
		// Страховка только если контроллер снят: свип-смещение без NavMesh.
		const float SpeedCmPerSecond = Move ? Move->MaxWalkSpeed : B->RunSpeedCmPerSecond;
		const float StepCm = SpeedCmPerSecond * LastDeltaSeconds;
		B->AddActorWorldOffset(Direction * StepCm, true);
	}
	return false;
}

void ASaoBoarAIController::UpdateStuck(float DeltaSeconds)
{
	const ASaoBoarCharacter* B = Boar.Get();
	if (!B)
	{
		return;
	}

	if (B->GetVelocity().SizeSquared2D() < FMath::Square(StuckSpeedCmPerSecond))
	{
		StuckAccumSeconds += DeltaSeconds;
	}
	else
	{
		StuckAccumSeconds = 0.0f;
	}
}

void ASaoBoarAIController::EnterState(ESaoBoarState NewState)
{
	if (State == NewState)
	{
		return;
	}

	ASaoBoarCharacter* B = Boar.Get();
	const ESaoBoarState Previous = State;
	State = NewState;
	StuckAccumSeconds = 0.0f;

	UWorld* World = GetWorld();
	FTimerManager* Timers = World ? &World->GetTimerManager() : nullptr;

	switch (NewState)
	{
	case ESaoBoarState::Idle:
		if (B)
		{
			B->SetLookTarget(nullptr);
			B->StopAttackWindup();
		}
		NextDecisionTime = (World ? World->GetTimeSeconds() : 0.0) + IdleSeconds;
		break;

	case ESaoBoarState::Patrol:
		if (B)
		{
			B->SetLookTarget(nullptr);
		}
		break;

	case ESaoBoarState::Attack:
		if (B && Timers)
		{
			// Замах 0.45 с: движение стоп, корпус приседает (поза в персонаже).
			B->PlayAttackWindup();
			Timers->SetTimer(WindupTimer, this, &ASaoBoarAIController::OnWindupFinished,
				B->GetWindupSeconds(), false);
		}
		break;

	case ESaoBoarState::Return:
		if (B)
		{
			B->SetLookTarget(nullptr);
			B->StopAttackWindup();
		}
		break;

	case ESaoBoarState::Dead:
		if (Timers)
		{
			Timers->ClearTimer(WindupTimer);
			Timers->ClearTimer(CooldownTimer);
		}
		if (B)
		{
			B->SetLookTarget(nullptr);
			B->StopAttackWindup();
		}
		break;

	case ESaoBoarState::Chase:
	default:
		if (B)
		{
			B->StopAttackWindup();
			// Рык только на входе в погоню: переход Attack -> Chase — это уже знакомый бой.
			if (NewState == ESaoBoarState::Chase && Previous != ESaoBoarState::Attack)
			{
				B->PlayAggroRoar();
			}
		}
		break;
	}

	UE_LOG(LogSaoBoar, Verbose, TEXT("%s: FSM %s -> %s"), *GetNameSafe(B),
		BoarStateName(Previous), BoarStateName(NewState));
}

void ASaoBoarAIController::OnWindupFinished()
{
	ASaoBoarCharacter* B = Boar.Get();
	if (!B || B->IsDead())
	{
		return;
	}

	B->StopAttackWindup();

	// Удар засчитывается, только если цель всё ещё в вытянутой руке и видна:
	// игрок успел отступить — замах ушёл в воздух (это и есть «уклонение»).
	if (B->IsPlayerWithin(B->GetAttackReachCm() + AttackStandoffSlackCm) && B->HasLineOfSightToPlayer())
	{
		B->ApplyBite();
	}

	bAttackCooldownReady = false;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(CooldownTimer, this,
			&ASaoBoarAIController::OnCooldownFinished, B->GetAttackCooldownSeconds(), false);
	}

	if (State == ESaoBoarState::Attack)
	{
		EnterState(ESaoBoarState::Chase);
	}
}

void ASaoBoarAIController::OnCooldownFinished()
{
	bAttackCooldownReady = true;
}

void ASaoBoarAIController::BuildPatrolPoints()
{
	PatrolPoints.Reset();

	ASaoBoarCharacter* B = Boar.Get();
	if (!B || B->GetPatrolPointCount() <= 0)
	{
		return;
	}

	const float Radius = FMath::Min(B->GetPatrolRadiusCm(), MaxDistanceFromHomeCm);
	const int32 Count = B->GetPatrolPointCount();

	for (int32 Index = 0; Index < Count; ++Index)
	{
		// Детерминированная раскладка: рандом в тике дал бы «дёргание» точки.
		const float Angle = (2.0f * PI * Index) / Count + PI * 0.25f;
		PatrolPoints.Add(HomeLocation + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f) * Radius);
	}

	PatrolIndex = 0;
}

void ASaoBoarAIController::NotifyWoke()
{
	if (State == ESaoBoarState::Dead)
	{
		// После респавна FSM должна выйти из Dead, иначе кабан стоит вечно,
		// а кулдаун укуса мог остаться снятым (нашёл ревьюер, HIGH).
		EnterState(ESaoBoarState::Idle);
		bAttackCooldownReady = true;
	}

	ASaoBoarCharacter* B = Boar.Get();
	if (!B)
	{
		return;
	}

	StuckAccumSeconds = 0.0f;

	// Проснулись не дома — сначала возвращаемся: иначе кабан «телепортом»
	// продолжил бы патруль вокруг нуля.
	const float HomeDistance = static_cast<float>(
		FVector::Dist2D(B->GetActorLocation(), HomeLocation));
	EnterState(HomeDistance > HomeArriveRadiusCm ? ESaoBoarState::Return : ESaoBoarState::Idle);
}

void ASaoBoarAIController::NotifyAggro(AActor* Provoker)
{
	if (State == ESaoBoarState::Dead || State == ESaoBoarState::Chase || State == ESaoBoarState::Attack)
	{
		return;
	}

	UE_LOG(LogSaoBoar, Verbose, TEXT("%s: агро по урону от %s"), *GetNameSafe(Boar.Get()),
		*GetNameSafe(Provoker));
	EnterState(ESaoBoarState::Chase);
}

void ASaoBoarAIController::NotifyBoarDied()
{
	EnterState(ESaoBoarState::Dead);
}