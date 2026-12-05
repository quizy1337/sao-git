// Copyright quizy. Все права зарезервированы.

#include "XR/PlaytestRigXR.h"

#include "PlaytestRig.h"
#include "PlaytestRigState.h"

#include "Engine/Engine.h"
#include "Features/IModularFeatures.h"
#include "HeadMountedDisplayBase.h"
#include "IHeadMountedDisplayModule.h"
#include "IMotionController.h"
#include "IXRTrackingSystem.h"
#include "Templates/SharedPointer.h"

// ---------------------------------------------------------------------------
// Виртуальный шлем: поддельные HMD и контроллеры для автотестов.
//
// Почему база — FHeadMountedDisplayBase: она уже реализует почти весь
// IXRTrackingSystem (через FXRTrackingSystemBase), IHeadMountedDisplay и
// IStereoRendering, поэтому здесь остаются только позы и флаги. Так же устроен
// движковый образец SimpleHMD.cpp (Engine\Plugins\Experimental\SimpleHMD\...\
// Private\SimpleHMD.cpp) — его и повторяем по структуре.
//
// Позы FPlaytestRigState уже в сантиметрах (UE units). Движок кладёт позицию из
// GetCurrentPose() в камеру без масштабирования (FDefaultXRCamera::UpdatePlayerCamera,
// XRBase\Private\DefaultXRCamera.cpp:123), поэтому WorldToMetersScale к позам
// не применяем — иначе шлем улетел бы на 100 м.
// ---------------------------------------------------------------------------

namespace
{

/** Имя XR-системы: по нему движковые логи и Describe() отличают наш шлем от OpenXR. */
const FName PlaytestXRSystemName(TEXT("PlaytestXR"));

/** Тип контроллера: попадает в логи, в UXRDeviceVisualizationComponent и в Describe(). */
const FName PlaytestMotionControllerTypeName(TEXT("PlaytestRig"));

/** Модуль HMD. Живёт от RegisterFeatures() до UnregisterFeatures(). */
TUniquePtr<class FPlaytestRigHMDModule> GHMDModule;

/** Модульная фича IMotionController. Живёт там же. */
TUniquePtr<class FPlaytestRigMotionController> GMotionController;

/** Индекс руки в FPlaytestRigState::HandLocation/HandRotation/bHandTracked. */
int32 HandSlot(const EPlaytestRigSide Side)
{
	// Порядок задан самим enum'ом: Left = 0, Right = 1 (Public\PlaytestRig.h:19-23),
	// и массивы в FPlaytestRigState объявлены ровно в этом порядке (PlaytestRigState.h:99-109).
	return static_cast<int32>(Side);
}

/**
 * Разбор MotionSource в сторону руки.
 * Имена "Left"/"Right" — это IMotionController::LeftHandSourceId/RightHandSourceId
 * (объявлены в Public\IMotionController.h:175-176, значения — в Private\IMotionController.cpp:8-9).
 * Ровно эти имена ставит и пешка проекта: SetTrackingMotionSource(FName(TEXT("Left"))).
 */
bool MotionSourceToSide(const FName MotionSource, EPlaytestRigSide& OutSide)
{
	if (MotionSource == IMotionController::LeftHandSourceId)
	{
		OutSide = EPlaytestRigSide::Left;
		return true;
	}

	if (MotionSource == IMotionController::RightHandSourceId)
	{
		OutSide = EPlaytestRigSide::Right;
		return true;
	}

	return false;
}

/**
 * Поддельный шлем.
 *
 * Наследуем TSharedFromThis сами: FHeadMountedDisplayBase его не даёт, а
 * GetStereoRenderingDevice() обязан вернуть валидный указатель на этот же объект
 * (см. комментарий у override ниже).
 */
class FPlaytestRigXRSystem final : public FHeadMountedDisplayBase, public TSharedFromThis<FPlaytestRigXRSystem, ESPMode::ThreadSafe>
{
public:
	FPlaytestRigXRSystem()
		: FHeadMountedDisplayBase(nullptr)
	{
		// База разрешает трекинг только при включённом стерео ИЛИ принудительно
		// (HeadMountedDisplayBase.cpp:89-101). Стерео у нас выключено намеренно,
		// поэтому без этой строки камера с bLockToHmd не прилипнет к нашей позе.
		SetHeadTrackingEnforced(true);
	}

