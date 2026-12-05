// Copyright quizy. Все права зарезервированы.

#include "Scenario/PlaytestRigScenario.h"

#include "PlaytestRig.h"

#include "CoreGlobals.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Internationalization/Regex.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

// ---------------------------------------------------------------------------
// Сценарный слой плагина: JSON-сценарий -> таймлайн -> воздействие на игру через
// публичное API FPlaytestRig -> ожидания по журналу -> JSON-отчёт.
//
// Почему именно так:
//  * шаги не трогают состояние напрямую, а зовут FPlaytestRig::Get().SetHead/
//    SetHand/SetAxis/SetKey/ExecConsoleCommand/TakeScreenshot: сценарий идёт тем
//    же путём, что и ручные консольные команды, и не получает «тестовых» веток;
//  * ожидания читают не отдельный буфер, а журнал, который собирает наш
//    FOutputDevice на GLog: туда попадает и игровой лог (SaoMenuStatus и т.п.),
//    и сообщения самого плагина, поэтому проверяются реальные события;
//  * отчёт пишется всегда (и по Stop), а при неудачной записи LastReportPath
//    помечается заглушкой — иначе автозапуск в PlaytestRig.cpp, который ждёт
//    пустой LastReportPath, зациклился бы на повторном запуске сценария.
// ---------------------------------------------------------------------------

namespace
{
	/** Кольцевой буфер журнала: длинный прогон не должен съедать память. */
	constexpr int32 MaxLogLines = 20000;
	/**
	 * Чистим пачкой, а не по одной строке: RemoveAt(0, 1) на 20000 строках — это
	 * сдвиг всего массива на каждый кадр после переполнения.
	 */
	constexpr int32 LogTrimBatch = 1000;
	/** Сколько последних строк журнала кладём в отчёт. */
	constexpr int32 ReportLogTail = 200;
	/**
	 * Максимум сценарного времени за один тик. Первый кадр после загрузки карты
	 * (компиляция шейдеров, статический свет) бывает в секунды — без ограничения
	 * он «съел» бы половину сценария, и ожидания провалились бы зря.
	 */
	constexpr double MaxTickSeconds = 0.25;
	/** Запас после последнего шага, чтобы ожидание успело увидеть строку. */
	constexpr double EndTailSeconds = 0.25;
	/** Длительность handto по умолчанию, если в JSON нет "dur". */
	constexpr double DefaultHandToDuration = 0.35;
	/** Окно ожидания по логу по умолчанию — совпадает с FPlaytestRigStep::Grace. */
	constexpr double DefaultExpectGrace = 0.75;

	/** Признак, что про длинный кадр уже предупредили в этом прогоне. */
	bool GClampWarned = false;

