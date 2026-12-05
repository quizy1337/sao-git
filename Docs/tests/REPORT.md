# Playtest-отчёт: харнесс (task-9) и полный прогон

**Дата:** 2026-11-19. **Проект:** `C:\projects\games\sao_VR`, UE 5.8.4, PCVR.
**Владелец набора:** агент `tests` (task-9). **Правило:** `Source/**`, `Config/**`,
`Plugins/**` не трогались; игра запускалась по одному процессу, только по сигналу lead.

## 1. Что починено в харнессе

| # | Проблема | Причина (проверено в игре/коде) | Исправление |
|---|---|---|---|
| 1 | `_rig.fingertip_world` всегда возвращал `None`, из-за чего свайп/нажатие/панель не проверялись по реальному пальцу | В 5.8 `EBoneSpaces` — namespace-энум (`SkinnedMeshComponent.h:135`), Python отдаёт его значения как `unreal.BoneSpaces.WORLD_SPACE`; `WORLD`/`WorldSpace` не существуют, `int`/`str` не нативизируются (`TypeError: Cannot nativize 'int' as 'BoneSpace'`). Диагностика в игре: `dir(BoneSpaces) = ['COMPONENT_SPACE','WORLD_SPACE',...]` | `_rig.bone_world_space()` берёт `WORLD_SPACE`; `_rig.fingertip_world` ищет `LeftHandMesh`/`RightHandMesh`, читает кость `index_03_l/_r` через `get_bone_location_by_name` в игровом потоке. Проверено: кончик читается, лежит в 10.5 см от контроллера и движется вместе с кистью (сдвиг кисти на 10 см → сдвиг кончика на 10.2 см) |
| 2 | `trail_glow`: `SaoTrail.Extent`/`Status` снимались после взмаха и попадали в пустой шлейф | Шлейф живёт `TrailLifeTime=0.09 с`; после остановки руки сэмплы уже удалены | Взмах — явные шаги по кадру (25 см/кадр ≈ 1500 см/с), а `SaoTrail.Status`/`Extent` уходят **в середине взмаха**; строки собираются пачкой через `_rig.read_lines` и проверяются: `samples>0`, `emitting=1`, `speed>=1000`, `nearestCm >= 2/3 длины клинка`, `farthestCm ≈ клинок` |
| 3 | `damage_smoke`/`damage_model`: гонки `wait_for` и HP «не той» мишени | `wait_for` читает целый кусок лога и отдаёт первую подошедшую строку; `SaoTarget.Status` печатает несколько мишеней, а `SaoTarget.Hit` бьёт первую | Добавлен `_rig.read_lines` (читает весь кусок) и `_rig.read_blade_hits(target)` — имя цели берётся из `BLADE HIT <name>`, HP читается по этому же имени, дельта сверяется с **суммой applied** всех ударов по цели (допуск 1 HP) |
| 4 | `hpbar.py` отсутствовал | HP-пояс — геометрия + материал; отдельных exec-команд нет | Новый сценарий: радиус 50 см, дуга 1/3 (104.72 см), высота 10 см, bias 15° (ini), фактический yaw = `ComputeBeltYawDegrees(пояс, глаза, bias)`, yaw ≠ «строго справа», оба конца дуги проецируются в кадр, ширина дуги на экране > 2%, центр дуги левее «строго справа»; заливка = HP%, цвет по порогам 50/20% |
| 5 | Игра не запускалась ни разу на новом коде | Запрет lead, потом очередь sky | См. раздел 3 (прогон) |

## 2. Контракт лог-строк (проверено по Source)

