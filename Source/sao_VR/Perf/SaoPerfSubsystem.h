// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SaoPerfSubsystem.generated.h"

class FAutoConsoleCommand;

/**
 * Замер производительности для PCVR-бенчмарков.
 *
 * Зачем: без числа нельзя отличить «стало лучше» от «показалось». Подсистема
 * пишет в Saved/Profiling CSV с покадровыми frame/game/render/GPU-временами,
 * а по завершении — сводку (avg/median/p95/max). В обычной игре выключена и
 * не тикает; включается только командой SaoPerf.Start или запуском с -SaoPerf.
 *
 * Почему UWorldSubsystem, а не Actor: замер не должен зависеть от уровня,
 * пешки или геймплея; мир даёт ровно один экземпляр на игру/PIE.
 *
 * Запуск бенчмарка (standalone, без шлема, но в стерео):
 *   sao_VR.exe -nohmd -emulatestereo -SaoPerf -SaoPerfSeconds=30 -SaoPerfWarmup=5 -SaoPerfLabel=baseline
 * Разрешение задаётся read-only cvar'ами r.StereoEmulationWidth/Height (2064x2208 на глаз).
 */
UCLASS()
class SAO_VR_API USaoPerfSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	USaoPerfSubsystem();

	// UWorldSubsystem: только игровые миры и PIE, чтобы редакторский мир не тикал зря.
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

	// USubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	/** Начать запись. Повторный вызов перезапускает замер с новым ярлыком. */
	void StartCapture(const FString& Label);

	/** Остановить запись и записать CSV/сводку в Saved/Profiling. */
	void StopCapture();

	/** Напечатать текущее состояние в лог. */
	void LogStatus() const;

	/** Паспорт профиля: env (старт) или env_end (конец capture, после -ExecCmds). */
	void LogPassport(const TCHAR* PhaseSuffix);

private:
	void HandleStartCommand(const TArray<FString>& Args);
	void HandleStopCommand(const TArray<FString>& Args);
	void HandleStatusCommand(const TArray<FString>& Args);

	void WriteCapture();
	static float Percentile(TArray<float> Values, float P);
	static FString SanitizeLabel(const FString& InLabel);
	static FString FormatFloat(float Value);

	bool bRunning = false;
	double CaptureStartTime = 0.0;
	double CaptureSeconds = 30.0;
	double WarmupSeconds = 5.0;
	bool bAutoExit = false;
	// -SaoPerfCandidate: замер намеренно идёт вне контракта качества (сниженные
	// MSAA/ScreenPercentage/VRS ради гейта 90 FPS). Контракт не отключается,
	// но пишется Warning вместо Error, чтобы не путать кандидата с поломкой.
	bool bCandidateProfile = false;
	FString CaptureLabel;

	// Покадровые выборки. 30 секунд на 120 fps — это ~3600 значений на массив,
	// поэтому пишем их в память и сохраняем один раз в конце, а не в кадре.
	TArray<float> FrameMs;
	TArray<float> GameMs;
	TArray<float> RenderMs;
	TArray<float> GpuMs;
	// GNumDrawCallsRHI[0] / GNumPrimitivesDrawnRHI[0] на кадр: бюджет города
	// (p95 draw calls и primitives) снимается из этих массивов, а не из снимка
	// последнего кадра — см. Tick().
	TArray<float> DrawCalls;
	TArray<float> Primitives;

	double LastStatusLogTime = 0.0;

	// FAutoConsoleCommand — не UObject, живёт до Deinitialize. Сырые указатели
	// выбраны намеренно: TUniquePtr с неполным типом в заголовке требует
	// законченного типа в каждом TU, где генерируется деструктор.
	FAutoConsoleCommand* StartCommand = nullptr;
	FAutoConsoleCommand* StopCommand = nullptr;
	FAutoConsoleCommand* StatusCommand = nullptr;
};