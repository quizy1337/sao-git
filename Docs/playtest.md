# Playtest Rig — полное управление игроком из скрипта

Пишешь Python-скрипт — он играет за тебя: двигает голову и кисти, жмёт грип,
триггер, стики, клавиатуру, читает мир и проверяет результат. Игра при этом
полноценная: `UnrealEditor.exe -game`, виртуальный шлем, реальный `PlayerInput`.
Игра не знает, что шлема нет.

Аналог в Unity CLI — `unity command script.eval`, только здесь скрипт исполняется
внутри запущенной игры и управляет персонажем покадрово.

## Запуск

```powershell
cd C:\projects\games\sao_VR\Tools\playtest

.\run_script.ps1 -Script examples\menu_swipe.py
.\run_script.ps1 -Script examples\walk_forward.py -Map /Game/XRFramework/Levels/L_XRTemplate
.\run_script.ps1 -Script C:\tests\combat.py -TimeoutSec 600
```

Коды выхода: **0** — все проверки прошли, **8** — есть FAIL, **6** — скрипт не дошёл
до `finish()` (таймаут/падение).

## Как писать скрипт

```python
import api

api.head(0, 0, 160)                 # голова: X вперёд, Y вправо, Z вверх (см, от пола)
api.hand("R", 30, 20, 120, pitch=-40)
api.grip("R", 1.0)                  # зажать грип
api.curve("R", (30, 20, 70), 0.3)   # провести кистью вниз за 0.3 с — свайп
api.wait_for("Menu opened", 3.0)    # дождаться события в логе игры
api.check("меню открылось", True)
api.shot("menu")
api.finish()
```

## API

### Движение
| функция | что делает |
|---|---|
| `head(x, y, z, pitch=0, yaw=0, roll=0)` | поза HMD |
| `hand(side, x, y, z, pitch, yaw, roll)` | поза кисти (`"L"`/`"R"`), мгновенно |
| `curve(side, (x, y, z), duration, pitch=None)` | плавно провести кисть по кадрам (жесты) |
| `stick(side, x=0, y=0)` | стик: `y` — вперёд/назад, `x` — вбок |
| `grip(side, value)` / `trigger(side, value)` | грип и триггер, 0..1 |
| `axis(key, value)` | любая ось по имени движка (`OculusTouch_*`, `Gamepad_*`, `MouseX`) |
| `key_down(key)` / `key_up(key)` / `key_press(key, sec)` | клавиатура |

### Мир
| функция | что делает |
|---|---|
| `player()` / `player_location()` / `player_yaw()` | пешка и её поза |
| `actors("SaoTargetDummy")` | все акторы класса |
| `prop(actor, "Health")` | свойство актора по C++-имени |
| `distance_cm(a, b)` | расстояние |
| `exec_command("SaoTarget.Status")` | любая консольная команда игры |

### Проверки и вывод
| функция | что делает |
|---|---|
| `wait(sec)` | ждать игровое время |
| `wait_for(regex, timeout)` | ждать строку в логе игры, вернуть её или `None` |
| `check(name, condition, detail)` | утверждение: PASS/FAIL в лог и в итог |
| `shot(name)` | скриншот в `Saved/Playtests/Shots/<name>.png` |
| `finish()` | итог: `[playtest] RESULT PASS|FAIL (checks=N, failed=M)` |

## Почему это работает именно так (и почему нельзя проще)

- **Скрипт идёт в отдельном потоке.** Если гонять его прямо в игровом потоке, все
  команды попадают в ОДИН кадр (проверено: кадр 423 у всех команд), и игра не
  видит ни свайпа, ни удержания грипа. Поэтому команды идут через очередь
  (`_bridge.py`) и исполняются по кадру — как ввод живого игрока.
- **Чтение мира тоже через очередь.** Движок отвечает
  `PlaytestRigLibrary: Attempted to access Unreal API from outside the main game thread`,
  если трогать API из чужого потока.
- **Запуск отложен на 3 с** после появления пешки: кисти привязываются к
  контроллерам не мгновенно.
- **Пути передаются через переменные окружения** (`PLAYTEST_SCRIPT`, `PLAYTEST_LOG`,
  `PLAYTEST_API_DIR`), а не через `-ExecCmds`: там значение обрезается по первому
  пробелу.

