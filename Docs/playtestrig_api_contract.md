# Контракт API PlaytestRig — проверено по исходникам UE 5.8.4

**Зачем этот файл.** Плагин `PlaytestRig` подменяет движку шлем, контроллеры, ввод, сценарии
и отчёты. Это не прикладной код: если сигнатура или путь заголовка разойдутся с движком,
ошибка будет не «мелкой», а в лучшем случае C2039/C2664, в худшем — молчаливое отсутствие
поддельного шлема. Поэтому каждый символ ниже **сверен чтением локальных исходников
UE 5.8.4**, а не взят «по памяти».

**Корень движка:** `C:\Program Files\Epic Games\UE_5.8\Engine` (далее пути от него).
**Дата сверки:** 2026-11-17. **Проверка:** поиск по `Engine\Source` и `Engine\Plugins`
(`Select-String`), строка из объявления, не из использования.

## Как перепроверить после обновления движка

```powershell
$E = 'C:\Program Files\Epic Games\UE_5.8\Engine'
# пример: где объявлен GetCurrentPose
Get-ChildItem "$E\Source\Runtime\HeadMountedDisplay" -Recurse -Filter *.h |
  Select-String 'GetCurrentPose'
# пример: не переехал ли FRegexPattern
Get-ChildItem "$E\Source\Runtime\Core" -Recurse -Filter Regex.h | Select-Object FullName
```

Файл считается устаревшим, как только любая строка ниже не совпала: сначала правка кода,
потом правка этой таблицы.

---

## 1. XR: поддельный шлем (слой XR)

`FHeadMountedDisplayBase` — готовый каркас, но **сам он почти ничего не объявляет**:
`GetSystemName`, `GetCurrentPose`, `EnumerateTrackedDevices` и прочее живут в его базовых
интерфейсах. Это главная ловушка слоя: искать метод нужно не в `HeadMountedDisplayBase.h`.