	/** Папка сценариев, скриншотов и отчётов. */
	FString ScenarioDirectory()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Playtests"));
	}

	/** Имя файла отчёта без символов, запрещённых в Windows. */
	FString SanitizeFileName(const FString& In)
	{
		FString Out;
		Out.Reserve(In.Len());
		for (int32 Index = 0; Index < In.Len(); ++Index)
		{
			const TCHAR Ch = In[Index];
			switch (Ch)
			{
			case TEXT('<'):
			case TEXT('>'):
			case TEXT(':'):
			case TEXT('"'):
			case TEXT('/'):
			case TEXT('\\'):
			case TEXT('|'):
			case TEXT('?'):
			case TEXT('*'):
			case TEXT(' '):
				Out += TEXT('_');
				break;
			default:
				Out += Ch;
				break;
			}
		}
		return Out.IsEmpty() ? FString(TEXT("scenario")) : Out;
	}

	/** Имя шага для отчёта — ровно те слова, что пишутся в JSON сценария. */
	const TCHAR* KindToString(EPlaytestRigStepKind Kind)
	{
		switch (Kind)
		{
		case EPlaytestRigStepKind::Note:   return TEXT("note");
		case EPlaytestRigStepKind::Head:   return TEXT("head");
		case EPlaytestRigStepKind::Hand:   return TEXT("hand");
		case EPlaytestRigStepKind::HandTo: return TEXT("handto");
		case EPlaytestRigStepKind::Axis:   return TEXT("axis");
		case EPlaytestRigStepKind::Key:    return TEXT("key");
		case EPlaytestRigStepKind::Exec:   return TEXT("exec");
		case EPlaytestRigStepKind::Expect: return TEXT("expect");
		case EPlaytestRigStepKind::Shot:   return TEXT("shot");
		}
		return TEXT("?");
	}

	/** Разбор kind без учёта регистра. */
	bool KindFromString(const FString& Text, EPlaytestRigStepKind& OutKind)
	{
		struct FKindName
		{
			const TCHAR* Name;
			EPlaytestRigStepKind Kind;
		};
		static const FKindName Names[] =
		{
			{ TEXT("note"),   EPlaytestRigStepKind::Note },
			{ TEXT("head"),   EPlaytestRigStepKind::Head },
			{ TEXT("hand"),   EPlaytestRigStepKind::Hand },
			{ TEXT("handto"), EPlaytestRigStepKind::HandTo },
			{ TEXT("axis"),   EPlaytestRigStepKind::Axis },
			{ TEXT("key"),    EPlaytestRigStepKind::Key },
			{ TEXT("exec"),   EPlaytestRigStepKind::Exec },
			{ TEXT("expect"), EPlaytestRigStepKind::Expect },
			{ TEXT("shot"),   EPlaytestRigStepKind::Shot },
		};

		for (const FKindName& Entry : Names)
		{
			if (Text.Equals(Entry.Name, ESearchCase::IgnoreCase))
			{
				OutKind = Entry.Kind;
				return true;
			}
		}
		return false;
	}

	FString SideToString(EPlaytestRigSide Side)
	{
		return (Side == EPlaytestRigSide::Left) ? FString(TEXT("L")) : FString(TEXT("R"));
	}

	bool ParseSide(const FString& Text, EPlaytestRigSide& OutSide, FString& OutError, const FString& Where)
	{
		if (Text.Equals(TEXT("L"), ESearchCase::IgnoreCase) || Text.Equals(TEXT("Left"), ESearchCase::IgnoreCase))
		{
			OutSide = EPlaytestRigSide::Left;
			return true;
		}
		if (Text.Equals(TEXT("R"), ESearchCase::IgnoreCase) || Text.Equals(TEXT("Right"), ESearchCase::IgnoreCase))
		{
			OutSide = EPlaytestRigSide::Right;
			return true;
		}
		OutError = FString::Printf(TEXT("%s: поле \"side\" должно быть L или R, а не '%s'"), *Where, *Text);
		return false;
	}

	FString DescribePose(const FVector& Location, const FRotator& Rotation)
	{
		return FString::Printf(TEXT("loc=(%.1f, %.1f, %.1f) rot=(%.1f, %.1f, %.1f)"),
			Location.X, Location.Y, Location.Z,
			Rotation.Pitch, Rotation.Yaw, Rotation.Roll);
	}

	/**
	 * Разбор поля-массива из трёх чисел. Возвращает false с понятным текстом:
	 * сценарий — это входные данные, ошибка в нём не должна приводить к
	 * «молча пустому» шагу.
	 */
	bool ParseVector3(const TSharedPtr<FJsonObject>& Object, const TCHAR* FieldName, FVector& Out, FString& OutError, const FString& Where)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object->TryGetArrayField(FieldName, Values) || Values == nullptr)
		{
			OutError = FString::Printf(TEXT("%s: поле \"%s\" должно быть массивом [x, y, z]"), *Where, FieldName);
			return false;
		}
		if (Values->Num() != 3)
		{
			OutError = FString::Printf(TEXT("%s: поле \"%s\" должно содержать 3 числа, а их %d"), *Where, FieldName, Values->Num());
			return false;
		}

		double Numbers[3] = { 0.0, 0.0, 0.0 };
		for (int32 Index = 0; Index < 3; ++Index)
		{
			if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetNumber(Numbers[Index]))
			{
				OutError = FString::Printf(TEXT("%s: элемент %d поля \"%s\" — не число"), *Where, Index, FieldName);
				return false;
			}
		}

		Out = FVector(Numbers[0], Numbers[1], Numbers[2]);
		return true;
	}

	/** Поворот необязателен: нет поля "rot" — остаётся нулевой. */
	bool ParseRotator3(const TSharedPtr<FJsonObject>& Object, const TCHAR* FieldName, FRotator& Out, FString& OutError, const FString& Where)
	{
		if (!Object->HasField(FieldName))
		{
			return true;
		}

		FVector Values;
		if (!ParseVector3(Object, FieldName, Values, OutError, Where))
		{
			return false;
		}

		// В JSON порядок как у FRotator: [pitch, yaw, roll].
		Out = FRotator(Values.X, Values.Y, Values.Z);
		return true;
	}

	/**
	 * Приёмник лога: складывает строки в State.LogLines для шагов "expect" и
	 * отчёта. Строки приходят из разных потоков (GLog буферизует их и отдаёт при
	 * flush), поэтому запись — всегда под State.LogLock. Своего UE_LOG здесь быть
	 * не должно: это рекурсия в тот же GLog.
	 */
	class FPlaytestRigLogCapture final : public FOutputDevice
	{
	public:
		explicit FPlaytestRigLogCapture(FPlaytestRigState& InState)
			: State(&InState)
		{
		}

		void SetState(FPlaytestRigState& InState)
		{
			State = &InState;
		}

		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type /*Verbosity*/, const FName& /*Category*/) override
		{
			if (State == nullptr || V == nullptr)
			{
				return;
			}

			FString Line(V);
			// Терминатор строки снимаем: regex с '$' иначе не совпадёт.
			Line.RemoveFromEnd(TEXT("\n"));
			Line.RemoveFromEnd(TEXT("\r"));
			if (Line.IsEmpty())
			{
				return;
			}

			FScopeLock Lock(&State->LogLock);
			TArray<FString>& Lines = State->LogLines;
			Lines.Add(MoveTemp(Line));
			++State->LogTotal;

			if (Lines.Num() > MaxLogLines + LogTrimBatch)
			{
				Lines.RemoveAt(0, Lines.Num() - MaxLogLines);
			}
		}

	private:
		FPlaytestRigState* State = nullptr;
	};

	FPlaytestRigLogCapture* GLogCapture = nullptr;

	/**
	 * Кэш скомпилированных шаблонов: FRegexPattern компилирует ICU-выражение, и
	 * делать это каждый кадр на каждом активном ожидании — лишняя работа.
	 * Замечание UE: FRegexPattern нельзя держать статическим на уровне файла
	 * (конструктор зависит от инициализации i18n), поэтому кэш — локальная
	 * статика функции, она создаётся уже после инициализации движка.
	 */
	TSharedPtr<FRegexPattern> GetCachedPattern(const FString& PatternText)
	{
		static TMap<FString, TSharedPtr<FRegexPattern>> Cache;

		if (const TSharedPtr<FRegexPattern>* Found = Cache.Find(PatternText))
		{
			return *Found;
		}

		const TSharedPtr<FRegexPattern> Pattern = MakeShared<FRegexPattern>(PatternText);
		Cache.Add(PatternText, Pattern);
		return Pattern;
	}

	/**
	 * Ищет строку журнала, подходящую под regex, начиная с курсора.
	 * Возвращает индекс строки или INDEX_NONE.
	 * Шаблон компилируется ДО взятия замка: FRegexPattern не должен
	 * конструироваться под State.LogLock.
	 * Некорректный regex в этом API неотличим от «нет совпадений» (ICU-ошибка
	 * компиляции FRegexMatcher::FindNext просто возвращает false), поэтому такой
	 * шаблон гарантированно провалит expect, а не уронит прогон.
	 */
	int64 FindLogMatch(FPlaytestRigState& State, const FString& PatternText, int64 CursorIndex, FString& OutLine)
	{
		if (PatternText.IsEmpty())
		{
			return static_cast<int64>(INDEX_NONE);
		}

		const TSharedPtr<FRegexPattern> Pattern = GetCachedPattern(PatternText);
		if (!Pattern.IsValid())
		{
			return static_cast<int64>(INDEX_NONE);
		}

		FScopeLock Lock(&State.LogLock);
		const int32 NumLines = State.LogLines.Num();
		const int64 Dropped = State.LogTotal - static_cast<int64>(NumLines);
		const int64 StartIndex64 = FMath::Max<int64>(0, CursorIndex - Dropped);
		if (StartIndex64 >= static_cast<int64>(NumLines))
		{
			return static_cast<int64>(INDEX_NONE);
		}

		const int32 StartIndex = static_cast<int32>(StartIndex64);
		for (int32 Index = StartIndex; Index < NumLines; ++Index)
		{
			const FString& Line = State.LogLines[Index];
			FRegexMatcher Matcher(*Pattern, Line);
			if (Matcher.FindNext())
			{
				OutLine = Line;
				return Dropped + static_cast<int64>(Index);
			}
		}
		return static_cast<int64>(INDEX_NONE);
	}

	bool TryCompleteExpect(FPlaytestRigState& State, FPlaytestRigRun& Run, FPlaytestRigStep& Step)
	{
		FString Matched;
		const int64 Found = FindLogMatch(State, Step.Text, Run.LogCursor, Matched);
		if (Found == static_cast<int64>(INDEX_NONE))
		{
			return false;
		}

		// Курсор — за найденную строку: следующее ожидание не должно
		// засчитать ту же самую строку второй раз.
		Run.LogCursor = Found + 1;
		Step.bFinished = true;
		Step.Result = TEXT("passed");
		Step.Detail = FString::Printf(TEXT("строка %lld: %s"), Found, *Matched);
		return true;
	}

	void MarkOk(FPlaytestRigStep& Step, const FString& Detail)
	{
		Step.bFinished = true;
		Step.Result = TEXT("ok");
		Step.Detail = Detail;
	}

	/** Провал шага — единственный путь сделать прогон FAIL (кроме aborted). */
	void MarkFailed(FPlaytestRigRun& Run, FPlaytestRigStep& Step, const FString& Detail)
	{
		Step.bFinished = true;
		Step.Result = TEXT("fail");
		Step.Detail = Detail;
		Run.bFailed = true;
		++Run.StepsFailed;
	}

	void ApplyHandPose(const FPlaytestRigStep& Step)
	{
		FPlaytestRig::Get().SetHand(Step.Side, Step.Location, Step.Rotation);
	}

	/** Мгновенные шаги исполняются здесь и сразу получают результат. */
	void StartStep(FPlaytestRigRun& Run, FPlaytestRigStep& Step)
	{
		Step.bStarted = true;
		Step.StartClock = Run.Clock;
		++Run.StepsRun;

		switch (Step.Kind)
		{
		case EPlaytestRigStepKind::Note:
			MarkOk(Step, Step.Text);
			break;

		case EPlaytestRigStepKind::Head:
			FPlaytestRig::Get().SetHead(Step.Location, Step.Rotation);
			MarkOk(Step, DescribePose(Step.Location, Step.Rotation));
			break;

		case EPlaytestRigStepKind::Hand:
			ApplyHandPose(Step);
			MarkOk(Step, FString::Printf(TEXT("%s %s"), *SideToString(Step.Side), *DescribePose(Step.Location, Step.Rotation)));
			break;

		case EPlaytestRigStepKind::HandTo:
		{
			// «От текущей позы»: сценарий не обязан знать, где кисть была до этого
			// (её мог сдвинуть предыдущий шаг, а мог и живой игрок в PIE).
			FVector FromLocation = Step.Location;
			FRotator FromRotation = Step.Rotation;
			FPlaytestRig::Get().GetHand(Step.Side, FromLocation, FromRotation);
			Step.FromLocation = FromLocation;
			Step.FromRotation = FromRotation;

			if (Step.Duration <= 0.0)
			{
				ApplyHandPose(Step);
				MarkOk(Step, FString::Printf(TEXT("%s сразу в %s"), *SideToString(Step.Side), *DescribePose(Step.Location, Step.Rotation)));
			}
			break;
		}

		case EPlaytestRigStepKind::Axis:
			// Ось держится и переотправляется инжектором каждый кадр — как настоящий
			// стик. Отпускание — шаг axis со значением 0.
			FPlaytestRig::Get().SetAxis(Step.Key, Step.Value);
			MarkOk(Step, FString::Printf(TEXT("%s=%.3f"), *Step.Key.ToString(), Step.Value));
			break;

		case EPlaytestRigStepKind::Key:
			if (Step.Duration > 0.0)
			{
				FPlaytestRig::Get().PulseKey(Step.Key, static_cast<float>(Step.Duration));
				MarkOk(Step, FString::Printf(TEXT("импульс %s %.2f с"), *Step.Key.ToString(), Step.Duration));
			}
			else
			{
				FPlaytestRig::Get().SetKey(Step.Key, Step.bDown);
				MarkOk(Step, FString::Printf(TEXT("%s %s"), *Step.Key.ToString(), Step.bDown ? TEXT("нажата") : TEXT("отпущена")));
			}
			break;

		case EPlaytestRigStepKind::Exec:
		{
			if (FPlaytestRig::Get().ExecConsoleCommand(Step.Text))
			{
				MarkOk(Step, Step.Text);
			}
			else
			{
				// false = команда не найдена или игрового мира нет. Промолчать
				// нельзя: сценарий «прошёл» бы, ничего не сделав.
				MarkFailed(Run, Step, FString::Printf(TEXT("команда не выполнена: %s"), *Step.Text));
			}
			break;
		}

		case EPlaytestRigStepKind::Expect:
			// Решение принимает UpdateStep: здесь только фиксируем старт.
			break;

		case EPlaytestRigStepKind::Shot:
		{
			FPlaytestRig::Get().TakeScreenshot(Step.Text);
			const FString Name = Step.Text.IsEmpty() ? FString(TEXT("<авто>")) : Step.Text;
			MarkOk(Step, FString::Printf(TEXT("Saved/Playtests/Shots/%s"), *Name));
			break;
		}
		}
	}

	/** Активные шаги: handto интерполируется, expect ищет строку в журнале. */
	void UpdateStep(FPlaytestRigState& State, FPlaytestRigRun& Run, FPlaytestRigStep& Step)
	{
		switch (Step.Kind)
		{
		case EPlaytestRigStepKind::HandTo:
		{
			const double Alpha = (Step.Duration > 0.0)
				? FMath::Clamp((Run.Clock - Step.StartClock) / Step.Duration, 0.0, 1.0)
				: 1.0;

			// smoothstep: движение начинается и заканчивается плавно. Для свайпа
			// меню это важно — жест считает скорость кончика и резкий старт
			// превратил бы перевод кисти в «взмах».
			const double Ease = FMath::SmoothStep(0.0, 1.0, Alpha);

			const FVector Location = FMath::Lerp(Step.FromLocation, Step.Location, Ease);
			const FRotator Rotation = FQuat::Slerp(Step.FromRotation.Quaternion(), Step.Rotation.Quaternion(), Ease).Rotator();
			FPlaytestRig::Get().SetHand(Step.Side, Location, Rotation);

			if (Alpha >= 1.0)
			{
				ApplyHandPose(Step);
				MarkOk(Step, FString::Printf(TEXT("%s: %s -> %s за %.2f с"),
					*SideToString(Step.Side),
					*DescribePose(Step.FromLocation, Step.FromRotation),
					*DescribePose(Step.Location, Step.Rotation),
					Step.Duration));
			}
			break;
		}

		case EPlaytestRigStepKind::Expect:
		{
			if (!TryCompleteExpect(State, Run, Step) && Run.Clock >= Step.At + Step.Grace)
			{
				MarkFailed(Run, Step, FString::Printf(TEXT("за %.2f с не найдено /%s/ (t=%.2f)"), Step.Grace, *Step.Text, Run.Clock));
			}
			break;
		}

		default:
			// Мгновенные шаги завершаются в StartStep и сюда не попадают.
			Step.bFinished = true;
			break;
		}
	}

	/** Нормальное завершение: даём активным ожиданиям последний шанс. */
	void FinalizeRun(FPlaytestRigState& State, FPlaytestRigRun& Run)
	{
		for (FPlaytestRigStep& Step : Run.Steps)
		{
			if (Step.bFinished)
			{
				continue;
			}

			if (Step.Kind == EPlaytestRigStepKind::Expect)
			{
				if (!TryCompleteExpect(State, Run, Step))
				{
					MarkFailed(Run, Step, FString::Printf(TEXT("к концу прогона не найдено /%s/"), *Step.Text));
				}
			}
			else if (Step.Kind == EPlaytestRigStepKind::HandTo)
			{
				ApplyHandPose(Step);
				MarkOk(Step, FString::Printf(TEXT("%s доведена на финише: %s"), *SideToString(Step.Side), *DescribePose(Step.Location, Step.Rotation)));
			}
			else if (!Step.bStarted)
			{
				Step.bFinished = true;
				Step.Result = TEXT("aborted");
				Step.Detail = TEXT("шаг не успел начаться до конца прогона");
			}
			else
			{
				Step.bFinished = true;
				Step.Result = TEXT("ok");
			}
		}
	}

	/** Прерывание: всё незавершённое — "aborted" (это не провал шага-проверки). */
	void AbortRun(FPlaytestRigRun& Run, const FString& Reason)
	{
		for (FPlaytestRigStep& Step : Run.Steps)
		{
			if (Step.bFinished)
			{
				continue;
			}
			Step.bFinished = true;
			Step.Result = TEXT("aborted");
			Step.Detail = Reason;
		}
	}

	/**
	 * Общий хвост прогона: отчёт + строка, по которой харнесс ловит конец.
	 * Формат строки — контракт с Tools/playtest/run_playtest.ps1, менять нельзя.
	 */
	void CompleteRun(FPlaytestRigState& State)
	{
		FPlaytestRigRun& Run = State.Run;

		const FString ReportPath = PlaytestRigScenario::BuildReport(State, ScenarioDirectory());
		// Путь-заглушка при неудачной записи: PlaytestRig.cpp считает прогон «ещё
		// не было», пока LastReportPath пуст, и автозапуск повторился бы вечно.
		State.LastReportPath = ReportPath.IsEmpty() ? FString(TEXT("<failed>")) : ReportPath;

		int32 Failed = 0;
		int32 Aborted = 0;
		for (const FPlaytestRigStep& Step : Run.Steps)
		{
			if (Step.Result == TEXT("fail"))
			{
				++Failed;
			}
			else if (Step.Result == TEXT("aborted"))
			{
				++Aborted;
			}
		}

		Run.StepsFailed = Failed;
		if (Aborted > 0)
		{
			// Прерванный прогон не может быть PASS: не все шаги проверены.
			Run.bFailed = true;
		}

		// Забираем значения до сброса bActive: ссылки на Run после этого уже
		// никто не обязан сохранять (следующий сценарий перезапишет Run).
		const FString Name = Run.Name;
		const double Clock = Run.Clock;
		const int32 Total = Run.Steps.Num();
		const TCHAR* Verdict = Run.bFailed ? TEXT("FAIL") : TEXT("PASS");
		Run.bActive = false;

		UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: scenario '%s' finished: %s (steps=%d, failed=%d, time=%.2fs)"),
			*Name, Verdict, Total, Failed, Clock);

		if (!ReportPath.IsEmpty())
		{
			UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: report '%s'"), *ReportPath);
		}
	}
}