- `[SaoCombat.Equip] hand=Left|Right grabbed=1`
- `[SaoCombat.TestHit] requested=<v>/<cov>/<h> speed=… coverage=… zone=… zoneMul=… final=… | base … x speed … x coverage … x zone … = …`
- `BLADE HIT <target>: base … x speed … (… m/s) x coverage … (… cm) x zone Legs|Body|Head … = … (applied …)`
- `[SaoTrail.Status] samples=… speed=… threshold=1000 lengthFraction=0.333… emitting=… vertices=… bladeLength=…`
- `[SaoTrail.Extent] blade=… nearestCm=… farthestCm=… expectedNearest=… fraction=…`
- `[SaoCombat.Glow] ignition=… color=(r g b) hand=… mesh=…`; `[SaoCombat.GlowSet] mode=yellow|blue|off ignition=… color=(r g b)`
- `[SaoLod.Status] r.StaticMeshLODDistanceScale=… baselineDistanceM=20.0 expectedDistanceM=…`
- `[SaoBoar.Spawn] → SaoBoar: spawned <name> at (x y z)`; `[SaoBoar.Status] <name> hp=a/b state=N loc=(x y z)`; `[SaoBoar.Dead] <name> hp … -> …`
- `Крестовый удар взведён: …`, `Крест (режим N): '<target>' … xN = …, снято …`, `КРЕСТОВЫЙ УДАР (режим N): пробито … волна … см`
- `menu status: visible=… closing=…`, `menu gesture: pose=… source=… | L vis=… bone=… tip=ok|none …`
- `swipe down: <hand> N cm in M ms (grip pose held), start=(x y z)`
- `Finger press on button N (left|right hand)`, `PlaytestRig: haptic side=left|right amplitude=…`
- `menu: swipe ignored — sword is held in the right hand`
- `SAOPERF start/status/RESULT … draw_p95=… prim_p95=…`

## 3. Прогон

### 3.1 Диагностика меню (`_diag_menu_input.py`, 19.11 02:52, L_XRTemplate)

```
SaoMenuGestureDebug 1 -> SaoMenuGestureDebug: pose=grip ; menu gesture: pose=grip ... L vis=1 tip=ok
swipe down: right 20.6 cm in 146 ms (grip pose held), start=(306.6 -7.1 170.8)
Menu opened (hand swipe (right index finger)) at (307 -7 171), 44 cm from eyes
swipe down: left 21.8 cm in 89 ms  -> Menu opened (hand swipe (left index finger))
SaoHandsStatus: hand left: ... gripAlpha=1.00/9 joints
```

**Вывод:** свайп и открытие меню работают обеими руками, когда поза жеста взведена
хуком `SaoMenuGestureDebug 1`. Грип-ось до рига доходит (`gripAlpha=1.00` у кисти),
но `IA_MenuGrip` её не получает — расход ввода съедает action кисти (обе мапы на
`OculusTouch_*_Grip_Axis`; у `UInputAction` по умолчанию `bConsumeInput=true`).
Это ограничение тестового рига, не игры; в отчёте фиксируется как есть.

### 3.2 `menu_bugs.py` — **PASS 27/27** (после правки проверки «направление свайпа»)

Прогон 19.11 06:23 (город), лог `Saved/Playtests/runs/script_menu_bugs_20261119_062351.log`:
`RESULT PASS (checks=27, failed=0)`. До этого прогон 04:18 дал 25/26 — единственный
FAIL был ожиданием теста (жёсткие «< 10 см» вместо зажима дистанции 55..140 см).

| Проверка | Результат | Доказательство из лога (прогон 06:23) |
|---|---|---|
| левая кисть в кадре перед свайпом | PASS | экран (0.31, 0.27) |
| кончик пальца левой кисти читается | PASS | кость `index_03_l` на `LeftHandMesh` |
| поза жеста через `SaoMenuGestureDebug 1` | PASS | `pose=grip` |
| меню открылось свайпом ЛЕВОЙ руки | PASS | `swipe down: left 22.2 cm in 129 ms` → `Menu opened (hand swipe (left index finger)) at (7486 7947 155), 55 cm from eyes` |
| свайп распознан по реальному кончику (≥18 см) | PASS | 22.2 см / 129 мс |
| жест активен (pose=grip) | PASS | `pose=grip` (хук, см. 3.0) |
| меню встало по направлению свайпа | PASS | **угол 0.0°**, дистанция 55 см = `MinSwipeOpenDistanceCm` (старт свайпа был в 36 см — зажим законный) |
| палец нажал кнопку меню | PASS | `Finger press on button 3 (left hand)` |
| вибрация нажатия в ЛЕВУЮ руку | PASS | `haptic side=left` 5 импульсов 0.40 → 0.05 |
| меч в ЛЕВОЙ руке | PASS | `[SaoCombat.Equip] hand=Left grabbed=1` |
| свайп левой с мечом распознан | PASS | `swipe down: left 22.2 cm in 101 ms` |
| свайп с мечом отклонён guard-ом | PASS | `menu: swipe ignored — sword is held in the left hand` (дважды) |
| меню НЕ открылось с мечом в свайпающей руке | PASS | `Menu opened` нет, `visible=0` |
| панель: кончик не проходит | PASS | кончик **1.50 см** от плоскости при просьбе войти на 12 см |
| кнопка нажимается при поднятой стене | PASS | `SaoMenuTouch 1` → `Finger press on button 1` |
| хаптика заряда только в левую (меч слева) | PASS | `left=108 right=0` |
| заряд дошёл до готовности | PASS | `Скилл заряжен` (читается вместе с хаптикой) |

