# PlaytestRig — шпаргалка для автотестов геймплея (recon, только чтение)

**Проект:** `C:\projects\games\sao_VR`, UE 5.8.4. **Дата сверки:** 2026-11-18.
**Источники (все прочитаны в этой сессии):**
`Docs/playtest.md`, `Docs/playtestrig_api_contract.md`, `Tools/playtest/{api.py,run_script.ps1,run_playtest.ps1,playtest.ps1}`,
`Tools/playtest/examples/*.py`, `Plugins/PlaytestRig/README.md`,
`Plugins/PlaytestRig/Source/PlaytestRig/{Public,Private}/**`, `Plugins/PlaytestRig/Source/PlaytestRigHaptics/**`,
`Plugins/PlaytestRig/Content/Python/{init_unreal.py,_bridge.py,playtest_runner.py}`,
`Config/DefaultEngine.ini`, `sao_VR.uproject`, `Source/sao_VR/**` (для exec-команд и форматов лога),
реальные прогоны в `Saved/Playtests/runs/*.log`.

Ничего в проекте не менялось; этот файл — единственная запись.

---

## 1. Запуск: команда, аргументы, таймауты, коды выхода, артефакты

### 1.1 Рабочий способ (так и делаются прогоны)

```powershell
cd C:\projects\games\sao_VR\Tools\playtest
.\run_script.ps1 -Script examples\menu_swipe.py                     # дефолты: город, VR, 300 с
.\run_script.ps1 -Script C:\tests\combat.py -TimeoutSec 600
.\run_script.ps1 -Script .\my_test.py -Map /Game/XRFramework/Levels/L_XRTemplate   # лёгкая карта
.\run_script.ps1 -Script .\my_test.py -VR $false                    # flat: без виртуального шлема
```

Параметры `Tools/playtest/run_script.ps1:24-34`:

| аргумент | по умолчанию | смысл |
|---|---|---|
| `-Script` | **обязателен** | путь к `.py`; отсутствует → выход **6** |
| `-Map` | `/Game/SaoAssets/City/L_TownOfBeginnings` | карта-URL, с которой стартует игра |
| `-TimeoutSec` | `300` | сколько ждать строку `RESULT` в логе |
| `-VR` | `$true` | добавляет `-PlaytestVR` |
| `-EngineRoot` | `C:\Program Files\Epic Games\UE_5.8` | откуда берётся `Engine\Binaries\Win64\UnrealEditor.exe` |
| `-KeepAlive` | выкл. | не убивать процесс после получения `RESULT` (смотреть глазами) |

Что реально запускается (`run_script.ps1:59-66`):

```
"<EngineRoot>\Engine\Binaries\Win64\UnrealEditor.exe" <sao_VR.uproject> <Map>
   -game -windowed -unattended -nosplash -resx=1280 -resy=720
   -Playtest [-PlaytestVR]
   -abslog=<Saved\Playtests\runs\script_<имя>_<yyyyMMdd_HHmmss>.log>
```

Перед стартом ставятся переменные окружения (`run_script.ps1:55-57`) — это единственный надёжный канал передачи
путей (у `-ExecCmds` значение обрезается по первому пробелу):

```
PLAYTEST_SCRIPT   = <абсолютный путь к скрипту>
PLAYTEST_LOG      = <путь к логу прогона>
PLAYTEST_API_DIR  = C:\projects\games\sao_VR\Tools\playtest
```

### 1.2 Что происходит внутри

1. `Plugins/PlaytestRig/Content/Python/init_unreal.py` читает `PLAYTEST_SCRIPT`, ждёт **3 с** после появления
   пешки (`START_DELAY_SECONDS = 3.0`) — кисти привязываются к контроллерам не мгновенно.
2. Скрипт исполняется **в отдельном потоке** (`init_unreal.py:33-49`), а все команды и чтение мира идут через
   очередь `_bridge.py` и исполняются в игровом потоке **по кадрам** (`drain(executor, max_tasks=2)`).
   Поэтому ввод выглядит для игры как ввод живого игрока (без этого все команды схлопываются в один кадр).
3. `api.finish()` печатает `[playtest] RESULT PASS|FAIL (checks=N, failed=M)`.
4. `run_script.ps1` каждые 700 мс грепает лог на `\[playtest\] RESULT (PASS|FAIL)`; нашёл → через 800 мс
   `Stop-Process -Force` (если не `-KeepAlive`), печатает проверки и отдаёт код выхода.