// ---------------------------------------------------------------------------
// Журнал
// ---------------------------------------------------------------------------

void PlaytestRigScenario::InstallLogCapture(FPlaytestRigState& State)
{
	if (GLogCapture != nullptr)
	{
		// Идемпотентно: повторный Initialize не должен вешать второй приёмник.
		GLogCapture->SetState(State);
		return;
	}

	GLogCapture = new FPlaytestRigLogCapture(State);

	// AddOutputDevice сам отдаёт устройству накопленный backlog (5.7+), поэтому
	// строки, залогированные до установки, тоже попадут в State.LogLines.
	if (GLog != nullptr)
	{
		GLog->AddOutputDevice(GLogCapture);
	}
}

void PlaytestRigScenario::RemoveLogCapture()
{
	if (GLogCapture == nullptr)
	{
		return;
	}

	// Сначала отцепляем от GLog, только потом удаляем: иначе другой поток мог бы
	// вызвать Serialize уже на освобождённом объекте.
	if (GLog != nullptr)
	{
		GLog->RemoveOutputDevice(GLogCapture);
	}

	delete GLogCapture;
	GLogCapture = nullptr;
}

bool PlaytestRigScenario::IsLogCaptureInstalled()
{
	return GLogCapture != nullptr;
}

// ---------------------------------------------------------------------------
// Загрузка сценария
// ---------------------------------------------------------------------------