| Символ | Точная сигнатура (как в заголовке) | Файл:строка |
|---|---|---|
| `FHeadMountedDisplayBase` | `class FHeadMountedDisplayBase : public FXRTrackingSystemBase, public IHeadMountedDisplay, public IStereoRendering` | `Engine\Plugins\Runtime\XRBase\Source\XRBase\Public\HeadMountedDisplayBase.h:17` |
| конструктор | `UE_API FHeadMountedDisplayBase(IARSystemSupport* InARImplementation);` | там же `:21` |
| `IsHeadTrackingAllowed` (переопределение) | `UE_API virtual bool IsHeadTrackingAllowed() const override;` | там же `:37` |
| `SetHeadTrackingEnforced` (переопределение) | `UE_API virtual void SetHeadTrackingEnforced(bool bEnabled) override;` | там же `:42` |
| `FXRTrackingSystemBase` | `class FXRTrackingSystemBase : public IXRTrackingSystem` | `...\XRBase\Public\XRTrackingSystemBase.h:28` |
| `DoesSupportPositionalTracking` (дефолт базы) | `virtual bool DoesSupportPositionalTracking() const override { return false; }` | там же `:38` |
| `IsTracking` | `UE_API virtual bool IsTracking(int32 DeviceId) override;` | там же `:63` |
| `SetTrackingOrigin` (дефолт базы) | `virtual void SetTrackingOrigin(EHMDTrackingOrigin::Type NewOrigin) override { }` | там же `:121` |
| `GetTrackingOrigin` (дефолт базы) | `virtual EHMDTrackingOrigin::Type GetTrackingOrigin() const override` | там же `:128` |
| `IXRTrackingSystem` | `class  IXRTrackingSystem : public IModularFeature, public IXRSystemIdentifier` | `Engine\Source\Runtime\HeadMountedDisplay\Public\IXRTrackingSystem.h:46` |
| `HMDDeviceId` | `static constexpr int32 HMDDeviceId = 0;` | там же `:70` |
| `GetXRSystemFlags` | `virtual int32 GetXRSystemFlags() const = 0;` | там же `:63` |
| `DoesSupportPositionalTracking` | `virtual bool DoesSupportPositionalTracking() const = 0;` | там же `:75` |
| `EnumerateTrackedDevices` | `virtual bool EnumerateTrackedDevices(TArray<int32>& OutDevices, EXRTrackedDeviceType Type = EXRTrackedDeviceType::Any) = 0;` | там же `:106` |
| `GetCurrentPose` | `virtual bool GetCurrentPose(int32 DeviceId, FQuat& OutOrientation, FVector& OutPosition) = 0;` | там же `:132` |
| `SetTrackingOrigin` | `virtual void SetTrackingOrigin(EHMDTrackingOrigin::Type NewOrigin) = 0;` | там же `:173` |
| `GetTrackingOrigin` | `virtual EHMDTrackingOrigin::Type GetTrackingOrigin() const = 0;` | там же `:178` |
| `GetHMDDevice` | `virtual class IHeadMountedDisplay* GetHMDDevice() { return nullptr; }` | там же `:309` |
| `IsHeadTrackingAllowed` | `virtual bool IsHeadTrackingAllowed() const = 0;` | там же `:344` |
| `SetHeadTrackingEnforced` | `virtual void SetHeadTrackingEnforced(bool bEnabled) {};` | там же `:362` |
| `IXRSystemIdentifier` (даёт `GetSystemName`) | `class IXRSystemIdentifier` | `...\HeadMountedDisplay\Public\IIdentifiableXRDevice.h:13` |
| `GetSystemName` | `virtual FName GetSystemName() const = 0;` | там же `:22` |
| `IHeadMountedDisplay` | `class IHeadMountedDisplay : public IModuleInterface` | `...\HeadMountedDisplay\Public\IHeadMountedDisplay.h:37` |
| `IsHMDConnected` | `virtual bool IsHMDConnected() = 0;` | там же `:46` |
| `IsHMDEnabled` | `virtual bool IsHMDEnabled() const = 0;` | там же `:51` |
| `GetHMDName` | `virtual FName GetHMDName() const = 0;` (в базе уже реализовано как `GetSystemName()`) | там же `:66` |
| `GetFieldOfView` | `virtual void GetFieldOfView(float& InOutHFOVInDegrees, float& InOutVFOVInDegrees) const = 0;` | там же `:98` |
| `IStereoRendering` | `class IStereoRendering` | `Engine\Source\Runtime\Engine\Public\StereoRendering.h:40` |
| `IsStereoEnabled` | `virtual bool IsStereoEnabled() const = 0;` | там же `:48` |
| `IHeadMountedDisplayModule` | `class IHeadMountedDisplayModule : public IModuleInterface, public IModularFeature` | `...\HeadMountedDisplay\Public\IHeadMountedDisplayModule.h:18` |
| `GetModularFeatureName` | `static FName GetModularFeatureName()` | там же `:21` |
| `GetModuleKeyName` | `virtual FString GetModuleKeyName() const = 0;` | там же `:28` |
| `PreInit` | `virtual bool PreInit() { return true; }` | там же `:105` |
| `CreateTrackingSystem` | `virtual TSharedPtr< class IXRTrackingSystem, ESPMode::ThreadSafe > CreateTrackingSystem() = 0;` | там же `:149` |
| `IModularFeatures::RegisterModularFeature` | `virtual void RegisterModularFeature( const FName Type, class IModularFeature* ModularFeature ) = 0;` | `Engine\Source\Runtime\Core\Public\Features\IModularFeatures.h:124` |
| `IModularFeatures::UnregisterModularFeature` | `virtual void UnregisterModularFeature( const FName Type, class IModularFeature* ModularFeature ) = 0;` | там же `:133` |
| `IModularFeatures::GetModularFeatureImplementations` | `inline TArray< TModularFeature* > GetModularFeatureImplementations( const FName Type )` | там же `:66` |

**Ключевое следствие для слоя XR:** `FHeadMountedDisplayBase::IsHeadTrackingAllowed()` =
`IsStereoEnabled() || IsHeadTrackingEnforced()` (реализация —
`Engine\Plugins\Runtime\XRBase\Source\XRBase\Private\HeadMountedDisplayBase.cpp:89–91`).
При `IsStereoEnabled() == false` без `SetHeadTrackingEnforced(true)` камера `bLockToHmd`
к нашей позе не прилипнет — поэтому вызов в конструкторе обязателен.

### 1.1 Контроллеры (`IMotionController`)

