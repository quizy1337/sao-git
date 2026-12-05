// Copyright Epic Games, Inc. All Rights Reserved.

#include "Perf/SaoPerfSubsystem.h"

#include "CoreGlobals.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RenderTimer.h"
#include "RHIStats.h"
#include "Stats/Stats.h"

// Движок экспортирует эти глобалы (UnrealEngine.cpp: ENGINE_API float GAverageFPS/GAverageMS).
// Они обновляются в CalculateFPSTimings() каждый кадр и не требуют включённого stat unit.
extern ENGINE_API float GAverageFPS;
extern ENGINE_API float GAverageMS;

namespace
{
	int32 CVarInt(const TCHAR* Name, int32 DefaultValue)
	{
		const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name);
		return CVar ? CVar->GetInt() : DefaultValue;
	}

	float CVarFloat(const TCHAR* Name, float DefaultValue)
	{
		const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name);
		return CVar ? CVar->GetFloat() : DefaultValue;
	}
}

DEFINE_LOG_CATEGORY_STATIC(LogSaoPerf, Log, All);

USaoPerfSubsystem::USaoPerfSubsystem()
{
	// Тикать будет только во время замера: IsTickable() возвращает bRunning.
	// Это важно для VR: в обычной игре подсистема не должна стоить ни такта.
}

bool USaoPerfSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	// Только игра и PIE. Редакторский мир и preview-миры не должны платить за замер.
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void USaoPerfSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	const TCHAR* CmdLine = FCommandLine::Get();

	// Осознанный candidate-профиль (сниженные MSAA/разрешение/VRS под гейт 90 FPS).
	bCandidateProfile = FParse::Param(CmdLine, TEXT("SaoPerfCandidate"));

	// Параметры читаются один раз при старте мира: так бенчмарк воспроизводим
	// одной командой, без ручных консольных действий.
	FString Label = TEXT("auto");
	FParse::Value(CmdLine, TEXT("SaoPerfLabel="), Label);

	float Seconds = 30.0f;
	FParse::Value(CmdLine, TEXT("SaoPerfSeconds="), Seconds);
	CaptureSeconds = FMath::Max(0.0f, Seconds);

	float Warmup = 5.0f;
	FParse::Value(CmdLine, TEXT("SaoPerfWarmup="), Warmup);
	WarmupSeconds = FMath::Max(0.0f, Warmup);

	// Авто-выход включается только явным флагом -SaoPerfExit; консольный SaoPerf.Start игру не закрывает.
	bAutoExit = FParse::Param(CmdLine, TEXT("SaoPerfExit"));

	// Консольные команды доступны и в PIE: SaoPerf.Start / SaoPerf.Stop / SaoPerf.Status.
	StartCommand = new FAutoConsoleCommand(
		TEXT("SaoPerf.Start"),
		TEXT("SaoPerf.Start [label] — начать запись кадров в Saved/Profiling."),
		FConsoleCommandWithArgsDelegate::CreateUObject(this, &USaoPerfSubsystem::HandleStartCommand));

	StopCommand = new FAutoConsoleCommand(
		TEXT("SaoPerf.Stop"),
		TEXT("SaoPerf.Stop — остановить запись и сохранить CSV/сводку."),
		FConsoleCommandWithArgsDelegate::CreateUObject(this, &USaoPerfSubsystem::HandleStopCommand));

	StatusCommand = new FAutoConsoleCommand(
		TEXT("SaoPerf.Status"),
		TEXT("SaoPerf.Status — напечатать текущие медианы замера."),
		FConsoleCommandWithArgsDelegate::CreateUObject(this, &USaoPerfSubsystem::HandleStatusCommand));

	if (FParse::Param(CmdLine, TEXT("SaoPerf")))
	{
		StartCapture(Label);
	}
}

void USaoPerfSubsystem::Deinitialize()
{
	// Если мир закрывается во время замера, данные не теряем: пишем всё, что успели.
	StopCapture();

	delete StartCommand;
	StartCommand = nullptr;
	delete StopCommand;
	StopCommand = nullptr;
	delete StatusCommand;
	StatusCommand = nullptr;

	Super::Deinitialize();
}

bool USaoPerfSubsystem::IsTickable() const
{
	return bRunning;
}

TStatId USaoPerfSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USaoPerfSubsystem, STATGROUP_Tickables);
}