	// ------------------------------------------------------------------ IXRTrackingSystem

	virtual FName GetSystemName() const override
	{
		return PlaytestXRSystemName;
	}

	virtual int32 GetXRSystemFlags() const override
	{
		return EXRSystemFlags::IsHeadMounted;
	}

	virtual bool DoesSupportPositionalTracking() const override
	{
		return true;
	}

	virtual bool EnumerateTrackedDevices(TArray<int32>& OutDevices, EXRTrackedDeviceType Type = EXRTrackedDeviceType::Any) override
	{
		// Контроллеры у нас живут в IMotionController, а не в трекинг-системе: движок
		// ищет их отдельной модульной фичей, поэтому здесь только сам шлем.
		if (Type == EXRTrackedDeviceType::Any || Type == EXRTrackedDeviceType::HeadMountedDisplay)
		{
			OutDevices.Add(IXRTrackingSystem::HMDDeviceId);
			return true;
		}

		return false;
	}

	virtual bool GetCurrentPose(int32 DeviceId, FQuat& OutOrientation, FVector& OutPosition) override
	{
		if (DeviceId != IXRTrackingSystem::HMDDeviceId)
		{
			return false;
		}

		// Позу читаем прямо из замороженного state: сценарий правит её через публичный
		// API FPlaytestRig::SetHead(), а здесь не нужны никакие преобразования.
		const FPlaytestRigState& State = FPlaytestRig::Get().GetState();
		OutPosition = State.HeadLocation;
		OutOrientation = State.HeadRotation.Quaternion();

		// Человечность: голова живого игрока покачивается (слабее рук).
		// Время — часы рига (детерминированные, воспроизводимые прогоны),
		// а не FPlatformTime.
		const FPlaytestRig& Rig = FPlaytestRig::Get();
		OutPosition += Rig.GetTremorOffset(Rig.GetState().RigTime, State.HeadTremorCm);

		return true;
	}

	virtual void SetTrackingOrigin(EHMDTrackingOrigin::Type /*NewOrigin*/) override
	{
		// origin всегда LocalFloor (см. GetTrackingOrigin): позы в state заданы от пола,
		// и «переезд» origin сломал бы соответствие сценария и мира.
	}

	virtual EHMDTrackingOrigin::Type GetTrackingOrigin() const override
	{
		return EHMDTrackingOrigin::LocalFloor;
	}

	virtual float GetWorldToMetersScale() const override
	{
		// Мир в сантиметрах — стандартный масштаб UE. Позы state тоже в сантиметрах.
		return 100.0f;
	}

	virtual void ResetOrientationAndPosition(float /*Yaw*/) override
	{
		// Сброс позы сделал бы результат сценария непредсказуемым: позу задаёт только
		// сценарий через FPlaytestRig::SetHead().
	}

	virtual IHeadMountedDisplay* GetHMDDevice() override
	{
		return this;
	}

	virtual TSharedPtr<IStereoRendering, ESPMode::ThreadSafe> GetStereoRenderingDevice() override
	{
		// Возвращаем себя, хотя стерео и выключено: базовый IXRTrackingSystem::
		// GetStereoRenderingDevice() содержит check(GetHMDDevice() == nullptr)
		// (Public\IXRTrackingSystem.h:317-321), а наш GetHMDDevice() возвращает this —
		// без оверрайда движок упал бы на инициализации (UEngine::InitializeHMDDevice()
		// зовёт этот метод всегда, UnrealEngine.cpp:4686).
		return AsShared();
	}