## Что под капотом

- `Plugins/PlaytestRig` — виртуальный шлем (`IXRTrackingSystem` + `IMotionController`)
  и инжектор ввода (`UPlayerInput::InputKey`).
- `PlaytestRigLibrary` — мост в Python: `get_game_world`, `get_player_pawn`,
  `get_player_location`, `find_actors_by_class`, `exec_command`, `get_actor_property`,
  `distance_cm`.
- `Plugins/PlaytestRig/Content/Python/init_unreal.py` + `_bridge.py` — загрузчик и
  очередь «скрипт → игровой поток».
- `Tools/playtest/api.py` — удобный API поверх всего этого.
- `Tools/playtest/run_script.ps1` — запуск и вердикт.
- `Tools/playtest/run_playtest.ps1` + `playtest.ps1` — старый путь на JSON-сценариях
  (тоже работает, но для интерактивных механик скрипты удобнее).

## Точные края видимости (а не «на глаз»)

Проверка «рука в кадре» делается проекцией на экран, а не эвристикой с углом:

```python
scr = api.hand_screen("R")        # (x, y) в 0..1 — как кадр камеры; (-1,-1) если за камерой
api.in_view_point(point, 0.08)    # внутри кадра с запасом 8%
api.camera_fov()                  # реальный горизонтальный FOV камеры
api.screen_pos(menu_loc)          # куда проецируется объект
```

`hand_frame_report("R")` заодно возвращает локацию, экранные координаты и печатает
warning с подсказкой, если рука вышла за кадр.

## Грабли (агент, читай перед первым скриптом)

Скрипт сам предупреждает об этих ошибках через `WARNING:` — но лучше не допускать:

| что написано | что увидишь | как правильно |
|---|---|---|
| `api.hand("R", -20, 0, 120)` | `WARNING: рука позади игрока` — трекер спереди, жест не виден | X вперёд: 20..45 см |
| рука на `Z=180` при голове `160` | `WARNING: рука выше головы` / экран `y<0` | держи Z в 90..165, проверяй `hand_screen` |
| `api.curve("R", point, 0.05)` | `WARNING: жест быстрее 0.15 с` | свайп: 0.25..0.45 с, ≥18 см |
| `api.curve("R", point, 1.2)` | `WARNING: жест медленнее 0.8 с` | свайп меню считается только до 0.60 с |
| проверка только `Menu opened` | меню открылось, но игрок его не видит | проверяй ещё `screen_pos(menu)` и дистанцию 30..250 см |
| `api.wait(0)` между командами | всё схлопнется в один кадр | давай хотя бы 0.1 с — ввод идёт по кадрам |

Живой эталон поз (проверено на `menu_swipe.py`): голова `(0,0,160)`, правая кисть
`(40,10,165)`, свайп вниз до `Z=110` за ~0.36 с — кисть на экране `(0.625, 0.389)`,
меню открывается на `(0.589, 0.887)` в 45 см от глаз.
## Вибрация контроллеров (хаптика)

Игра шлёт хаптику (`SaoVRMenuActor::PlayPressHaptic`, заряд скилла), а плагин её
**перехватывает**: модуль `PlaytestRigHaptics` подставляет своё input-устройство
(`IInputDevice` + `IHapticDevice`) в платформенное приложение, поэтому импульс не
уходит в пустоту без шлема:

```
PlaytestRig: haptic side=right amplitude=0.22 total=1
```

Проверка в скрипте:

```python
api.exec_command("SaoMenuTouch 1")                       # нажатие кнопки
api.check("вибрация при нажатии", api.wait_for("PlaytestRig: haptic", 2.0))
api.exec_command("Playtest.Haptics")                     # сводка: total, сторона, амплитуда
```

`Playtest.Haptics` печатает `haptics total=N last_side=... last_amplitude=...` —
по росту `total` проверяется ритм (серия импульсов заряда против одиночного).
## Ограничения

- Не проверяет то, что видит только человек в шлеме: стерео, оптику, латентность,
  хаптику, комфорт.
- Скриншоты снимаются в моно-виде (`-game`), а не в стерео.
- Один скрипт = один процесс игры (параллельно гонять нельзя).