void USaoPerfSubsystem::StartCapture(const FString& Label)
{
	if (bRunning)
	{
		StopCapture();
	}

	CaptureLabel = SanitizeLabel(Label.IsEmpty() ? TEXT("run") : Label);
	CaptureStartTime = FPlatformTime::Seconds();
	LastStatusLogTime = CaptureStartTime;

	FrameMs.Reset();
	GameMs.Reset();
	RenderMs.Reset();
	GpuMs.Reset();
	DrawCalls.Reset();
	Primitives.Reset();

	// 120 fps * 60 c с запасом; TArray не будет реаллоцироваться в кадре,
	// а значит замер не добавит собственных hitch'ей.
	FrameMs.Reserve(8192);
	GameMs.Reserve(8192);
	RenderMs.Reserve(8192);
	GpuMs.Reserve(8192);
	DrawCalls.Reserve(8192);
	Primitives.Reserve(8192);

	bRunning = true;

	UE_LOG(LogSaoPerf, Display,
		TEXT("SAOPERF start label=%s warmup=%.1fs seconds=%.1fs autoexit=%d world=%s"),
		*CaptureLabel, WarmupSeconds, CaptureSeconds, bAutoExit ? 1 : 0,
		GetWorld() ? *GetWorld()->GetName() : TEXT("none"));

	// Паспорт замера: без него нельзя доказать, что разрешение и MSAA не менялись.
	// Стартовый снимок печатается здесь, конечный — в StopCapture: именно конечный
	// видит cvars, применённые -ExecCmds уже после старта мира.
	LogPassport(TEXT(""));

	// Контракт «не снижать качество» должен ломаться громко: если кто-то вернёт
	// Lumen/VSM/RT или снимет MSAA/ScreenPercentage, замер сразу скажет об этом.
	const int32 GuardAA = CVarInt(TEXT("r.AntiAliasingMethod"), -1);
	const int32 GuardMSAA = CVarInt(TEXT("r.MSAACount"), -1);
	const float GuardScreen = CVarFloat(TEXT("r.ScreenPercentage"), -1.0f);
	const float GuardXrScreen = CVarFloat(TEXT("xr.SecondaryScreenPercentage.HMDRenderTarget"), -1.0f);
	const int32 GuardGI = CVarInt(TEXT("r.DynamicGlobalIlluminationMethod"), -1);
	const int32 GuardRefl = CVarInt(TEXT("r.ReflectionMethod"), -1);
	const int32 GuardVSM = CVarInt(TEXT("r.Shadow.Virtual.Enable"), -1);
	const int32 GuardRT = CVarInt(TEXT("r.RayTracing"), -1);
	const int32 GuardVRS = CVarInt(TEXT("r.VRS.Enable"), -1);
	const bool bQualityContractOk =
		GuardAA == 3 && GuardMSAA == 4 &&
		FMath::IsNearlyEqual(GuardScreen, 100.0f, 0.01f) &&
		FMath::IsNearlyEqual(GuardXrScreen, 100.0f, 0.01f) &&
		GuardGI == 0 && GuardRefl == 0 && GuardVSM == 0 && GuardRT == 0 && GuardVRS == 0;
	if (!bQualityContractOk)
	{
		if (bCandidateProfile)
		{
			UE_LOG(LogSaoPerf, Warning,
				TEXT("SAOPERF candidate profile outside quality contract: aa=%d msaa=%d screenpct=%.1f xrsp=%.1f gi=%d refl=%d vsm=%d rt=%d vrs=%d"),
				GuardAA, GuardMSAA, GuardScreen, GuardXrScreen,
				GuardGI, GuardRefl, GuardVSM, GuardRT, GuardVRS);
		}
		else
		{
			UE_LOG(LogSaoPerf, Error,
				TEXT("SAOPERF quality contract violated: aa=%d (need 3/MSAA) msaa=%d (need 4) screenpct=%.1f (need 100) xrsp=%.1f (need 100) gi=%d refl=%d vsm=%d rt=%d vrs=%d"),
				GuardAA, GuardMSAA, GuardScreen, GuardXrScreen,
				GuardGI, GuardRefl, GuardVSM, GuardRT, GuardVRS);
		}
	}
}