	virtual bool IsHeadTrackingAllowed() const override
	{
		// Формула из ТЗ: стерео ИЛИ принудительный трекинг.
		// База (HeadMountedDisplayBase.cpp:89-101) добавляет к ней ещё гейт редактора
		// UEditorEngine::IsHMDTrackingAllowed() (EditorEngine.cpp:6715), а тот в PIE на
		// «Play In Viewport» выключен по умолчанию (ULevelEditorPlaySettings::
		// ViewportGetsHMDControl, LevelEditorPlaySettings.h:269, «default = false»).
		// Для тестового шлема этот гейт неприемлем: прогон сценария в PIE остался бы
		// без слежения за головой, поэтому повторяем формулу напрямую.
		return IsStereoEnabled() || IsHeadTrackingEnforced();
	}

	// ------------------------------------------------------------------ IHeadMountedDisplay

	virtual bool IsHMDConnected() override
	{
		// Пешка поднимает камеру на 160 см, если шлем «не подключён»: для нас он подключён всегда.
		return true;
	}

	virtual bool IsHMDEnabled() const override
	{
		return true;
	}

	virtual void EnableHMD(bool /*bEnable*/) override
	{
	}

	virtual bool GetHMDMonitorInfo(MonitorInfo& MonitorDesc) override
	{
		// Физического монитора у виртуального шлема нет; остальные поля MonitorInfo
		// уже обнулены его конструктором (IHeadMountedDisplay.h:77-87).
		MonitorDesc.MonitorName.Empty();
		return false;
	}

	virtual void GetFieldOfView(float& OutHFOVInDegrees, float& OutVFOVInDegrees) const override
	{
		OutHFOVInDegrees = 90.0f;
		OutVFOVInDegrees = 90.0f;
	}

	virtual void SetInterpupillaryDistance(float /*NewInterpupillaryDistance*/) override
	{
	}

	virtual float GetInterpupillaryDistance() const override
	{
		// 64 мм — типичное значение, взято как у SimpleHMD (SimpleHMD.cpp:90).
		return 0.064f;
	}

	virtual bool IsChromaAbCorrectionEnabled() const override
	{
		return false;
	}

	// ------------------------------------------------------------------ IStereoRendering

	virtual bool IsStereoEnabled() const override
	{
		// Стерео выключено намеренно: тестовый прогон идёт одним видом, а трекинг
		// головы включается через SetHeadTrackingEnforced(true) в конструкторе.
		return false;
	}

	virtual bool EnableStereo(bool /*bStereo*/) override
	{
		return false;
	}

	virtual void AdjustViewRect(const int32 /*ViewIndex*/, int32& /*X*/, int32& /*Y*/, uint32& /*SizeX*/, uint32& /*SizeY*/) const override
	{
		// Вид один и занимает весь вьюпорт — резать нечего.
	}

	virtual FMatrix GetStereoProjectionMatrix(const int32 /*ViewIndex*/) const override
	{
		// Не вызывается при выключенном стерео (FDefaultXRCamera спрашивает матрицу только
		// при DoesSupportLateProjectionUpdate(), а он у нас false). Возвращаем identity,
		// чтобы не отдавать мусор, если кто-то всё же спросит.
		return FMatrix::Identity;
	}
};

/**
 * Поддельные контроллеры: одна модульная фича IMotionController на обе руки.
 */
class FPlaytestRigMotionController final : public IMotionController
{
public:
	// ------------------------------------------------------------------ IMotionController

	virtual FName GetMotionControllerDeviceTypeName() const override
	{
		return PlaytestMotionControllerTypeName;
	}

	virtual bool GetControllerOrientationAndPosition(const int32 /*ControllerIndex*/, const FName MotionSource, FRotator& OutOrientation, FVector& OutPosition, float /*WorldToMetersScale*/) const override
	{
		// ControllerIndex не различаем: у виртуального игрока ровно один набор рук.
		// WorldToMetersScale не применяем — позы в state уже в сантиметрах (UE units).
		return GetHandPose(MotionSource, OutOrientation, OutPosition);
	}