| Символ | Точная сигнатура | Файл:строка |
|---|---|---|
| `IMotionController` | `class IMotionController : public IModularFeature` | `...\HeadMountedDisplay\Public\IMotionController.h:47` |
| `GetModularFeatureName` | `static FName GetModularFeatureName()` | там же `:53` |
| `GetMotionControllerDeviceTypeName` | `virtual FName GetMotionControllerDeviceTypeName() const = 0;` | там же `:63` |
| `GetControllerOrientationAndPosition` (короткая) | `virtual bool GetControllerOrientationAndPosition(const int32 ControllerIndex, const FName MotionSource, FRotator& OutOrientation, FVector& OutPosition, float WorldToMetersScale) const = 0;` | там же `:76` |
| `GetControllerOrientationAndPosition` (полная, со скоростями) | `virtual bool GetControllerOrientationAndPosition(const int32 ControllerIndex, const FName MotionSource, FRotator& OutOrientation, FVector& OutPosition, bool& OutbProvidedLinearVelocity, FVector& OutLinearVelocity, bool& OutbProvidedAngularVelocity, FVector& OutAngularVelocityAsAxisAndLength, bool& OutbProvidedLinearAcceleration, FVector& OutLinearAcceleration, float WorldToMetersScale) const = 0;` | там же `:95` |
| `GetControllerOrientationAndPositionForTime` | `virtual bool GetControllerOrientationAndPositionForTime(const int32 ControllerIndex, const FName MotionSource, FTimespan Time, bool& OutTimeWasUsed, FRotator& OutOrientation, FVector& OutPosition, bool& OutbProvidedLinearVelocity, FVector& OutLinearVelocity, bool& OutbProvidedAngularVelocity, FVector& OutAngularVelocityAsAxisAndLength, bool& OutbProvidedLinearAcceleration, FVector& OutLinearAcceleration, float WorldToMetersScale) const = 0;` | там же `:117` |
| `GetControllerTrackingStatus` | `virtual ETrackingStatus GetControllerTrackingStatus(const int32 ControllerIndex, const FName MotionSource) const = 0;` | там же `:132` |
| `EnumerateSources` | `virtual void EnumerateSources(TArray<FMotionControllerSource>& SourcesOut) const = 0;` | там же `:139` |
| `GetCustomParameterValue` | `virtual float GetCustomParameterValue(const FName MotionSource, FName ParameterName, bool& bOutValueFound) const = 0;` | там же `:150` |
| `GetHandJointPosition` | `virtual bool GetHandJointPosition(const FName MotionSource, int jointIndex, FVector& OutPosition) const = 0;` | там же `:152` |
| `LeftHandSourceId` / `RightHandSourceId` | `static HEADMOUNTEDDISPLAY_API FName LeftHandSourceId;` / `... RightHandSourceId;` | там же `:175` и `:176` |

**Уточнение к ТЗ задачи XR-слоя:** `GetCustomParameterValue` возвращает **`float`**, а не
`bool` (в раннем наброске он был назван в ряду «bool-методов»). Ошибка компиляции здесь
была бы про возвращаемый тип.

---

## 2. Ввод: синтетические клавиши и оси (слой Input)

| Символ | Точная сигнатура | Файл:строка |
|---|---|---|
| `UPlayerInput` | `class UPlayerInput : public UObject` | `Engine\Source\Runtime\Engine\Classes\GameFramework\PlayerInput.h:432` |
| `UPlayerInput::InputKey` (рабочая перегрузка) | `ENGINE_API virtual bool InputKey(const FInputKeyEventArgs& Params);` | там же `:622` |
| `UPlayerInput::InputKey` (устаревшая, не использовать) | `UE_DEPRECATED(5.6, "Use the version which takes a FInputKeyEventArgs instead.") ENGINE_API virtual bool InputKey(const FInputKeyParams& Params) final;` | там же `:616–618` |
| `FInputKeyEventArgs` | `struct FInputKeyEventArgs` | `Engine\Source\Runtime\Engine\Public\InputKeyEventArgs.h:21` |
| полный конструктор | `ENGINE_API FInputKeyEventArgs(FViewport* InViewport, const FInputDeviceId InInputDevice, const FKey& InKey, const EInputEvent InEvent, const float InAmountDepressed, const bool bInIsTouchEvent, const uint64 InEventTimestamp);` | там же `:40` |
| `CreateSimulated` | `static ENGINE_API FInputKeyEventArgs CreateSimulated(const FKey& InKey, const EInputEvent InEvent, const float AmountDepressed, const int32 InNumSamplesOverride = -1, const FInputDeviceId InputDevice = INPUTDEVICEID_NONE, const bool bIsTouchEvent = false, FViewport* Viewport = nullptr);` | там же `:136` |
| `EInputEvent` | `enum EInputEvent : int` (`IE_Pressed`, `IE_Released`, `IE_Axis`, …) | `Engine\Source\Runtime\Engine\Classes\Engine\EngineBaseTypes.h:28` |

Плагин вызывает `Input->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Value, NumSamples))`
— то есть идёт по штатной ветке «ввод не от живого устройства» (`bIsSimulated` выставляется
внутри фабрики), а не собирает `FInputKeyEventArgs` руками с фиктивным вьюпортом.

---

## 3. Сценарии: JSON, regex, скриншот, лог (слой Scenario)