### 1.3 Коды выхода (`Docs/playtest.md:21-22`, `run_script.ps1:104-112`)

| код | значение |
|---|---|
| **0** | все проверки PASS (найдена строка `RESULT PASS`) |
| **8** | есть FAIL (`RESULT FAIL`) |
| **6** | инфраструктура: нет скрипта/проекта/движка, таймаут, скрипт не дошёл до `finish()` (упал) |

Типичная причина 6 = скрипт бросил исключение → в логе `[playtest] script failed:` + traceback, строки `RESULT` нет.

### 1.4 Где что лежит

| артефакт | путь |
|---|---|
| лог прогона | `Saved/Playtests/runs/script_<scriptname>_<stamp>.log` (он же `-abslog`) |
| скриншоты | `Saved/Playtests/Shots/<name>.png` (`PlaytestRigInput.cpp:148,163`) |
| JSON-сценарии | `Saved/Playtests/<Name>.json`, автозапуск `-PlaytestScenario=<Name>` |
| JSON-отчёт сценария | `Saved/Playtests/<Name>_report_<stamp>.json` (`PlaytestRigScenario.cpp:1113`) |
| саммари последнего отчёта | `Playtest.Status` → строка `last report: <path>` (`PlaytestRig.cpp:483-486`) |

Скриншот асинхронный: `FScreenshotRequest::RequestScreenshot` (`PlaytestRigInput.cpp:163`) — файл появляется
в конце кадра, а не в момент вызова `api.shot()`.

### 1.5 Сколько ждать (замер по логам, не «на глаз»)

`Saved/Playtests/runs/script_menu_swipe_20261118_030019.log`:

```
03:00:19  старт процесса (метка в имени лога)
03:00:43.880  [playtest] script: ...menu_swipe.py     ← ~25 с до начала скрипта
03:00:46.590  PASS «жест открыл меню» (Menu opened ... 41 cm from eyes)
03:00:46.628  [playtest] RESULT PASS (checks=4, failed=0)
```

Итого: **~25 с запуск**, сам скрипт — единицы секунд. `-TimeoutSec 300` хватает; первый прогон после
пересборки/на городской карте (5.83 млн трис LOD0, шейдеры) — брать **600**.
`TimeScale` для прогона: `[PlaytestRig] TimeScale=1.0`, клампится `0.05..10` (`PlaytestRigModule.cpp:262-267`).

---

## 2. Полный список `api.*` (`Tools/playtest/api.py`)

Всего 55 `def` (50 публичных, без `_`-префикса; подсчёт по файлу `Select-String '^def '`).
Внутри `api.py` мост: `unreal.PlaytestRigLibrary` (`_lib`) + `_bridge`.

### 2.1 Ядро и отчётность

| сигнатура | что делает |
|---|---|
| `wait(seconds)` | ждать игровое время (внутри `time.sleep(0.02)` в цикле; игровой поток не блокирует) |
| `exec_command(command)` | любая консольная команда игры через мост, по кадру; возвращает ту же строку |
| `log(msg)` / `log_error(msg)` | `[playtest] <msg>` в лог игры (`LogPython`) |
| `wait_for(pattern, timeout=5.0)` | ждать **новую** строку лога по regex; вернуть строку или `None` (**это и есть проверка мира**) |
| `check(name, condition, detail="")` | утверждение: `PASS/FAIL` в лог + в итог; возвращает `bool`; при FAIL по «кадру/дистанции» печатает WARNING с подсказкой |
| `finish()` | итог `[playtest] RESULT PASS|FAIL (checks=N, failed=M)`; возвращает `"PASS"`/`"FAIL"`. **Обязателен в конце.** |

### 2.2 Позы (VR)