bool PlaytestRigScenario::LoadRun(FPlaytestRigState& State, const FString& NameOrPath, FString& OutError)
{
	OutError.Reset();

	if (NameOrPath.IsEmpty())
	{
		OutError = TEXT("пустое имя сценария");
		return false;
	}

	// Имя или полный путь? Полный путь уважаем, если файл существует; иначе
	// ищем <Имя>.json в Saved/Playtests — так его кладёт харнесс.
	FString FullPath = NameOrPath;
	if (!FPaths::FileExists(FullPath))
	{
		FString FileName = NameOrPath;
		if (!FileName.EndsWith(TEXT(".json"), ESearchCase::IgnoreCase))
		{
			FileName += TEXT(".json");
		}
		FullPath = FPaths::Combine(ScenarioDirectory(), FileName);
	}

	if (!FPaths::FileExists(FullPath))
	{
		OutError = FString::Printf(TEXT("файл сценария не найден: '%s' (ожидался '%s')"), *NameOrPath, *FullPath);
		return false;
	}

	FString JsonText;
	if (!FFileHelper::LoadFileToString(JsonText, *FullPath))
	{
		OutError = FString::Printf(TEXT("не удалось прочитать '%s'"), *FullPath);
		return false;
	}

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FString::Printf(TEXT("JSON не разобран: %s (строка %u, символ %u)"),
			*Reader->GetErrorMessage(), Reader->GetLineNumber(), Reader->GetCharacterNumber());
		return false;
	}

	FPlaytestRigRun NewRun;
	NewRun.Path = FullPath;

	if (!Root->TryGetStringField(TEXT("name"), NewRun.Name) || NewRun.Name.IsEmpty())
	{
		OutError = TEXT("обязательное поле \"name\" (непустая строка) отсутствует");
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* StepValues = nullptr;
	if (!Root->TryGetArrayField(TEXT("steps"), StepValues) || StepValues == nullptr)
	{
		OutError = TEXT("обязательное поле \"steps\" (массив) отсутствует");
		return false;
	}
	if (StepValues->Num() == 0)
	{
		OutError = TEXT("в сценарии нет ни одного шага");
		return false;
	}

	NewRun.Steps.Reserve(StepValues->Num());
	for (int32 Index = 0; Index < StepValues->Num(); ++Index)
	{
		const FString Where = FString::Printf(TEXT("steps[%d]"), Index);

		const TSharedPtr<FJsonObject>* StepObject = nullptr;
		if (!(*StepValues)[Index].IsValid() || !(*StepValues)[Index]->TryGetObject(StepObject) || StepObject == nullptr || !StepObject->IsValid())
		{
			OutError = FString::Printf(TEXT("%s: шаг должен быть JSON-объектом"), *Where);
			return false;
		}
		const TSharedPtr<FJsonObject>& Object = *StepObject;

		FPlaytestRigStep Step;

		FString KindText;
		if (!Object->TryGetStringField(TEXT("kind"), KindText))
		{
			OutError = FString::Printf(TEXT("%s: обязательное поле \"kind\" отсутствует"), *Where);
			return false;
		}
		if (!KindFromString(KindText, Step.Kind))
		{
			OutError = FString::Printf(TEXT("%s: неизвестный kind '%s' (note/head/hand/handto/axis/key/exec/expect/shot)"), *Where, *KindText);
			return false;
		}

		// "at" по умолчанию 0 — шаг на старте.
		Object->TryGetNumberField(TEXT("at"), Step.At);
		if (Step.At < 0.0)
		{
			OutError = FString::Printf(TEXT("%s: \"at\" не может быть отрицательным (%.3f)"), *Where, Step.At);
			return false;
		}

		switch (Step.Kind)
		{
		case EPlaytestRigStepKind::Note:
			Object->TryGetStringField(TEXT("text"), Step.Text);
			break;

		case EPlaytestRigStepKind::Head:
			if (!ParseVector3(Object, TEXT("loc"), Step.Location, OutError, Where))
			{
				return false;
			}
			if (!ParseRotator3(Object, TEXT("rot"), Step.Rotation, OutError, Where))
			{
				return false;
			}
			break;

		case EPlaytestRigStepKind::Hand:
		case EPlaytestRigStepKind::HandTo:
		{
			FString SideText;
			if (Object->TryGetStringField(TEXT("side"), SideText) && !SideText.IsEmpty())
			{
				if (!ParseSide(SideText, Step.Side, OutError, Where))
				{
					return false;
				}
			}

			if (!ParseVector3(Object, TEXT("loc"), Step.Location, OutError, Where))
			{
				return false;
			}
			if (!ParseRotator3(Object, TEXT("rot"), Step.Rotation, OutError, Where))
			{
				return false;
			}

			if (Step.Kind == EPlaytestRigStepKind::HandTo)
			{
				Step.Duration = DefaultHandToDuration;
				Object->TryGetNumberField(TEXT("dur"), Step.Duration);
				if (Step.Duration < 0.0)
				{
					OutError = FString::Printf(TEXT("%s: \"dur\" не может быть отрицательным"), *Where);
					return false;
				}
			}
			break;
		}

		case EPlaytestRigStepKind::Axis:
		{
			FString KeyText;
			if (!Object->TryGetStringField(TEXT("key"), KeyText) || KeyText.IsEmpty())
			{
				OutError = FString::Printf(TEXT("%s: обязательное поле \"key\" отсутствует"), *Where);
				return false;
			}
			Step.Key = FName(*KeyText);
			Step.Value = 1.0f;
			Object->TryGetNumberField(TEXT("value"), Step.Value);
			break;
		}

		case EPlaytestRigStepKind::Key:
		{
			FString KeyText;
			if (!Object->TryGetStringField(TEXT("key"), KeyText) || KeyText.IsEmpty())
			{
				OutError = FString::Printf(TEXT("%s: обязательное поле \"key\" отсутствует"), *Where);
				return false;
			}
			Step.Key = FName(*KeyText);
			Step.bDown = true;
			Object->TryGetBoolField(TEXT("down"), Step.bDown);
			// Необязательный "dur" превращает нажатие в импульс (PulseKey).
			Object->TryGetNumberField(TEXT("dur"), Step.Duration);
			break;
		}

		case EPlaytestRigStepKind::Exec:
			if (!Object->TryGetStringField(TEXT("text"), Step.Text) || Step.Text.IsEmpty())
			{
				OutError = FString::Printf(TEXT("%s: обязательное поле \"text\" (консольная команда) отсутствует"), *Where);
				return false;
			}
			break;

		case EPlaytestRigStepKind::Expect:
			if (!Object->TryGetStringField(TEXT("text"), Step.Text) || Step.Text.IsEmpty())
			{
				OutError = FString::Printf(TEXT("%s: обязательное поле \"text\" (regex) отсутствует"), *Where);
				return false;
			}
			Step.Grace = DefaultExpectGrace;
			Object->TryGetNumberField(TEXT("grace"), Step.Grace);
			if (Step.Grace < 0.0)
			{
				OutError = FString::Printf(TEXT("%s: \"grace\" не может быть отрицательным"), *Where);
				return false;
			}
			break;

		case EPlaytestRigStepKind::Shot:
			// Имя скриншота необязательно: пустое имя инжектор заменит меткой времени.
			Object->TryGetStringField(TEXT("text"), Step.Text);
			break;
		}

		Step.Result = TEXT("pending");
		NewRun.Steps.Add(Step);
	}

	// Хронология: в файле шаги могут идти в любом порядке, а таймлайн — по At.
	// StableSort, чтобы шаги с одинаковым At сохранили порядок из файла.
	NewRun.Steps.StableSort([](const FPlaytestRigStep& A, const FPlaytestRigStep& B)
	{
		return A.At < B.At;
	});

	double Duration = 0.0;
	const bool bHasDuration = Root->TryGetNumberField(TEXT("duration"), Duration) && Duration > 0.0;

	// Минимум, который прогон обязан длиться: последний шаг плюс его хвост
	// (анимация handto или окно ожидания). Иначе последний шаг не успеет.
	double Needed = 0.0;
	for (const FPlaytestRigStep& Step : NewRun.Steps)
	{
		double Tail = 0.0;
		if (Step.Kind == EPlaytestRigStepKind::HandTo)
		{
			Tail = Step.Duration;
		}
		else if (Step.Kind == EPlaytestRigStepKind::Expect)
		{
			Tail = Step.Grace;
		}
		Needed = FMath::Max(Needed, Step.At + Tail);
	}
	Needed += EndTailSeconds;

	bool bExtended = false;
	if (!bHasDuration)
	{
		Duration = Needed;
	}
	else if (Duration < Needed)
	{
		bExtended = true;
		Duration = Needed;
	}
	NewRun.EndClock = Duration;

	// Курсор журнала — на текущий конец: ожидания не должны увидеть строки,
	// залогированные до старта сценария.
	{
		FScopeLock Lock(&State.LogLock);
		NewRun.LogCursor = State.LogTotal;
	}

	// Без этой строки сценарий загружается («started» в логе), но не идёт:
	// Tick сразу возвращается по !bActive, и в отчёте ноль шагов.
	NewRun.bActive = true;

	State.Run = MoveTemp(NewRun);
	GClampWarned = false;

	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: сценарий '%s' загружен из '%s' (%d шагов, %.2f с%s)"),
		*State.Run.Name, *State.Run.Path, State.Run.Steps.Num(), State.Run.EndClock,
		bExtended ? TEXT(", длительность увеличена по последнему шагу") : TEXT(""));

	if (!bHasDuration)
	{
		UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: \"duration\" не задан — длительность посчитана: %.2f с"), State.Run.EndClock);
	}

	return true;
}