| Символ | Точная сигнатура | Файл:строка |
|---|---|---|
| `TJsonSerializer` | `template<typename Policy = FJsonSerializerPolicy_JsonObject> class TJsonSerializer` | `Engine\Source\Runtime\Json\Public\Serialization\JsonSerializer.h:289–290` |
| `FJsonSerializer` | `using FJsonSerializer = TJsonSerializer<FJsonSerializerPolicy_JsonObject>;` | там же `:676` |
| `Deserialize` (объект) | `template <class CharType> static bool Deserialize(const TSharedRef<TJsonReader<CharType>>& Reader, typename Policy::FValue& OutValue, EFlags InOptions = EFlags::None)` | там же `:300–301` |
| `TJsonReaderFactory` | `template <class CharType = TCHAR> class TJsonReaderFactory` | `Engine\Source\Runtime\Json\Public\Serialization\JsonReader.h:1077–1078` |
| `Create` (из строки) | `static TSharedRef<TJsonReader<TElementType_T<StringType>>> Create(const StringType& JsonString)` | там же `:1088` |
| `Create` (из архива) | `static TSharedRef<TJsonReader<CharType>> Create(FArchive* const Stream)` | там же `:1093` |
| `FRegexPattern` | `class FRegexPattern` | `Engine\Source\Runtime\Core\Public\Internationalization\Regex.h:22` |
| конструктор `FRegexPattern` | `CORE_API explicit FRegexPattern(const FString& SourceString, ERegexPatternFlags Flags = ERegexPatternFlags::None);` | там же `:27` |
| `FRegexMatcher` | `class FRegexMatcher` | там же `:43` |
| конструктор `FRegexMatcher` | `CORE_API FRegexMatcher(const FRegexPattern& SourcePattern, const FString& Input);` | там же `:46` |
| `FindNext` | `CORE_API bool FindNext();` | там же `:55` |
| `FScreenshotRequest` | `struct FScreenshotRequest` | `Engine\Source\Runtime\Engine\Public\UnrealClient.h:198` |
| `RequestScreenshot` (в файл) | `static ENGINE_API void RequestScreenshot(const FString& InFilename, bool bInShowUI, bool bAddFilenameSuffix, bool bHdrScreenshot = false, const FIntRect& InViewRect = FIntRect(), const bool bInRestrictToGameViewport = false);` | там же `:219` |
| `FOutputDevice` | `class FOutputDevice` | `Engine\Source\Runtime\Core\Public\Misc\OutputDevice.h:137` |
| `Serialize` (чистая виртуальная) | `virtual void Serialize( const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category ) = 0;` | там же `:150` |
| `Serialize` (перегрузка со временем) | `virtual void Serialize( const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category, const double Time )` | там же `:151` |
| `FOutputDeviceRedirector` (то, чем является `GLog`) | `class FOutputDeviceRedirector final : public FOutputDevice` | `Engine\Source\Runtime\Core\Public\Misc\OutputDeviceRedirector.h:53` |
| `AddOutputDevice` | `CORE_API void AddOutputDevice(FOutputDevice* OutputDevice);` | там же `:70` |
| `RemoveOutputDevice` | `CORE_API void RemoveOutputDevice(FOutputDevice* OutputDevice);` | там же `:77` |
| `GLog` | `#define GLog GetGlobalLogSingleton()` | `Engine\Source\Runtime\Core\Public\CoreGlobals.h:95` |
| `UEngine::Exec` (для шагов `exec`) | `ENGINE_API virtual bool Exec( UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Out=*GLog ) override;` | `Engine\Source\Runtime\Engine\Classes\Engine\Engine.h:2437` |

**Расхождение с ТЗ (важно):** заголовок `FRegexPattern` в 5.8.4 — **`Misc/Regex.h` не
существует**, правильный путь `Internationalization/Regex.h`. Включение `#include "Misc/Regex.h"`
даст ошибку «файл не найден».

---

## 4. Модуль: тик, консоль, конфиг, командная строка

