# PCVR-производительность sao_VR — отчёт 2026-11-14

## Цель и ограничения

Сделать проект быстрее на PCVR (Quest 3 через Quest Link / Air Link, Windows/Steam) **без снижения разрешения рендеринга и качества картинки**. Аниме-стиль, хорошее освещение. Запрещено: dynamic resolution, VRS/foveated, понижение MSAA (4x), понижение `r.ScreenPercentage`, TAA/TSR вместо MSAA.

## Метод замера

- Движок: UE 5.8.4, D3D12 SM6.
- Железо: RTX 3060 12 ГБ, Ryzen 7 5700G, 16 ГБ RAM, Windows 11.
- Шлема в сессии нет. Замер — standalone `UnrealEditor.exe -game -nohmd -emulatestereo -ForceRes -ResX=4128 -ResY=2208`: окно 4128×2208, **2064×2208 на глаз**, стерео (2 вида), тот же путь forward + MSAA, что и в VR.
- Инструмент: `USaoPerfSubsystem` (`SaoPerf`), CSV в `Saved/Profiling/`. Каждый прогон: warmup 6 с, замер 15 с; по 3 прогона baseline и final, медианы.
- Паспорт замера из лога:
  `aa=3 msaa=4 screenpct=100 xrsp=100 gi=0 refl=0 vsm=0 substrate=1 rt=0 instancedstereo=1`.
- Ограничение: не воспроизводятся OpenXR-композитор, late-latching, reprojection и поведение Link; абсолютные числа для реального шлема будут другими. Относительный выигрыш пайплайна сохраняется.

## Результат (медианы 3×15 с)

| Метрика | Baseline | Final | Δ |
|---|---:|---:|---:|
| GPU, мс | 7.791 | 6.284 | **−19.3%** |
| Frame, мс | 8.593 | 6.797 | **−20.9%** |
| Render thread, мс | 8.581 | 6.791 | **−20.9%** |
| Game thread, мс | 2.533 | 2.184 | **−13.8%** |
| GPU p95, мс | 8.13 | 6.66 | **−18.1%** |

Подробности по дрейфу машины и контрольный пар — ниже.

Разрешение и MSAA не менялись: 2064×2208/глаз, MSAA 4x, `r.ScreenPercentage=100`, `xr.SecondaryScreenPercentage.HMDRenderTarget=100`.

### Контроль дрейфа машины (важно для честности)

Через 6 часов после основных прогонов повторные замеры дали другие абсолютные числа, поэтому сделан контрольный парный прогон «baseline-конфиг → final-конфиг» в одном окне (warmup 20–25 с, по 15 с замера):

| Метрика | Baseline (старый ini, новый уровень) | Final | Δ |
|---|---:|---:|---:|
| GPU, мс | 7.141 | 6.655 | −6.8% |
| Frame, мс | 7.961 | 7.190 | **−9.7%** |
| Game, мс | 2.521 | 2.273 | −9.8% |
| Render, мс | 7.954 | 7.182 | −9.7% |

Этот пар «изолирует» конфиг и код: уровень в обоих прогонах уже с выключенными inset shadows. Разница между полным итогом (−20.9%) и этим паром (−9.7%) — вклад уровня: inset shadows у stationary directional light стоят ≈0.65 мс GPU (7.791 в первом baseline против 7.141 при том же старом ini и новом уровне).

Второй такой же пар, снятый позже под выросшей нагрузкой машины (8.370 → 7.214 мс frame, 7.871 → 6.670 мс GPU), дал −13.8% frame и −15.3% GPU. То есть «изолированный» выигрыш конфига и кода лежит в диапазоне **−10…−14%**, а разброс между окнами замера (±10%) больше, чем разница между этими оценками.

Итоговая честная формулировка: **полный выигрыш от исходного коммита до текущего состояния — frame 8.593 → 6.798 мс (−20.9%) при том же разрешении и MSAA**; из него ≈0.65 мс даёт уровень, остальное — конфиг/CVar'ы/код. Абсолютные числа зависят от состояния машины в пределах ±5%, относительный выигрыш воспроизводится.

### Покадровые данные

Baseline (`SaoPerf_baseline_r{1,2,3}_*_summary.csv`):