	virtual bool GetControllerOrientationAndPosition(const int32 ControllerIndex, const FName MotionSource, FRotator& OutOrientation, FVector& OutPosition, bool& OutbProvidedLinearVelocity, FVector& OutLinearVelocity, bool& OutbProvidedAngularVelocity, FVector& OutAngularVelocityAsAxisAndLength, bool& OutbProvidedLinearAcceleration, FVector& OutLinearAcceleration, float WorldToMetersScale) const override
	{
		// Скоростей у поддельных контроллеров нет: честно сообщаем «не предоставлены»,
		// иначе сенсоры вроде USaoMotionSlotComponent получат выдуманную скорость.
		OutbProvidedLinearVelocity = false;
		OutLinearVelocity = FVector::ZeroVector;
		OutbProvidedAngularVelocity = false;
		OutAngularVelocityAsAxisAndLength = FVector::ZeroVector;
		OutbProvidedLinearAcceleration = false;
		OutLinearAcceleration = FVector::ZeroVector;

		return GetControllerOrientationAndPosition(ControllerIndex, MotionSource, OutOrientation, OutPosition, WorldToMetersScale);
	}

	virtual bool GetControllerOrientationAndPositionForTime(const int32 ControllerIndex, const FName MotionSource, FTimespan /*Time*/, bool& OutTimeWasUsed, FRotator& OutOrientation, FVector& OutPosition, bool& OutbProvidedLinearVelocity, FVector& OutLinearVelocity, bool& OutbProvidedAngularVelocity, FVector& OutAngularVelocityAsAxisAndLength, bool& OutbProvidedLinearAcceleration, FVector& OutLinearAcceleration, float WorldToMetersScale) const override
	{
		// Субкадровой историей поз мы не располагаем — отдаём текущую позу и говорим,
		// что время не использовано (штатное поведение платформ без такой поддержки,
		// см. комментарий в IMotionController.h:97-99).
		OutTimeWasUsed = false;

		return GetControllerOrientationAndPosition(ControllerIndex, MotionSource, OutOrientation, OutPosition, OutbProvidedLinearVelocity, OutLinearVelocity, OutbProvidedAngularVelocity, OutAngularVelocityAsAxisAndLength, OutbProvidedLinearAcceleration, OutLinearAcceleration, WorldToMetersScale);
	}

	virtual ETrackingStatus GetControllerTrackingStatus(const int32 /*ControllerIndex*/, const FName MotionSource) const override
	{
		EPlaytestRigSide Side;
		if (!MotionSourceToSide(MotionSource, Side))
		{
			return ETrackingStatus::NotTracked;
		}

		const FPlaytestRigState& State = FPlaytestRig::Get().GetState();
		return State.bHandTracked[HandSlot(Side)] ? ETrackingStatus::Tracked : ETrackingStatus::NotTracked;
	}

	virtual void EnumerateSources(TArray<FMotionControllerSource>& SourcesOut) const override
	{
		// FMotionControllerSource конструируется из FName (IMotionController.h:34).
		SourcesOut.Add(FMotionControllerSource(IMotionController::LeftHandSourceId));
		SourcesOut.Add(FMotionControllerSource(IMotionController::RightHandSourceId));
	}

	virtual float GetCustomParameterValue(const FName /*MotionSource*/, FName /*ParameterName*/, bool& bOutValueFound) const override
	{
		// Своих параметров у поддельных контроллеров нет.
		bOutValueFound = false;
		return 0.0f;
	}