| Символ | Точная сигнатура | Файл:строка |
|---|---|---|
| `FTSTicker` | `class FTSTicker` | `Engine\Source\Runtime\Core\Public\Containers\Ticker.h:26` |
| `FTickerDelegate` | `DECLARE_DELEGATE_RetVal_OneParam(bool, FTickerDelegate, float);` | там же `:21` |
| `GetCoreTicker` | `[[nodiscard]] static CORE_API FTSTicker& GetCoreTicker();` | там же `:35` |
| `AddTicker` (делегат) | `CORE_API FDelegateHandle AddTicker(const FTickerDelegate & InDelegate, float InDelay = 0.0f);` | там же `:45` |
| `AddTicker` (имя + функция) | `CORE_API FDelegateHandle AddTicker(const TCHAR* InName, float InDelay, TUniqueFunction<bool(float)>&& InFunction);` | там же `:56` |
| `RemoveTicker` | `static CORE_API void RemoveTicker(FDelegateHandle Handle);` | там же `:66` |
| `FAutoConsoleCommandWithWorldAndArgs` | `class FAutoConsoleCommandWithWorldAndArgs : private FAutoConsoleObject` | `Engine\Source\Runtime\Core\Public\HAL\IConsoleManager.h:2411` |
| конструктор | `FORCEINLINE FAutoConsoleCommandWithWorldAndArgs(const TCHAR* Name, const TCHAR* Help, const FConsoleCommandWithWorldAndArgsDelegate& Command, uint32 Flags = ECVF_Default)` | там же `:2423` |
| `FConfigCacheIni` | `class FConfigCacheIni` | `Engine\Source\Runtime\Core\Public\Misc\ConfigCacheIni.h:1264` |
| `GetFloat` (секция/ключ/файл) | `CORE_API bool GetFloat(const TCHAR* Section, const TCHAR* Key, float& Value, const FString& Filename);` | там же `:1504–1510` |
| `GetBool` (секция/ключ/файл) | `CORE_API bool GetBool(const TCHAR* Section, const TCHAR* Key, bool& Value, const FString& Filename);` | там же `:1518–1524` |
| `GConfig` | `extern CORE_API FConfigCacheIni* GConfig;` | `Engine\Source\Runtime\Core\Public\CoreGlobals.h:96` |
| `GEngineIni` | `extern CORE_API FString GEngineIni;` | там же `:423` |
| `GGameIni` | `extern CORE_API FString GGameIni;` | там же `:439` |
| `FParse` | `struct FParse` | `Engine\Source\Runtime\Core\Public\Misc\Parse.h:21` |
| `FParse::Param` | `static CORE_API bool Param( const TCHAR* Stream, const TCHAR* Param );` | там же `:127` |
| `FParse::Value` (`FString`) | `static CORE_API bool Value(const TCHAR* Stream, const TCHAR* Match, FString& Value, bool bShouldStopOnSeparator =true, const TCHAR** OptStreamGotTo = nullptr);` | там же `:71` |
| `FCommandLine` | `struct FCommandLine` | `Engine\Source\Runtime\Core\Public\Misc\CommandLine.h:45` |
| `FCommandLine::Get` | `CORE_API static const TCHAR* Get();` | там же `:58` |
| `IMPLEMENT_MODULE` | `#define IMPLEMENT_MODULE( ModuleImplClass, ModuleName )` | `Engine\Source\Runtime\Core\Public\Modules\ModuleManager.h:946` (вариант без `IMPLEMENT_GAME_MODULE` — `:955`, `:985`) |

---

## 5. Что проверяющему стоит подтвердить отдельно

1. **`GetCustomParameterValue` возвращает `float`** (см. 1.1) — тип в заголовке плагина
   должен совпадать.
2. **`IsHeadTrackingAllowed` = `IsStereoEnabled() || IsHeadTrackingEnforced()`** —
   без `SetHeadTrackingEnforced(true)` поддельный шлем не прилипнет к камере.
3. **`GetSystemName` берётся из `IXRSystemIdentifier`**, а не из `IXRTrackingSystem`;
   при компиляции `override` на `GetSystemName` в классе-наследнике
   `FHeadMountedDisplayBase` ошибки не даст, но забытый `override` — даст.
4. **Заголовок regex — `Internationalization/Regex.h`** (в ТЗ был `Misc/Regex.h`).
5. **`UnrealEditor.exe` в 5.8.4 лежит в `Engine\Binaries\Win64\`**, а не в `Engine\`
   (путь из ТЗ `Engine\UnrealEditor.exe` не существует). `run_playtest.ps1` проверяет оба.
6. Ни один символ выше **не** помечен в 5.8 как `UE_DEPRECATED`, кроме перегрузки
   `UPlayerInput::InputKey(const FInputKeyParams&)` — её использовать нельзя.

## 6. Ещё не сверено (осознанно)

* Точка входа и жизненный цикл `IHeadMountedDisplayModule::PreInit` по времени относительно
  `FEngineLoop::PreInitHMDDevice` — проверяется по `LaunchEngineLoop.cpp`; в этой сверке
  участвовал только порядок загрузки модуля `PostConfigInit`.
* Поведение `FRegexPattern` с кириллицей (ICU) — проверяется прогоном сценария с русским
  `expect`; в примерах намеренно оставлены ASCII-шаблоны.