| сигнатура | что делает |
|---|---|
| `head(x, y, z, pitch=0.0, yaw=0.0, roll=0.0)` | поза HMD в tracking space, см, от пола |
| `hand(side, x, y, z, pitch=0.0, yaw=0.0, roll=0.0, tremor=True)` | поза кисти (`"L"`/`"R"`), мгновенно; предупреждает, если X≤0 (рука за спиной) или Z>210 |
| `curve(side, target, duration=0.3, steps=12, pitch=None)` | провести кисть по кадрам в точку `(x,y,z)`; с разгоном/торможением, боковым уводом, overshoot; ругается на `duration<0.15` и `>0.8` |
| `human(enabled=True, tremor_cm=None, latency_ms=None)` | вкл/выкл «человечность» (тремор делает сам плагин; здесь ещё и шлётся `Playtest.Human 0|1`) |
| `react()` | человеческая задержка 80–220 мс перед действием (для реализма) |

### 2.3 Ввод: стики, грип, триггер, кнопки

| сигнатура | что делает |
|---|---|
| `axis(key, value)` | держать ось любого имени: `OculusTouch_Right_Grip_Axis`, `Gamepad_LeftX`, `MouseX` |
| `grip(side, value)` | грип 0..1: шлёт **и** ось `*_Grip_Axis`, **и** цифровую `*_Grip_Click` (>0.5 → down). Без `Click` действие в игре не активируется (проверено). Возвращает имя оси |
| `trigger(side, value)` | триггер 0..1 → ось `*_Trigger_Axis` (гнёт указательный палец) |
| `stick(side, x=0.0, y=0.0)` | стик: `y` вперёд/назад, `x` вбок → `<base>_X` / `<base>_Y` (для Oculus — `OculusTouch_Left_Thumbstick_X/_Y`) |
| `trackpad(side, x=0.0, y=0.0)` | тачпад Vive/Index/WMR |
| `key_down(key)` / `key_up(key)` / `key_press(key, seconds=0.1)` | цифровая клавиша: `Playtest.Key <K> down/up`, `Playtest.Pulse <K> <s>` |
| `button_key(side, name)` | имя клавиши движка для кнопки контроллера (`"a","b","x","y","menu","stick","grip","trigger", + `*_touch`) |
| `button_down(side, name)` / `button_up(...)` / `button(side, name, seconds=0.15)` | нажать/отпустить/тапнуть кнопку контроллера |
| `dpad(side, direction)` | цифровая крестовина стика (`OculusTouch_<Hand>_Thumbstick_Up` и т.п.) |
| `profile(name=None)` | выбрать профиль шлема: `oculus` (наш PCVR), `index`, `vive`, `wmr`; возвращает текущий. `PROFILES` — словарь с именами клавиш |

### 2.4 Мир: чтение состояния

| сигнатура | что делает |
|---|---|
| `player()` | пешка локального игрока (`APawn`) |
| `player_location()` | мировая позиция пешки (см) |
| `player_yaw()` | yaw пешки, градусы |
| `actors(class_name)` | все акторы класса: `actors("SaoTargetDummy")`, `actors("SaoVRMenuActor")`, `actors("VRPlayerPawn")` (нужен `unreal.<ClassName>`) |
| `actor_location(actor)` | мировая позиция актора (через игровой поток) |
| `camera_location()` / `camera_rotation()` | поза камеры игрока |
| `camera_fov()` | горизонтальный FOV камеры |
| `distance_cm(a, b)` | расстояние между точками |
| `angle_to(actor)` / `angle_to_point(point)` | угол между взглядом и направлением, градусы (0 — по центру) |
| `in_view(actor, max_angle_deg=30.0, max_distance_cm=0.0)` | актор реально в поле зрения |
| `hand_location(side)` | мировая позиция кисти (компонент контроллера) |
| `hand_in_view(side, max_angle_deg=45.0)` | кисть в конусе взгляда |
| `hand_screen(side)` | экранная позиция кисти, 0..1 |
| `hand_frame_report(side, margin=0.08)` | `(in_frame, screen, world_loc)` — «рука в кадре» + её экранные координаты |
| `screen_pos(point)` | проекция точки на экран: `(x, y)` в 0..1 или `(-1,-1)` за камерой |
| `in_view_point(point, margin=0.0)` | точка внутри кадра с запасом |
| `prop(actor, name)` | свойство **класса актора** по C++-имени (`FProperty`), возвращает строку; нет свойства → `"n/a"`, неподдерживаемый тип → `"unsupported"`. **Компоненты не обходит!** |

### 2.5 Вывод

| сигнатура | что делает |
|---|---|
| `shot(name)` | скриншот `Playtest.Shot <name>` → `Saved/Playtests/Shots/<name>.png` (пишется в конце кадра) |

### 2.6 Мост `unreal.PlaytestRigLibrary` (UPython-доступные UFUNCTION, `PlaytestRigLibrary.h:36-133`)

`get_game_world()`, `get_player_pawn()`, `get_player_location()`, `get_player_yaw()`,
`find_actors_by_class(cls)`, `exec_command(cmd)`, `get_actor_property(actor, name)`,
`set_script_result(passed, report)`, `mark_script_running()`, `distance_cm(a, b)`,
`get_camera_location()`, `get_camera_rotation()`, `get_angle_to_actor(actor)`,
`is_actor_in_view(actor, max_angle_deg=30.0, max_distance_cm=0.0)`, `get_hand_location(bRight)`,
`is_hand_in_view(bRight, max_angle_deg=45.0)`, `get_camera_fov()`, `project_to_screen(point)`,
`is_point_in_view(point, margin=0.0)`, `get_hand_screen_position(bRight)`.

Прямые `unreal.*`-вызовы из скрипта разрешены **только** через игровой поток: используй `api.*`
(они зовут `_call`/`exec_command` → `_bridge`), иначе движок ответит
`Attempted to access Unreal API from outside the main game thread`.

---

## 3. Как получить состояние мира в скрипте

### 3.1 Прямое чтение (через мост)

```python
p  = api.player_location()              # Vector, см, мир
y  = api.player_yaw()
cam = api.camera_location()
tgt = api.actors("SaoTargetDummy")[0]
api.distance_cm(p, api.actor_location(tgt))
api.in_view(tgt, 35.0, 1500.0)
api.prop(api.player(), "bUseControllerRotationYaw")   # только свойства класса актора
```

### 3.2 Через exec-команды + `wait_for` (основной путь для чисел)

| команда | что печатает (regex для `wait_for`) |
|---|---|
| `SaoTarget.Status` | `  [1] <Name> hp=300/300 (100%) dead=no belt=100% radius=50.00cm arc=104.70cm yaw=35.0 colour=...` |
| `SaoTarget.Hit 150` | `SaoTarget: hit <Name> for 150.0 -> hp 50%, belt green` (`SaoTargetDummy.cpp:117`) |
| `SaoTarget.Spawn [dist=350] [yaw=0]` | `SaoTarget: spawned <Name> at (x, y, z)` |
| `SaoTarget.Reset` | `SaoTarget: reset N target(s)` (все мишени на полный HP) |
| `SaoTarget.SelfTest` | `[SaoTarget.SelfTest] PASS 9, FAIL 0` |
| `SaoHandsStatus` | `hand right: anim=<AnimBP> mirror=0 grasp=0.00 index=0.00 point=0.00 thumb=0.00 gripAlpha=0.00/27 joints` |
| `SaoMenuStatus` | `menu status: visible=1 closing=0`, затем `menu distance: now 45 cm, opened at 41 cm, closes at +50 cm`, `menu gesture: ...` |
| `SaoMenuOpen` / `SaoMenuTouch <i>` / `SaoMenuCloseDistance <cm>` | отладочное открытие / «тык» в кнопку / дистанция закрытия |
| `SaoHudStatus` | `HUD status: visible=1 float=1 material=... depthTestOff=1 dist=..cm lag=..deg bobAmp=..cm` |
| `SaoSkillsStatus` | `=== SAO SKILLS ===` + таблица слотов и настроек |
| `SaoHandsPose[/Left|/Right] <p> <y> <r>` | довороты кистей |
| `SaoHostility.*` | `Spawn/Clear/Hit <1..6> <dmg>/KillPerson/Status/Advance <s>/Reset/SelfTest` |
| `SaoPerf.Start|Stop|Status` | замер кадров (не для геймплей-тестов) |
| `Playtest.Status` | многострочно: `PlaytestRig: enabled, XR=on`, `head:`, `hand L/R:`, `axes:`/`keys:`, `scenario:` (см. `PlaytestRig.cpp:445-489`) |
| `Playtest.Haptics` | `PlaytestRig: haptics total=1 last_side=right last_amplitude=0.22` |

### 3.3 Скорость оружия, слоты, попадания — только логом

| событие | строка лога | источник |
|---|---|---|
| попадание клинка (и скорость кончика) | `Blade hit <Actor>: 42.0 damage (tip speed 780 cm/s, hitbox half width 6.0)` | `Skills/SaoWeaponActor.cpp:710` |
| вход/выход оружия в слот | `Slot event Entered (slot 'Overhead', magnitude 312.4): 1 ability reaction(s)` | `Skills/SaoMotionSlotComponent.cpp:237` |
| заряд скилла | `Заряд начат: 1.50 с до готовности`, `Скилл заряжен: готов к взмаху (порог выхода 600 см/с)` | `SaoSkillChargeAbility.cpp:76,134` |
| быстрый взмах / отмена | `Быстрый взмах 812 см/с — активация выпада` / `Выход из слота 240 см/с (RightHip) — отмена заряда` | `SaoSkillChargeAbility.cpp:180,184` |
| рывок | `Рывок: 300 см за 0.180 с ...` | `SaoAbilityTask_RootMotionDash.cpp:63` |
| открытие меню | `Menu opened (hand swipe (right index finger)) at (7507 7959 153), 41 cm from eyes` | `LogSaoMenu` |
| вибрация | `PlaytestRig: haptic side=right amplitude=0.22 total=1` | `PlaytestRig.cpp:300` |

Важно: **HP игрока** готовой строкой не печатается. `api.prop(player,"Health")` вернёт `n/a`, так как
`GetActorProperty` ищет `FProperty` только в классе актора, а HP живёт в `UHealthComponent`
(`PlaytestRigLibrary.cpp:106`). Для тестов урона по игроку нужен либо новый exec-статус, либо проверка
косвенно (HUD/лог компонента здоровья).

### 3.4 Ловушка чтения лога

`wait_for` читает лог **только с прошлой позиции** (`api.py:78-104`): строку, напечатанную **до** вызова,
он не найдёт. Правильный порядок: `exec_command(...)` → `wait_for(...)`. И `wait_for` без `PLAYTEST_LOG`
(т.е. без `-abslog`, как в `run_script.ps1:66`) всегда возвращает `None`.

---

## 4. VR-режим `-PlaytestVR`

- Включается флагом `-PlaytestVR` **или** `[PlaytestRig] XR=True` (`PlaytestRigModule.cpp:252-257`);
  в нашем `Config/DefaultEngine.ini:188-191` стоит `XR=False`, поэтому `run_script.ps1` передаёт флаг (по умолчанию `-VR $true`).
- Приоритет выбора HMD: `[HMDPluginPriority] PlaytestRig=1000` (`DefaultEngine.ini:196-197`) — выше `OpenXRHMD=20`,
  поэтому движок поднимает **наш** `IXRTrackingSystem`, а не OpenXR.
- Что подменяется (XR-слой `Private/XR/PlaytestRigXR.cpp`):
  - `GetSystemName()` → `PlaytestXR`, `GetXRSystemFlags() = IsHeadMounted`, `DoesSupportPositionalTracking() = true`;
  - `GetCurrentPose()` → поза головы **прямо из state** (`SetHead`), плюс тремор головы (`HeadTremorCm`);
  - tracking origin всегда `LocalFloor` — позы заданы от пола, `SetTrackingOrigin` игнорируется (локальный пол);
  - `IsHMDConnected()` → **true** (пешка идёт обычной VR-веткой: камера `bLockToHmd`, руки из motion-контроллеров,
    рост от шлема — без веток «для тестов»);
  - контроллеры — через `IMotionController` с MotionSource `Left`/`Right` (`IMotionController::LeftHandSourceId` /
    `RightHandSourceId`), ровно те имена, что ставит пешка (`SetTrackingMotionSource("Left"/"Right")`);
  - контроллеры живут в `IMotionController`, а не в трекинг-системе: `EnumerateTrackedDevices` отдаёт **только шлем**.
- Доступные позы: **три** — HMD (`api.head`), левая и правая кисть (`api.hand`/`api.curve`), в см tracking space
  (X вперёд, Y вправо, Z вверх, начало — пол). Поза «живого игрока»: голова `(0,0,160)`, кисти `(±18..40, ±10..28, 110..165)`.
  Пальцы позами не задаются — они гнутся в игре от `grip`/`trigger` (ось + click).
- Хаптика: модуль `PlaytestRigHaptics` (`IInputDevice` + `IHapticDevice`) перехватывает вибрацию, поэтому импульс
  не уходит в пустоту и **виден в логе** как `PlaytestRig: haptic side=... amplitude=... total=N`.
- «Человечность» (тремор 8–12 Гц, дрейф) применяется в XR-слое ко всем сценариям; отключается `-PlaytestNoTremor`
  или `Playtest.Human 0` (`PlaytestRigModule.cpp:269-281`).
- `Playtest.Status` показывает режим: `PlaytestRig: enabled, XR=on, t=...` (`PlaytestRig.cpp:450-453`).
- **Нельзя добавлять `-nohmd`** — он снимает все HMD-модули, включая наш шлем (`README.md:43`).

---

## 5. Ограничения и грабли (из кода/доков/прогонов)

1. **Один прогон за раз.** `Docs/playtest.md:155`: один скрипт = один процесс игры; параллельно гонять нельзя.
   `run_script.ps1` убивает только **свой** процесс (`Stop-Process -Id $proc.Id`), чужие не трогает; два
   одновременных прогона дерутся за один и тот же `Saved/Playtests` и за шейдерный кэш.
2. **`-abslog` обязателен.** Без него `PLAYTEST_LOG` указывает в никуда: `wait_for` всегда `None`, `RESULT` не
   находится, прогон кончается кодом **6** по таймауту. `run_script.ps1` ставит его сам — не убирать.
3. **`-game` у `UnrealEditor.exe` работает на редакторных модулях** (`UnrealEditor-sao_VR.dll`). Правки,
   собранные только game-таргетом, в прогоне не видны — нужна сборка `sao_VREditor` (см. AGENTS §7.4).
4. **Скрипт в отдельном потоке.** Любой прямой `unreal.*` вызов вне `api.*`/`_call` → ошибка
   `Attempted to access Unreal API from outside the main game thread`. Все команды идут по кадрам:
   `api.wait(0)` между командами склеивает их в один кадр — давай минимум `0.1` с (`Docs/playtest.md:124`).
5. **Старт скрипта отложен на 3 с** после появления пешки; до этого момента кисти уже привязаны, но позы лучше
   ставить после `api.wait(1.0)`.
6. **Скриншот асинхронен** (`FScreenshotRequest`) — файл появляется в конце кадра; проверять существование
   файла лучше после `api.wait(...)`, а не сразу.
7. **Жест меню**: свайп ≥18 см, не дольше 0.60 с, `Grip > 0.6`, `Trigger < 0.25`; меню живёт на 35–250 см от
   глаз и закрывается, когда игрок отошёл на 0.5 м. Слишком быстрый (`<0.15 с`) и слишком медленный (`>0.8 с`)
   жест скрипт сам помечает WARNING'ом.
8. **Край кадра, а не «на глаз»**: рука/меню проверяются `hand_frame_report`, `screen_pos`, `in_view_point`.
   Рука с `X<=0` (за спиной) и выше головы в VR нереалистична — жест не увидят.
9. **`api.prop` не видит компоненты** (только `FProperty` класса актора): HP мишени, тремор, слоты читать
   строкой из `SaoTarget.Status`/логов, а не свойством.
10. **`api.actors("X")` требует экспонированного класса** (`unreal.X`): ошибка `нет класса unreal.X` = класса нет
    в Python-обвязке (или имя другое).
11. **`finish()` обязателен.** Без него нет `RESULT` → код 6 (даже если все проверки прошли).
12. **Первый запуск долгий** (~25 с до скрипта; на городской карте с шейдерами — дольше). Дефолт 300 с;
    для тяжёлых прогонов `-TimeoutSec 600`. Лёгкая карта для итераций: `/Game/XRFramework/Levels/L_XRTemplate`.
13. **Нет `-nohmd`** (см. §4). И не путать с `VR=False`: тогда игра идёт flat-ветвью, VR-позы бесполезны.
14. **Экран фиксирован** `-windowed -resx=1280 -resy=720`: экранные координаты (0..1) от этого зависят при
    скриншотах, но не при проверках `screen_pos`.
15. **`-unattended`** глушит диалоги/краш-репортер; при жёстком падении процесса `run_script.ps1` просто
    выходит по `$proc.HasExited` с кодом 6 — смотреть лог, а не ждать «PASS».

---

## 6. Шаблон сценария-теста (3 проверки + скриншот)

Кладётся в `Tools/playtest/sao_smoke.py` (или любой путь), запускается
`.\run_script.ps1 -Script sao_smoke.py`. Всё, что ниже, проверено по сигнатурам `api.py`.

```python
# Smoke-тест геймплея: меню свайпом, видимость меню, урон по мишени.
import re
import api

log = api.log

# --- 0. Позы «живого игрока» -------------------------------------------------
api.head(0, 0, 160, 0, 0, 0)
api.hand("L", 28, -18, 115, pitch=-35)
api.hand("R", 40, 10, 165, pitch=-20)
api.wait(1.0)

in_frame, scr, loc = api.hand_frame_report("R")
log("правая кисть: мир (%.0f, %.0f, %.0f), экран (%.3f, %.3f)" % (loc.x, loc.y, loc.z, scr.x, scr.y))

# --- 1. Проверка: свайп открывает меню --------------------------------------
api.grip("R", 1.0)
api.wait(0.4)
api.curve("R", (40, 10, 110), duration=0.36, pitch=-40)   # 55 см за 0.36 с — валидный свайп
opened = api.wait_for(r"Menu opened", timeout=3.0)
api.check("меню открылось свайпом", opened is not None, opened or "")
api.grip("R", 0.0)
api.wait(0.3)

# --- 2. Проверка: меню видимо и на рабочей дистанции ------------------------
api.exec_command("SaoMenuStatus")
vis = api.wait_for(r"menu status: visible=1", timeout=2.0)
api.check("меню видимо", vis is not None, vis or "")
dist = api.wait_for(r"menu distance: now (\d+) cm", timeout=2.0)
api.check("меню на дистанции 30..250 см",
         dist is not None and 30 <= int(re.search(r"now (\d+)", dist).group(1)) <= 250,
         dist or "")

# --- 3. Проверка: урон по мишени --------------------------------------------
api.exec_command("SaoTarget.Status")
api.wait_for(r"hp=\d+/\d+", timeout=2.0)
api.exec_command("SaoTarget.Hit 150")
hit = api.wait_for(r"SaoTarget: hit .* -> hp (\d+)%", timeout=3.0)
hp = int(re.search(r"hp (\d+)%", hit).group(1)) if hit else 100
api.check("урон 150 снял HP мишени", hit is not None and hp < 100, hit or "нет строки урона")

# --- 4. Скриншот и итог -----------------------------------------------------
api.shot("sao_smoke")      # Saved/Playtests/Shots/sao_smoke.png
api.wait(0.5)              # скриншот пишется в конце кадра
api.finish()               # [playtest] RESULT PASS|FAIL
```

Ожидаемый вывод при успехе (формат реального лога):

```
LogPython: [playtest] PASS  меню открылось свайпом — [....]LogSaoMenu: Menu opened (hand swipe (right index finger)) at (7507 7959 153), 41 cm from eyes
LogPython: [playtest] PASS  меню видимо — [....]LogSaoVR: menu status: visible=1 closing=0
LogPython: [playtest] PASS  урон 150 снял HP мишени — [....]SaoTarget: hit SaoTargetDummy_1 for 150.0 -> hp 50%, belt green
LogPython: [playtest] RESULT PASS (checks=3, failed=0)
```

Коды: **0** — всё зелёное; **8** — есть FAIL (смотреть `FAIL  <имя>` в логе); **6** — не дошло до `finish()`
(исключение/таймаут), traceback в `[playtest] script failed`.

---

## 7. Мини-чеклист перед первым прогоном

- [ ] `Plugins/PlaytestRig` на месте, `PlaytestRig.uplugin` c `EnabledByDefault: true` (в `.uproject` плагин не прописан — грузится из `Plugins/`, `LoadingPhase: PostConfigInit`).
- [ ] `Config/DefaultEngine.ini`: `[PlaytestRig] Enabled=True`, `[HMDPluginPriority] PlaytestRig=1000`.
- [ ] Собран **editor**-таргет (`sao_VREditor`), а не только game.
- [ ] Никто другой не гоняет UE/UBT в этом дереве.
- [ ] Скрипт заканчивается `api.finish()`, все ожидания через `api.wait_for` после `exec_command`.
- [ ] Прогон: `.\run_script.ps1 -Script <файл>`; смотреть код выхода и `Saved/Playtests/runs/script_*.log`.