**Урок для харнесса (уже в коде):** `api.wait_for` вычитывает целый кадр лога и
отдаёт только первую подошедшую строку, поэтому события одного кадра (нажатие +
хаптика, свайп + отказ + открытие, заряды хаптики + `Скилл заряжен`) читаются
одним окном `_rig.read_lines`; `SaoMenuStatus`/`force_gesture_pose` нельзя вызывать
между событием и его чтением.

### 3.3 Итог прогона: 8 из 9 сценариев PASS, perf — красный по бюджета

Первый прогон 05:37–05:49, повторные — после правок (06:12–06:25), те же файлы:

| Сценарий | Сейчас | Проверок | Что показывает |
|---|---|---|---|
| `damage_smoke.py` | **PASS** | 24/24 | формула TestHit (4 кейса) + реальный взмах: HP упало ровно на сумму `applied` |
| `damage_model.py` | **PASS** | 40/40 | 7 кейсов модели; в реальном взмахе берётся сильнейший удар (47.8 м/с, 22 см) |
| `trail_glow.py` | **PASS** | 18/18 | `samples=4 speed=4155 emitting=1` во время взмаха; `nearestCm=67.5` при клинке 101.2 (2/3); `farthestCm=124.7`; жёлтый/синий/гашение |
| `skills_lunge.py` | **PASS** | 14/14 | заряд 1.5 с → выпад 1000 см за 0.208 с (≈4800 см/с), 14 проверок слота/событий |
| `cross_strike.py` | **PASS** | 15/15 | 2 удара на цель (`x2`), волна 500 см достала вторую мишень, режим 2, синее свечение |
| `hpbar.py` | **PASS** | 16/16 | радиус 50 см, дуга 1/3 (104.72 см), высота 10 см, bias 15°, yaw = `ComputeBeltYawDegrees`, оба конца в кадре, заливка/цвет по HP |
| `boar.py` | **PASS** | 23/23 | спавн, FSM Chase/Attack, зоны Legs/Body/Head, смерть+осколки, респавн |
| `menu_bugs.py` | **PASS** | 27/27 | 4 бага меню: свайп левой рукой, меч в свайпающей руке, упор панели 1.50 см, хаптика в руку с мечом |
| `perf.py` | FAIL | 9, 2 | **frame_med 5.96 мс (167 fps), p95 7.63** — кадр в бюджете; **draw calls p95 5263** (бюджет 600), **primitives p95 4.72M** (бюджет 1.5M) |

### 3.4 Открытые находки (не тесты, а поведение игры)

1. **perf: draw calls ×8.8, primitives ×3.1 от бюджета** (`Docs/recon/level.md:327`,
   `SaoPerfSubsystem.cpp`: 90 Hz, draw p95 ≤ 600, prim p95 ≤ 1.5M). Кадровое время
   при этом в норме — узкое место в батчинге/количестве объектов, а не в шейдерах.
   Замер без HMD, окно 1280×720; для агента оптимизации — цифры выше.