	virtual bool GetHandJointPosition(const FName /*MotionSource*/, int /*jointIndex*/, FVector& /*OutPosition*/) const override
	{
		// Скелета кисти у нас нет: hand tracking не эмулируем.
		return false;
	}

private:
	/** Поза руки из state; false — если источник не наш или рука сейчас нетрекаема. */
	static bool GetHandPose(const FName MotionSource, FRotator& OutOrientation, FVector& OutPosition)
	{
		EPlaytestRigSide Side;
		if (!MotionSourceToSide(MotionSource, Side))
		{
			return false;
		}

		const FPlaytestRigState& State = FPlaytestRig::Get().GetState();
		const int32 Slot = HandSlot(Side);

		if (!State.bHandTracked[Slot])
		{
			// Нетрекаемая рука должна именно потерять трекинг, а не получить позу по
			// умолчанию — иначе сценарий «контроллер пропал» нечем проверить.
			return false;
		}

		OutPosition = State.HandLocation[Slot];
		OutOrientation = State.HandRotation[Slot];

		// Человечность: дрожание кисти (8–12 Гц) — как у живой руки, а не робота.
		// Время — часы рига (детерминированные), левая рука сдвинута по фазе
		// (0.37 с), чтобы руки не дрожали синхронно.
		const double RigTime = FPlaytestRig::Get().GetState().RigTime;
		const FPlaytestRig& Rig = FPlaytestRig::Get();
		OutPosition += Rig.GetTremorOffset(RigTime + (Side == EPlaytestRigSide::Left ? 0.37 : 0.0), State.TremorCm);

		return true;
	}
};

/**
 * Модуль HMD: движок перебирает такие модули в FEngineLoop::PreInitHMDDevice()
 * (LaunchEngineLoop.cpp:7070-7121) и в UEngine::InitializeHMDDevice()
 * (UnrealEngine.cpp:4583-4705).
 */
class FPlaytestRigHMDModule final : public IHeadMountedDisplayModule
{
public:
	virtual FString GetModuleKeyName() const override
	{
		// Ключ секции [HMDPluginPriority] в GEngineIni (IHeadMountedDisplayModule.h:33-59).
		return TEXT("PlaytestRig");
	}

	virtual bool PreInit() override
	{
		// false — движок снимает модуль с регистрации (LaunchEngineLoop.cpp:7109-7116),
		// поэтому выключенный риг не мешает живому OpenXR.
		return FPlaytestRig::Get().IsXREnabled();
	}

	virtual bool IsHMDConnected() override
	{
		// Для движка виртуальный шлем «подключён», когда включён XR-режим рига
		// (UEngine::InitializeHMDDevice() опрашивает это до CreateTrackingSystem(),
		// UnrealEngine.cpp:4639).
		return FPlaytestRig::Get().IsXREnabled();
	}

	virtual TSharedPtr<IXRTrackingSystem, ESPMode::ThreadSafe> CreateTrackingSystem() override
	{
		if (!FPlaytestRig::Get().IsXREnabled())
		{
			return nullptr;
		}

		TSharedRef<FPlaytestRigXRSystem, ESPMode::ThreadSafe> NewSystem = MakeShared<FPlaytestRigXRSystem, ESPMode::ThreadSafe>();
		UE_LOG(LogPlaytestRig, Log, TEXT("XR: tracking system PlaytestXR created"));
		return NewSystem;
	}
};

} // namespace

// ---------------------------------------------------------------------------
// Публичный API слоя (XR\PlaytestRigXR.h)
// ---------------------------------------------------------------------------

void PlaytestRigXR::RegisterFeatures()
{
	IModularFeatures& ModularFeatures = IModularFeatures::Get();

	// Порядок не важен, но контроллер регистрируем первым: тогда к моменту, когда
	// движок создаст шлем, источники рук уже видны UXRDeviceVisualizationComponent.
	if (!GMotionController.IsValid())
	{
		GMotionController = MakeUnique<FPlaytestRigMotionController>();
		ModularFeatures.RegisterModularFeature(IMotionController::GetModularFeatureName(), GMotionController.Get());
	}

	if (!GHMDModule.IsValid())
	{
		GHMDModule = MakeUnique<FPlaytestRigHMDModule>();
		// Регистрируем вручную, а не через IHeadMountedDisplayModule::StartupModule():
		// базовая реализация StartupModule() (IHeadMountedDisplayModule.h:97-100) сделала
		// бы то же самое, но вызвала бы двойную регистрацию.
		ModularFeatures.RegisterModularFeature(IHeadMountedDisplayModule::GetModularFeatureName(), GHMDModule.Get());
	}

	UE_LOG(LogPlaytestRig, Log, TEXT("XR: modular features registered (HMD + MotionController), XR=%s"),
		FPlaytestRig::Get().IsXREnabled() ? TEXT("on") : TEXT("off"));
}