void USaoPerfSubsystem::LogPassport(const TCHAR* PhaseSuffix)
{
	auto CVarInt = [](const TCHAR* Name, int32 Fallback = 0) -> int32
	{
		const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name);
		return CVar ? CVar->GetInt() : Fallback;
	};
	auto CVarFloat = [](const TCHAR* Name, float Fallback = 0.0f) -> float
	{
		const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name);
		return CVar ? CVar->GetFloat() : Fallback;
	};

	FIntPoint ViewportSize(0, 0);
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		ViewportSize = GEngine->GameViewport->Viewport->GetSizeXY();
	}

	UE_LOG(LogSaoPerf, Display,
		TEXT("SAOPERF env%s viewport=%dx%d eye=%dx%d views=%d aa=%d msaa=%d screenpct=%.1f xrsp=%.1f gi=%d refl=%d vsm=%d substrate=%d rt=%d instancedstereo=%d lodscale=%.4f viewdist=%.2f hzb=%d vrs=%d ffr=%d shadowq=%d postmat=%d candidate=%d"),
		PhaseSuffix,
		ViewportSize.X, ViewportSize.Y,
		CVarInt(TEXT("r.StereoEmulationWidth")), CVarInt(TEXT("r.StereoEmulationHeight")),
		CVarInt(TEXT("r.StereoEmulationViews"), 2),
		CVarInt(TEXT("r.AntiAliasingMethod")), CVarInt(TEXT("r.MSAACount"), 4),
		CVarFloat(TEXT("r.ScreenPercentage"), 100.0f),
		CVarFloat(TEXT("xr.SecondaryScreenPercentage.HMDRenderTarget"), 100.0f),
		CVarInt(TEXT("r.DynamicGlobalIlluminationMethod")), CVarInt(TEXT("r.ReflectionMethod")),
		CVarInt(TEXT("r.Shadow.Virtual.Enable")), CVarInt(TEXT("r.Substrate")),
		CVarInt(TEXT("r.RayTracing")), CVarInt(TEXT("vr.InstancedStereo")),
		// LOD/видимость печатаются в паспорт, иначе нельзя доказать, что A/B прогон
		// действительно шёл с другим r.StaticMeshLODDistanceScale.
		CVarFloat(TEXT("r.StaticMeshLODDistanceScale"), 1.0f),
		CVarFloat(TEXT("r.ViewDistanceScale"), 1.0f),
		CVarInt(TEXT("r.HZBOcclusion"), 0),
		CVarInt(TEXT("r.VRS.Enable")),
		CVarInt(TEXT("xr.VRS.FoveationLevel")),
		CVarInt(TEXT("r.ShadowQuality"), -1),
		CVarInt(TEXT("r.PostProcessing.DisableMaterials"), 0),
		bCandidateProfile ? 1 : 0);
}

void USaoPerfSubsystem::StopCapture()
{
	if (!bRunning)
	{
		return;
	}

	bRunning = false;

	// Конечный паспорт: видит cvars, применённые -ExecCmds после StartCapture.
	LogPassport(TEXT("_end"));

	if (FrameMs.Num() == 0)
	{
		UE_LOG(LogSaoPerf, Warning, TEXT("SAOPERF stop label=%s: нет ни одного сэмпла (warmup больше времени прогона?)"),
			*CaptureLabel);
		return;
	}

	WriteCapture();
}

void USaoPerfSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!bRunning)
	{
		return;
	}

	const double Now = FPlatformTime::Seconds();
	const double Elapsed = Now - CaptureStartTime;

	// Warmup отбрасываем: первый кадр после загрузки уровня и компиляции PSO
	// не характеризует установившийся режим.
	if (Elapsed < WarmupSeconds)
	{
		return;
	}

	const float RawFrameMs = FApp::GetDeltaTime() * 1000.0f;
	const float RawGameMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
	const float RawRenderMs = FPlatformTime::ToMilliseconds(GRenderThreadTime);
	const float RawGpuMs = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0));

	if (RawFrameMs > 0.0f)
	{
		FrameMs.Add(RawFrameMs);
		GameMs.Add(RawGameMs);
		RenderMs.Add(RawRenderMs);
		GpuMs.Add(RawGpuMs);

		// GNumDrawCallsRHI[0] пишется GPU-профайлером в конце кадра и покрывает ВСЕ
		// проходы (shadow depth + base pass + translucency + post). Раньше CSV писал это
		// значение только при сохранении замера, поэтому во всех строках оказывалось одно
		// и то же число; теперь оно снимается покадрово, и p95 по draw calls считается
		// честно (0 = профайлер не включён в этой сборке, тогда видно по всем нулям).
		DrawCalls.Add(static_cast<float>(GNumDrawCallsRHI[0]));
		Primitives.Add(static_cast<float>(GNumPrimitivesDrawnRHI[0]));
	}

	if (Now - LastStatusLogTime >= 1.0)
	{
		LastStatusLogTime = Now;
		UE_LOG(LogSaoPerf, Log,
			TEXT("SAOPERF t=%.1fs frames=%d frame=%.2fms game=%.2fms render=%.2fms gpu=%.2fms avgFPS=%.1f"),
			Elapsed - WarmupSeconds, FrameMs.Num(), RawFrameMs, RawGameMs, RawRenderMs, RawGpuMs,
			GAverageFPS);
	}

	const double CaptureElapsed = Elapsed - WarmupSeconds;
	if (CaptureSeconds > 0.0 && CaptureElapsed >= CaptureSeconds)
	{
		StopCapture();

		if (bAutoExit && !GIsEditor)
		{
			UE_LOG(LogSaoPerf, Display, TEXT("SAOPERF benchmark complete; requesting exit"));
			FPlatformMisc::RequestExit(false, TEXT("SaoPerf"));
		}
	}
}

void USaoPerfSubsystem::LogStatus() const
{
	UE_LOG(LogSaoPerf, Display,
		TEXT("SAOPERF status label=%s running=%d frames=%d frame_med=%.2fms game_med=%.2fms render_med=%.2fms gpu_med=%.2fms draw_med=%.0f draw_p95=%.0f"),
		*CaptureLabel, bRunning ? 1 : 0, FrameMs.Num(),
		Percentile(FrameMs, 0.5f), Percentile(GameMs, 0.5f),
		Percentile(RenderMs, 0.5f), Percentile(GpuMs, 0.5f),
		Percentile(DrawCalls, 0.5f), Percentile(DrawCalls, 0.95f));
}