2. **Гашение свечения идёт ~0.2 с при `IgnitionFadeOutTime=1.0` в ini.**
   Замер по меткам лога: `ignition 1.000 -> 0.497 за 0.11 с`, полный спад ≈0.2 с
   (SaoCombat.GlowSet off → `FadeIgnitionOut(1.0f)` → в `Tick` вычитается
   `FadeOutSpeed*dt`, т.е. по коду ожидается 1.0 с). Проверка сценария от абсолютной
   длительности не зависит (плавность + полное гашение за ~1 с), но расхождение
   в 4–5 раз стоит посмотреть в коде — возможно, `FadeIgnitionOut` зовётся ещё откуда-то.
3. **Грип-ось не доходит до `IA_MenuGrip`** (см. 3.0): ограничение PlaytestRig;
   в игре с реальными контроллерами путь другой, но в тестах жест взводится
   отладочным `SaoMenuGestureDebug`.

### 3.5 Ограничение замеров

- Всё снято в оконном режиме 1280×720 без HMD (виртуальный шлем PlaytestRig):
  frame_ms/draw calls/primitives — для агента оптимизации, на шлем не переносятся;
  в отчёте они помечены как «без HMD».
- В карту добавлен аниме-пост-процесс (soft blendable в SkyPost_PPV): скриншоты
  стилизованы. Механические проверки от цвета не зависят; цвета HP-пояса читаются
  из `GetTierColor()`/`SaoTarget.Status`, а не из пикселей кадра, поэтому
  пост-процесс на них не влияет.

### 3.6 Как воспроизвести

```powershell
cd C:\projects\games\sao_VR\Tools\playtest
# весь набор (по одному процессу на сценарий; ExecutionPolicy обходим дочерним процессом)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scenarios\run_all.ps1 -TimeoutSec 600
# один сценарий
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\run_script.ps1 -Script .\scenarios\perf.py -TimeoutSec 600
```

Логи — `Saved/Playtests/runs/script_<имя>_<дата>.log`, JSON — `Saved/Playtests/<имя>.json`,
скриншоты — `Saved/Playtests/Shots/`. Коды: 0 PASS, 8 FAIL, 6 инфраструктура.

### 3.0 Находка: `menu gesture: pose=off` — риг не доставляет грип в Enhanced Input

**Статус:** причина подтверждена lead (не баг игры в меню, а ограничение тестового рига).

Из прогона `Saved/Playtests/runs/script_menu_bugs_20261118_054556.log` (18.11, 05:45):

```
FAIL  меню открылось свайпом левой руки — нет `Menu opened`
menu gesture: pose=off source=hand mesh (index_03) menu=normal | L vis=1 bone=(7490.9 ...) tip=ok | R vis=1 ... tip=ok
FAIL  свайп с мечом распознан и отклонён — нет `menu: swipe ignored — sword is held in the right hand`
```

- `api.grip("L", 1.0)` / `api.grip("R", 1.0)` (ось `OculusTouch_*_Grip_Axis` + click) выполнились,
  но `pose` остался `off`, а кончик пальца живой (`tip=ok`). При `bSwipePoseActive=false`
  детектор свайпа сбрасывает состояние и жест не считается — ни левой, ни правой рукой.
- **Причина (lead):** PlaytestRig не доставляет `OculusTouch_*_Grip_Axis` в Enhanced Input
  (в плагине нет grip-кода), поэтому `IA_MenuGrip` не активируется. На реальных контроллерах
  путь прежний — это ограничение только тестового рига.
- **Решение:** lead добавил exec `SaoMenuGestureDebug 1|0` (`AVRPlayerPawn::SaoMenuGestureDebug`),
  который ставит `SetSwipePoseActive(true/false)` напрямую (DLL собран 19.11 02:44).
  Сценарий `menu_bugs.py` теперь взводит позу этим exec и проверяет следствие через
  `menu gesture: pose=grip`, затем делает настоящий свайп кистью. Если exec ещё не в сборке —
  `menu_bugs` честно пишет FAIL «pose=off» и продолжает проверки панели/хаптики через
  `SaoMenuOpen` (они от способа открытия не зависят).