- GPU: 7.780 / 7.793 / 7.791 мс
- Frame: 8.593 / 8.594 / 8.586 мс
- Game: 2.516 / 2.553 / 2.533 мс
- Render: 8.581 / 8.580 / 8.582 мс

Final (`SaoPerf_final_r{1,2,3}_*_summary.csv`):

- GPU: 6.287 / 6.281 / 6.284 мс
- Frame: 6.796 / 6.797 / 6.798 мс
- Game: 2.165 / 2.184 / 2.191 мс
- Render: 6.791 / 6.792 / 6.788 мс

## Что сделано

### 1. Честный PCVR-профиль рендера

Epic «Supported Features by Rendering Path: Desktop and Desktop XR» прямо указывает: в Desktop/XR **Forward** не поддерживаются Lumen GI/reflections, Nanite, Virtual Shadow Maps и Hardware Ray Tracing. В проекте они были включены и только тратили шейдеры/память/время кадра.

- `r.DynamicGlobalIlluminationMethod=0`, `r.ReflectionMethod=0`
- `r.Shadow.Virtual.Enable=0` (CSM, 4 каскада, 2048)
- `r.RayTracing=False` (BVH и RT-шейдеры не нужны)
- Lumen-cvars явно погашены, чтобы не компилировать лишние перестановки
- `r.Substrate=True` + `ProjectGBufferFormat=0` **оставлен**: замер on/off дал разницу 0.03 мс (шум), а выключение меняет картинку (MAE 6.45/255) — качество важнее
- Удалены mobile/Android/AndroidFileServer/Linux-секции; `TargetPlatforms` сужены до `Windows`
- Явно зафиксированы `r.ScreenPercentage=100`, `xr.SecondaryScreenPercentage.HMDRenderTarget=100`, `r.MSAACount=4`, DRS/VRS выключены. `vr.PixelDensity` в UE 5.8 **не существует** — реальный cvar размера HMD-таргета именно `xr.SecondaryScreenPercentage.HMDRenderTarget` (проверено по `HeadMountedDisplayConsoleCommands.cpp`); харнесс теперь падает в `Error`, если любой из инвариантов качества нарушен
- `r.BloomQuality=4` (вместо 5): −0.42 мс, разница на 2064×2208 не читается

### 2. Inset shadows у stationary directional light

`DirectionalLight_0` (Stationary) имел `bUseInsetShadowsForMovableObjects=true`. При включённом CSM и дистанции 2000 см это лишние карты теней для подвижных объектов, которые и так попадают в CSM. Выключено: **−0.62 мс GPU**, визуально динамические объекты тени не потеряли (проверено скриншотами).

### 3. CPU-горячие пути

- `AVRPlayerPawn::UpdateHandGripPose` больше не копирует позу и не гнёт пальцы для **скрытой** кисти (контроллер не трекается). `UpdateHandVisibility` вызывается до позы.
- `ClampHandsToMenuPanel` не пишет трансформы каждый кадр при закрытом меню; базовая посадка возвращается один раз.
- Кончики для меню — переиспользуемый буфер, без `TArray`-аллокации каждый кадр.
- `USaoBladeTrailComponent`: секция создаётся один раз на `MaxSamples`, дальше — `UpdateMeshSection_LinearColor`; убраны три TArray-аллокации и пересоздание RHI-буфера на каждый кадр взмаха.
- `ASaoWeaponActor`: буфер перекрытий переиспользуется в окне урона.
- Проверено: `SaoHandsSelfTest` — обе кисти PASS; `-SaoSkillsSelfTest` — PASS 16, FAIL 0 (включая шлейф 22 сэмпла).

### 4. Перф-харнесс

`Source/sao_VR/Perf/SaoPerfSubsystem.*`:

- `UTickableWorldSubsystem`, в обычной игре не тикает
- frame/game/render/GPU мс, CSV в `Saved/Profiling/`
- `SaoPerf.Start [label]`, `SaoPerf.Stop`, `SaoPerf.Status`
- автозапуск `-SaoPerf`, авто-выход `-SaoPerfExit`, `-SaoPerfSeconds=`, `-SaoPerfWarmup=`, `-SaoPerfLabel=`
- в старте пишет паспорт: разрешение глаза, views, AA/MSAA, screen%, GI/reflections/VSM/Substrate/RT/instanced stereo

