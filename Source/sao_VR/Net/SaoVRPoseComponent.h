// Copyright Epic Games, Inc. All Rights Reserved.
//
// Репликация позы VR-рига: клиент-владелец шлёт снимок 25 раз в секунду, сервер его
// валидирует и раздаёт остальным, клиенты сглаживают позу по локальному буферу History.
//
// Компонент в этом срезе НАМЕРЕННО ни к какой пешке не прикреплён: код аддитивный и
// инертный, включается отдельной задачей. В одиночной игре TickComponent выходит на
// первой же проверке мира и не делает ничего.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Net/SaoVRPoseSnapshot.h"
#include "SaoVRPoseComponent.generated.h"

class AActor;
class UWorld;

/**
 * Сетевая поза VR-игрока: отправка, валидация, буфер и интерполяция.
 *
 * Разделение ролей:
 *   - клиент-владелец: CaptureFromRig каждый кадр, отправка ServerSendPose на 25 Гц
 *     (Server, Unreliable — потеря пакета не страшна, следующий догонит);
 *   - сервер: приём в ServerSendPose_Implementation, отказ по bValid и ValidateAgainst,
 *     затем перештамповка на серверное время и запись в реплицируемое ServerPose;
 *   - все клиенты: OnRep_ServerPose кладёт снимок в History, SampleInterpolatedPose
 *     возвращает позу «сейчас минус задержка» для плавной картинки удалённого игрока.
 *
 * ЕДИНАЯ ШКАЛА ВРЕМЕНИ: в History и в ServerPose попадают только серверные штампы.
 * Клиентский снимок в буфер не кладётся — смешав часы владельца и сервера, интерполяция
 * промахивалась бы мимо скобки, а задержка означала бы разное у разных игроков.
 *
 * Стоимость в кадре:
 *   - standalone / компонент вне мира — одна проверка указателя и net mode, дальше return;
 *   - сеть — один инкремент накопителя за кадр, реальная работа (RPC + запись в буфер)
 *     только на 25 Гц. Аллокаций в Tick нет: History зарезервирован в BeginPlay.
 */
UCLASS(ClassGroup = (Sao), meta = (BlueprintSpawnableComponent))
class SAO_VR_API USaoVRPoseComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USaoVRPoseComponent();

	/** Интервал отправки и записи в буфер, с (25 Гц). */
	static constexpr float SendIntervalSeconds = 0.04f;

	/** Размер буфера интерполяции: 32 * 40 мс ≈ 1.28 с истории. */
	static constexpr int32 MaxHistoryEntries = 32;

	/** Задержка воспроизведения позы удалённого игрока, с. */
	float GetInterpDelaySeconds() const { return 0.12f; }

	/**
	 * Снять позу с рига (мировые координаты головы и кистей, оси 0..1).
	 * Вызывается там, где риг реально есть: у клиента-владельца и на listen-сервере.
	 *
	 * ВАЖНАЯ АСИММЕТРИЯ ЧАСОВ: у снимка, который снимается здесь, ServerTimeSeconds —
	 * это часы того, кто снимает (у клиента — клиентские). Серверный ServerPose наоборот
	 * всегда несёт серверный штамп. Не путать: наружу (и в History) уходят только
	 * серверные штампы, клиентские живут до отправки и служат лишь для проверки
	 * монотонности и скорости на сервере.
	 */
	void CaptureFromRig(const FVector& HeadLoc, const FRotator& HeadRot,
		const FVector& LeftLoc, const FRotator& LeftRot,
		const FVector& RightLoc, const FRotator& RightRot,
		float LeftGrip, float LeftTrigger, float RightGrip, float RightTrigger);

	/** RPC владельца: сервер принимает позу только после ValidateAgainst. */
	UFUNCTION(Server, Unreliable)
	void ServerSendPose(FSaoVRPoseSnapshot Pose);

	/** Последняя поза, принятая сервером (на клиенте приезжает репликацией). */
	const FSaoVRPoseSnapshot& GetLatestServerPose() const { return ServerPose; }

	/**
	 * Поза на момент «сейчас минус InterpDelaySeconds» по буферу History.
	 * false — в буфере меньше двух снимков, интерполировать нечего.
	 */
	bool SampleInterpolatedPose(float InterpDelaySeconds, FSaoVRPoseSnapshot& OutPose) const;

protected:
	virtual void BeginPlay() override;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Клиент получил принятую сервером позу — кладём её в буфер интерполяции. */
	UFUNCTION()
	void OnRep_ServerPose();

	/** Запись в буфер интерполяции: только монотонные по времени снимки, максимум 32. */
	void PushSnapshot(const FSaoVRPoseSnapshot& Pose);

private:
	/**
	 * Поза, принятая сервером. ServerTimeSeconds здесь ВСЕГДА в серверных часах:
	 * сервер перештамповывает снимок перед сохранением, поэтому у всех клиентов одна
	 * шкала времени и задержка воспроизведения означает одно и то же у всех.
	 */
	UPROPERTY(ReplicatedUsing = OnRep_ServerPose)
	FSaoVRPoseSnapshot ServerPose;

	/**
	 * Последний снимок с рига (не реплицируется). ServerTimeSeconds здесь — часы
	 * владельца, а не сервера: это то, что мы отправляем, и до сервера оно не доходит.
	 */
	FSaoVRPoseSnapshot LastCaptured;

	/** Буфер интерполяции, отсортирован по времени. Резервируется в BeginPlay. */
	TArray<FSaoVRPoseSnapshot> History;

	/** Накопитель отправки: держит 25 Гц при любой частоте кадров. */
	float SendAccumulator = 0.f;

	/** Время самого свежего снимка в History — в серверном домене времени. */
	double LastServerTimeSeconds = 0.0;

	/** Локальное время получения самого свежего снимка: из него считается «сейчас». */
	double LastReceiveWorldSeconds = 0.0;

	/**
	 * Время последнего принятого снимка в часах ОТПРАВИТЕЛЯ. Нужно только для валидации
	 * скорости: сравнивать два снимка можно лишь в одной шкале, а ServerPose уже
	 * перештампован сервером. Не реплицируется.
	 */
	double LastAcceptedSenderTimeSeconds = 0.0;
};