void PlaytestRigXR::UnregisterFeatures()
{
	IModularFeatures& ModularFeatures = IModularFeatures::Get();

	// Модуль мог быть уже снят движком (PreInit() == false или модуль не выбран —
	// LaunchEngineLoop.cpp:7115, UnrealEngine.cpp:4679): UnregisterModularFeature()
	// спокойно переживает отсутствие записи (ModularFeatures.cpp:67-79).
	if (GHMDModule.IsValid())
	{
		ModularFeatures.UnregisterModularFeature(IHeadMountedDisplayModule::GetModularFeatureName(), GHMDModule.Get());
		GHMDModule.Reset();
	}

	if (GMotionController.IsValid())
	{
		ModularFeatures.UnregisterModularFeature(IMotionController::GetModularFeatureName(), GMotionController.Get());
		GMotionController.Reset();
	}
}

FString PlaytestRigXR::Describe()
{
	FString Out = FString::Printf(TEXT("XR=%s hmdModule=%s"),
		FPlaytestRig::Get().IsXREnabled() ? TEXT("on") : TEXT("off"),
		GHMDModule.IsValid() ? TEXT("registered") : TEXT("missing"));

	if (GEngine == nullptr || !GEngine->XRSystem.IsValid())
	{
		Out += TEXT(" system=none");
		return Out;
	}

	IXRTrackingSystem* System = GEngine->XRSystem.Get();
	const bool bOurs = (System->GetSystemName() == PlaytestXRSystemName);

	FQuat HeadOrientation;
	FVector HeadPosition;
	const bool bHeadTracked = System->GetCurrentPose(IXRTrackingSystem::HMDDeviceId, HeadOrientation, HeadPosition);

	Out += FString::Printf(TEXT(" system=%s ours=%s head=%s"),
		*System->GetSystemName().ToString(),
		bOurs ? TEXT("yes") : TEXT("no"),
		bHeadTracked ? *HeadPosition.ToCompactString() : TEXT("untracked"));

	if (IHeadMountedDisplay* HMD = System->GetHMDDevice())
	{
		float HFOV = 0.0f;
		float VFOV = 0.0f;
		HMD->GetFieldOfView(HFOV, VFOV);
		Out += FString::Printf(TEXT(" fov=%.0f/%.0f"), HFOV, VFOV);
	}

	// Список источников спрашиваем только на game thread: сторонние реализации
	// (например, OpenXRInput.cpp:1467) проверяют поток внутри EnumerateSources().
	if (IsInGameThread())
	{
		const TArray<IMotionController*> Controllers = IModularFeatures::Get().GetModularFeatureImplementations<IMotionController>(IMotionController::GetModularFeatureName());
		for (const IMotionController* Controller : Controllers)
		{
			if (Controller == nullptr)
			{
				continue;
			}

			TArray<FMotionControllerSource> Sources;
			Controller->EnumerateSources(Sources);

			FString SourceNames;
			for (const FMotionControllerSource& Source : Sources)
			{
				if (!SourceNames.IsEmpty())
				{
					SourceNames += TEXT(",");
				}
				SourceNames += Source.SourceName.ToString();
			}

			Out += FString::Printf(TEXT("; controller=%s sources=[%s]"),
				*Controller->GetMotionControllerDeviceTypeName().ToString(),
				*SourceNames);
		}
	}

	UE_LOG(LogPlaytestRig, Log, TEXT("XR status: %s"), *Out);
	return Out;
}