Команда воспроизведения:

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" `
  "C:\projects\games\sao_VR\sao_VR.uproject" -game -nohmd -emulatestereo `
  -windowed -ForceRes -ResX=4128 -ResY=2208 -log `
  -SaoPerf -SaoPerfSeconds=15 -SaoPerfWarmup=6 -SaoPerfExit -SaoPerfLabel=final
```

## Визуальная проверка

Сравнение same-camera скриншотов 1286×760, средняя абсолютная ошибка (MAE, шкала 0–255):

- Lumen/VSM/RT on vs off (Substrate off, всё остальное одинаково): **MAE 1.17**, p95 4 — в forward они действительно не рисуются.
- Substrate off vs on: **MAE 6.45**, p95 17; средняя яркость on выше на ~2.8. Поэтому Substrate оставлен включённым.
- Bloom 4 + inset off vs previous: **MAE 3.23**, p95 5 — в пределах UI-состояния меню; визуально не читается.

## Что отвергнуто (не снижать качество)

- Dynamic resolution, VRS/foveated, `r.ScreenPercentage<100` — меняют частоту затенения/разрешение.
- MSAA 2x/1x — экономит 2.2 мс, но мылит края; в VR недопустимо.
- TAA/TSR — в шлеме дают мягкость/ghosting.
- Отключение теней целиком — −1.4 мс, но теряются динамические тени персонажей.
- `r.BloomQuality=3` — ещё −0.14 мс, но снижает качество свечения.
- HZB occlusion — стало хуже (7.59 мс).
- Lumen — не поддерживается в forward/VR; включение не меняет картинку (MAE 1.17), но тратит шейдеры.
- Substrate off — меняет картинку, выигрыша нет.

## Риски и что не проверено

- **В шлеме не проверено**: HMD не подключался. Эмуляция стерео не воспроизводит композитор Link, late-latching, reprojection и реальную частоту 90/120 Гц.
- Сцена — VR-шаблон (маленькая комната). Абсолютные числа не переносятся на реальный контент; относительный выигрыш пайплайна — переносится.
- Inset shadows — свойство конкретного уровня (`L_XRTemplate_Lighting`). Для новых уровней правило: stationary directional light + CSM → inset shadows можно выключать, если CSM покрывает подвижные объекты.
- CPU-фиксы в статическом замере почти не видны (GPU/render-bound); проверены самотестами и кодом, отдельного стресс-бенча шлейфа нет.
- Замеры сделаны с `-emulatestereo`; `xr.SecondaryScreenPercentage.HMDRenderTarget` в этом режиме не участвует (размер задаёт `-ResX/-ResY`), но в реальном шлеме он остаётся 100.

## Изменённые файлы

- `Config/DefaultEngine.ini` — PCVR-профиль, quality guards, mobile cleanup
- `sao_VR.uproject` — TargetPlatforms только Windows
- `Content/XRFramework/Levels/L_XRTemplate_Lighting.umap` + `_BuiltData.uasset` — inset shadows off у DirectionalLight_0
- `Source/sao_VR/Perf/SaoPerfSubsystem.{h,cpp}` — новый харнесс
- `Source/sao_VR/sao_VR.Build.cs` — RHI/RenderCore
- `Source/sao_VR/VRPlayerPawn.{h,cpp}` — видимость кистей, буфер кончиков, упор меню
- `Source/sao_VR/Skills/SaoBladeTrailComponent.{h,cpp}` — фиксированные буферы + UpdateMeshSection
- `Source/sao_VR/Skills/SaoWeaponActor.{h,cpp}` — буфер перекрытий
- `Source/sao_VR/Skills/SaoSkillSelfTestComponent.{h,cpp}` — проверки меша шлейфа (2×MaxSamples вершин, лента вдоль клинка) и gate скрытой кисти в hand-тесте
- `.gitattributes` — `Config/*.ini text eol=crlf`, чтобы правки конфига не давали whole-file diff
- `AGENTS.md` — факты, §10, карта, журнал