// ---------------------------------------------------------------------------
// Таймлайн
// ---------------------------------------------------------------------------

void PlaytestRigScenario::Tick(FPlaytestRigState& State, float DeltaTime)
{
	FPlaytestRigRun& Run = State.Run;
	if (!Run.bActive)
	{
		return;
	}

	// Сценарное время. TimeScale < 0.05 считаем нулём: прогон иначе встал бы
	// навсегда, а модуль и так зажимает ini-значение в [0.05, 10].
	const double Scale = FMath::Max(0.05, static_cast<double>(State.TimeScale));
	const double Scaled = static_cast<double>(DeltaTime) * Scale;
	const double Advanced = FMath::Clamp(Scaled, 0.0, MaxTickSeconds);
	if (Scaled > MaxTickSeconds && !GClampWarned)
	{
		GClampWarned = true;
		UE_LOG(LogPlaytestRig, Warning, TEXT("PlaytestRig: длинный кадр %.3f с — сценарное время ограничено %.2f с"), Scaled, MaxTickSeconds);
	}
	Run.Clock += Advanced;

	// 1) Запускаем все шаги, чьё время пришло. Список отсортирован по At, поэтому
	//    шаги с одинаковым At исполняются в порядке файла.
	for (FPlaytestRigStep& Step : Run.Steps)
	{
		if (!Step.bStarted && Step.At <= Run.Clock)
		{
			StartStep(Run, Step);
		}
	}

	// 2) Двигаем активные шаги: handto интерполируется, expect ищет строку.
	for (FPlaytestRigStep& Step : Run.Steps)
	{
		if (Step.bStarted && !Step.bFinished)
		{
			UpdateStep(State, Run, Step);
		}
	}

	// 3) Финиш строго по EndClock: сценарий всегда идёт до конца своей
	//    длительности, даже если все шаги уже отработали.
	if (Run.Clock >= Run.EndClock)
	{
		FinalizeRun(State, Run);
		CompleteRun(State);
	}
}