void USaoPerfSubsystem::WriteCapture()
{
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("Profiling");
	IFileManager::Get().MakeDirectory(*Dir, true);

	const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	const FString BaseName = FString::Printf(TEXT("SaoPerf_%s_%s"), *CaptureLabel, *Stamp);
	const FString SummaryPath = Dir / (BaseName + TEXT("_summary.csv"));
	const FString FramesPath = Dir / (BaseName + TEXT("_frames.csv"));

	const float FrameAvg = FrameMs.Num() > 0 ? [&]()
	{
		float Sum = 0.0f;
		for (const float V : FrameMs) { Sum += V; }
		return Sum / FrameMs.Num();
	}() : 0.0f;

	FString Summary = TEXT("# SaoPerf summary\n");
	Summary += FString::Printf(TEXT("# label=%s date=%s samples=%d warmup=%.1f seconds=%.1f\n"),
		*CaptureLabel, *Stamp, FrameMs.Num(), WarmupSeconds, CaptureSeconds);
	Summary += FString::Printf(TEXT("# frame_avg_ms=%.4f\n"), FrameAvg);
	Summary += TEXT("metric,avg,median,p95,max,min\n");

	auto AddMetric = [&Summary](const TCHAR* Name, const TArray<float>& Values)
	{
		if (Values.Num() == 0)
		{
			Summary += FString::Printf(TEXT("%s,0,0,0,0,0\n"), Name);
			return;
		}

		float Sum = 0.0f;
		float MaxValue = -FLT_MAX;
		float MinValue = FLT_MAX;
		for (const float V : Values)
		{
			Sum += V;
			MaxValue = FMath::Max(MaxValue, V);
			MinValue = FMath::Min(MinValue, V);
		}

		const float Avg = Sum / Values.Num();
		const float Median = Percentile(Values, 0.5f);
		const float P95 = Percentile(Values, 0.95f);
		Summary += FString::Printf(TEXT("%s,%.4f,%.4f,%.4f,%.4f,%.4f\n"),
			Name, Avg, Median, P95, MaxValue, MinValue);
	};

	AddMetric(TEXT("frame_ms"), FrameMs);
	AddMetric(TEXT("game_ms"), GameMs);
	AddMetric(TEXT("render_ms"), RenderMs);
	AddMetric(TEXT("gpu_ms"), GpuMs);
	// Бюджет города (task-5): p95 по проходам RHI и по примитивам лежит в этих двух
	// строках сводки. Цели: drawcalls p95 <= 600, primitives p95 <= 1.5M.
	AddMetric(TEXT("drawcalls"), DrawCalls);
	AddMetric(TEXT("primitives"), Primitives);

	FFileHelper::SaveStringToFile(Summary, *SummaryPath);

	FString Frames = TEXT("frame,frame_ms,game_ms,render_ms,gpu_ms,drawcalls,primitives\n");
	Frames.Reserve(FrameMs.Num() * 96);
	for (int32 Index = 0; Index < FrameMs.Num(); ++Index)
	{
		Frames += FString::Printf(TEXT("%d,%.4f,%.4f,%.4f,%.4f,%.0f,%.0f\n"),
			Index,
			FrameMs[Index],
			GameMs.IsValidIndex(Index) ? GameMs[Index] : 0.0f,
			RenderMs.IsValidIndex(Index) ? RenderMs[Index] : 0.0f,
			GpuMs.IsValidIndex(Index) ? GpuMs[Index] : 0.0f,
			DrawCalls.IsValidIndex(Index) ? DrawCalls[Index] : 0.0f,
			Primitives.IsValidIndex(Index) ? Primitives[Index] : 0.0f);
	}
	FFileHelper::SaveStringToFile(Frames, *FramesPath);

	const float FrameMedian = Percentile(FrameMs, 0.5f);
	const float FrameP95 = Percentile(FrameMs, 0.95f);
	const float GameMedian = Percentile(GameMs, 0.5f);
	const float RenderMedian = Percentile(RenderMs, 0.5f);
	const float GpuMedian = Percentile(GpuMs, 0.5f);
	const float GpuP95 = Percentile(GpuMs, 0.95f);
	const float DrawMedian = Percentile(DrawCalls, 0.5f);
	const float DrawP95 = Percentile(DrawCalls, 0.95f);
	const float PrimMedian = Percentile(Primitives, 0.5f);
	const float PrimP95 = Percentile(Primitives, 0.95f);

	// Единая строка для grep/парсинга в отчётах и автоматике.
	UE_LOG(LogSaoPerf, Display,
		TEXT("SAOPERF_RESULT label=%s samples=%d frame_avg=%.3f frame_med=%.3f frame_p95=%.3f game_med=%.3f render_med=%.3f gpu_med=%.3f gpu_p95=%.3f draw_med=%.0f draw_p95=%.0f prim_med=%.0f prim_p95=%.0f summary=%s frames=%s"),
		*CaptureLabel, FrameMs.Num(), FrameAvg, FrameMedian, FrameP95,
		GameMedian, RenderMedian, GpuMedian, GpuP95,
		DrawMedian, DrawP95, PrimMedian, PrimP95, *SummaryPath, *FramesPath);
}

float USaoPerfSubsystem::Percentile(TArray<float> Values, float P)
{
	if (Values.Num() == 0)
	{
		return 0.0f;
	}

	Values.Sort();
	const int32 Index = FMath::Clamp(FMath::RoundToInt(P * static_cast<float>(Values.Num() - 1)), 0, Values.Num() - 1);
	return Values[Index];
}

FString USaoPerfSubsystem::SanitizeLabel(const FString& InLabel)
{
	FString Out;
	Out.Reserve(InLabel.Len());
	for (const TCHAR Ch : InLabel)
	{
		Out.AppendChar(FChar::IsAlnum(Ch) || Ch == TEXT('_') || Ch == TEXT('-') ? Ch : TEXT('_'));
	}
	return Out.IsEmpty() ? TEXT("run") : Out;
}

FString USaoPerfSubsystem::FormatFloat(float Value)
{
	return FString::Printf(TEXT("%.3f"), Value);
}

void USaoPerfSubsystem::HandleStartCommand(const TArray<FString>& Args)
{
	const FString Label = Args.Num() > 0 ? Args[0] : TEXT("manual");
	StartCapture(Label);
}

void USaoPerfSubsystem::HandleStopCommand(const TArray<FString>& Args)
{
	StopCapture();
}

void USaoPerfSubsystem::HandleStatusCommand(const TArray<FString>& Args)
{
	LogStatus();
}