void PlaytestRigScenario::Stop(FPlaytestRigState& State)
{
	FPlaytestRigRun& Run = State.Run;
	if (!Run.bActive)
	{
		return;
	}

	UE_LOG(LogPlaytestRig, Warning, TEXT("PlaytestRig: сценарий '%s' остановлен на t=%.2f с"), *Run.Name, Run.Clock);

	AbortRun(Run, TEXT("прогон прерван (Playtest.Stop)"));
	CompleteRun(State);
}

// ---------------------------------------------------------------------------
// Отчёт
// ---------------------------------------------------------------------------

FString PlaytestRigScenario::BuildReport(const FPlaytestRigState& State, const FString& OutDir)
{
	const FPlaytestRigRun& Run = State.Run;

	// Итоги считаем по результатам шагов, а не по счётчикам Run: так отчёт верен
	// и после Stop(), где счётчики не менялись.
	int32 Passed = 0;
	int32 Failed = 0;
	int32 Aborted = 0;
	for (const FPlaytestRigStep& Step : Run.Steps)
	{
		if (Step.Result == TEXT("fail"))
		{
			++Failed;
		}
		else if (Step.Result == TEXT("aborted"))
		{
			++Aborted;
		}
		else if (Step.bFinished)
		{
			++Passed;
		}
		else
		{
			// Не должен случаться: CompleteRun дозакрывает все шаги. Но если
			// случится, честнее считать шаг непройденным.
			++Aborted;
		}
	}

	const bool bPass = (Failed == 0) && (Aborted == 0);

	TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("name"), Run.Name);
	Root->SetStringField(TEXT("path"), Run.Path);
	Root->SetStringField(TEXT("result"), bPass ? TEXT("PASS") : TEXT("FAIL"));
	Root->SetNumberField(TEXT("duration_s"), Run.EndClock);
	Root->SetNumberField(TEXT("elapsed_s"), Run.Clock);
	Root->SetNumberField(TEXT("steps_total"), Run.Steps.Num());
	Root->SetNumberField(TEXT("steps_passed"), Passed);
	Root->SetNumberField(TEXT("steps_failed"), Failed);
	Root->SetNumberField(TEXT("steps_aborted"), Aborted);
	Root->SetBoolField(TEXT("aborted"), Aborted > 0);
	Root->SetNumberField(TEXT("time_scale"), State.TimeScale);

	TArray<TSharedPtr<FJsonValue>> StepsJson;
	StepsJson.Reserve(Run.Steps.Num());
	for (const FPlaytestRigStep& Step : Run.Steps)
	{
		TSharedPtr<FJsonObject> StepJson = MakeShared<FJsonObject>();
		StepJson->SetNumberField(TEXT("at"), Step.At);
		StepJson->SetStringField(TEXT("kind"), KindToString(Step.Kind));
		StepJson->SetStringField(TEXT("text"), Step.Text);
		StepJson->SetStringField(TEXT("result"), Step.Result);
		StepJson->SetStringField(TEXT("detail"), Step.Detail);
		StepsJson.Add(MakeShared<FJsonValueObject>(StepJson));
	}
	Root->SetArrayField(TEXT("steps"), StepsJson);

	// Хвост журнала копируем под замком: строки пишет лог-устройство.
	TArray<FString> Tail;
	{
		FScopeLock Lock(&State.LogLock);
		const int32 Count = FMath::Min(ReportLogTail, State.LogLines.Num());
		const int32 From = State.LogLines.Num() - Count;
		if (Count > 0)
		{
			Tail.Append(State.LogLines.GetData() + From, Count);
		}
	}

	// Имя не LogJson: в модуле Json есть глобальная категория лога с тем же именем,
	// и локальная переменная даёт C4459 (shadow).
	TArray<TSharedPtr<FJsonValue>> LogTailJson;
	LogTailJson.Reserve(Tail.Num());
	for (const FString& Line : Tail)
	{
		LogTailJson.Add(MakeShared<FJsonValueString>(Line));
	}
	Root->SetArrayField(TEXT("log_tail"), LogTailJson);

	FString JsonText;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonText);
	if (!FJsonSerializer::Serialize(Root.ToSharedRef(), Writer))
	{
		UE_LOG(LogPlaytestRig, Error, TEXT("PlaytestRig: не удалось сериализовать отчёт сценария '%s'"), *Run.Name);
		return FString();
	}

	const FString Directory = OutDir.IsEmpty() ? ScenarioDirectory() : OutDir;
	IFileManager::Get().MakeDirectory(*Directory, /*Tree*/ true);

	const FString Base = SanitizeFileName(Run.Name);
	const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S_%s"));
	FString FullPath = FPaths::Combine(Directory, FString::Printf(TEXT("%s_report_%s.json"), *Base, *Stamp));
	for (int32 Suffix = 1; FPaths::FileExists(FullPath) && Suffix < 1000; ++Suffix)
	{
		FullPath = FPaths::Combine(Directory, FString::Printf(TEXT("%s_report_%s_%d.json"), *Base, *Stamp, Suffix));
	}

	if (!FFileHelper::SaveStringToFile(JsonText, *FullPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogPlaytestRig, Error, TEXT("PlaytestRig: не удалось записать отчёт '%s'"), *FullPath);
		return FString();
	}

	UE_LOG(LogPlaytestRig, Log, TEXT("PlaytestRig: отчёт записан: %s"), *FullPath);
	return FullPath;
}
