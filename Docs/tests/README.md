# Playtest-сценарии sao_VR

Сценарии лежат в `Tools/playtest/scenarios/` и играют за живого игрока внутри игры:
двигают HMD и кисти, жмут грип/триггер, читают мир и лог. Геймплей не подменяется —
проверяются реальные `PlayerInput`, коллизии, GAS-способности и лог-строки движка.

**Статус на 2026-11-19 06:25:** набор прогнан в игре (город, по одному процессу на
сценарий): **8 из 9 PASS**, красный — `perf.py` по бюджетам draw calls/primitives.
Итог и разбор находок — `Docs/tests/REPORT.md`.

## Запуск

Каждый сценарий — отдельный процесс игры (состояние не делится). Политика
ExecutionPolicy блокирует прямой запуск `.ps1`, поэтому запуск идёт дочерним
процессом:

```powershell
cd C:\projects\games\sao_VR\Tools\playtest

# весь набор (9 сценариев, последовательно)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scenarios\run_all.ps1 -TimeoutSec 600

# подмножество: -Only принимает строку через запятую
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scenarios\run_all.ps1 -Only damage_model,perf

# одна игра
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\run_script.ps1 -Script .\scenarios\menu_bugs.py -TimeoutSec 600

# без VR/на маленькой карте
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\run_script.ps1 -Script .\scenarios\perf.py -VR $false -Map /Game/XRFramework/Levels/L_XRTemplate
```

Коды выхода `run_script.ps1`: **0** — все `api.check` прошли, **8** — есть FAIL,
**6** — инфраструктура (игра не поднялась, таймаут, скрипт не дошёл до `finish()`).
`run_all.ps1` отдаёт худший код из прогонов (6 > 8 > 0).

Артефакты: лог — `Saved/Playtests/runs/script_<имя>_<дата>.log`, скриншоты —
`Saved/Playtests/Shots/`, JSON-сводка — `Saved/Playtests/<имя>.json`.

## Что доказывает каждый сценарий

| Сценарий | Что доказывает | Ключевые строки/команды |
|---|---|---|
| `damage_smoke.py` | дымовой тест боевого конвейера: 4 кейса `TestHit` (скорость/покрытие/зоны) и один реальный взмах по мишени — HP падает ровно на сумму `applied` всех попаданий (допуск 1 HP) | `SaoCombat.SelfTest`, `SaoCombat.TestHit`, `SaoTarget.Spawn/Status`, `BLADE HIT` |
| `damage_model.py` | формула урона: 15 м/с → x1.00, 7.5 → x0.50, 0 → x0; зоны ноги 0.50 / тело 0.85 / голова 1.00; покрытие 60 см → x1.00, 30 см → x0.50; `Final = base*speed*coverage*zone`. В реальном взмахе берётся **сильнейший** удар (быстрый взмах иногда даёт два: «чирк» + основной) | `SaoCombat.TestHit`, `BLADE HIT` |
| `trail_glow.py` | шлейф не пишется медленнее 10 м/с (`samples=0`, `emitting=0`), пишется на быстром взмахе (`samples>0`, `speed>=1000`); лента только по внешней 1/3 клинка (`nearestCm >= 2/3 blade`), доходит до кончика; `Status`/`Extent` снимаются **в середине взмаха** (шлейф живёт 0.09 с); свечение жёлтое/синее и **плавно** гаснет | `SaoTrail.Status`, `SaoTrail.Extent`, `SaoCombat.Glow/GlowSet` |
| `skills_lunge.py` | заряд в слоте → «Скилл заряжен»; быстрый выход → выпад 1000 см за ~0.208 с (≈4800 см/с), полёт не телепорт (время по замерам позиции); перед выпадом — стрейф вправо, иначе стол с мечом держит коллизию | `Заряд начат`, `Скилл заряжен`, `ВЫПАД: …`, `SaoLod.Status` |
| `cross_strike.py` | заряд сверху взводит второй скилл; режим 1 (FrontLow) — два удара по цели (`x2`), волна 5 м достаёт вторую мишень; режим 2 (LeftFront→RightFront) срабатывает; свечение синее | `Крестовый удар взведён`, `Крест (режим N): … x2`, `КРЕСТОВЫЙ УДАР (режим N): … волна … см` |
| `hpbar.py` | HP-пояс: радиус 50 см, дуга 1/3 (104.72 см), высота 10 см, bias 15° из ini; фактический yaw = `ComputeBeltYawDegrees` (тик доворачивает к игроку); дуга не «строго справа», оба конца в кадре, ширина на экране > 2%; заливка/цвет по HP: 100% зелёный, 40% жёлтый, 10% красный | `SaoTarget.Status` (`belt=`, `radius=`, `arc=`, `yaw=`, `colour=`), `SaoTarget.Hit` |
| `boar.py` | `SaoBoar.Spawn` создаёт кабана; агрессия — сам сокращает дистанцию; удары дают `BLADE HIT` с зонами ноги/тело/голова; смерть → «убит … Осколки: N, респавн через T с» + реальные `ASaoDeathShards`; респавн → полное HP | `SaoBoar.Spawn/Status/Dead`, `BLADE HIT`, `убит (…). Осколки: …`, `респавнился в …` |
| `menu_bugs.py` | 4 бага меню: (1) меню, открытое левой рукой, вибрирует слева; (2) свайп рукой **с мечом** меню не открывает (`swipe ignored — sword is held in the left hand`); (3) палец не проходит сквозь панель: кончик `index_03_l` стоит в 1.5 см от плоскости, хотя кисть просит уйти на 12 см внутрь, и кнопка нажимается; (4) хаптика скилла идёт в руку с мечом | `Menu opened`, `swipe down: left …`, `Finger press on button`, `PlaytestRig: haptic side=`, `SaoMenuStatus`, `SaoMenuGestureDebug 1|0` |
| `perf.py` | бюджет VR по числам: медианный кадр ≤ 11.1 мс (90 Гц), p95 ≤ 13.9 мс, draw calls p95 ≤ 600, primitives p95 ≤ 1.5M, samples ≥ 30 | `SaoPerf.Start/Status/Stop`, `SAOPERF_RESULT … draw_p95=… prim_p95=…` |

`_rig.py` — общий помощник (не сценарий): `read_lines` (читает весь кусок лога,
в отличие от `api.wait_for`), поиск акторов, перевод мировой точки в координаты
`api.hand` (`to_hand`), взятие/отпускание меча, чтение HP, хаптики, `BLADE HIT`,
кончика пальца через кость `index_03_*` на `PoseableMeshComponent`
(`fingertip_world`, `bone_world_space` → `unreal.BoneSpaces.WORLD_SPACE`),
JSON-сводка и `run()` — исключение превращается в FAIL, а не в «выход 6».

## Контракт лог-строк

| Что ждёт сценарий | Формат (точный) | Где проверяется |
|---|---|---|
| Формула без мира | `[SaoCombat.TestHit] requested=… … \| base … x speed … x coverage … x zone %s … = …` | `damage_smoke.py`, `damage_model.py` |
| Удар клинка | `BLADE HIT <target>: base … x speed … (… m/s) x coverage … (… cm) x zone Legs\|Body\|Head … = … (applied …)` | `damage_smoke.py`, `damage_model.py`, `boar.py` |
| Оружие в руку | `[SaoCombat.Equip] hand=Left\|Right grabbed=1` (повтор — `already held=Left`) | все боевые |
| Шлейф | `[SaoTrail.Status] samples=%d speed=%.0f threshold=%.0f lengthFraction=%.3f innerAlpha=%.3f emitting=%d vertices=%d bladeLength=%.1f` | `trail_glow.py` |
| Геометрия шлейфа | `[SaoTrail.Extent] blade=%.1f nearestCm=%.1f farthestCm=%.1f expectedNearest=%.1f fraction=%.3f` | `trail_glow.py` |
| Свечение | `[SaoCombat.Glow] ignition=%.3f color=(%.3f %.3f %.3f) hand=%s mesh=%s`; `SaoCombat.GlowSet yellow\|blue\|off` → `[SaoCombat.GlowSet] mode=%s ignition=%.3f color=(…)` | `trail_glow.py`, `cross_strike.py` |
| LOD | `[SaoLod.Status] r.StaticMeshLODDistanceScale=%.4f baselineDistanceM=20.0 expectedDistanceM=%.2f` | `skills_lunge.py` |
| Меню: жест | `SaoMenuGestureDebug 1\|0` → `SaoMenuGestureDebug: pose=grip\|off`; `SaoMenuStatus` → `menu gesture: pose=\w+ … tip=ok\|none` | `menu_bugs.py` |
| Меню: свайп | `swipe down: left\|right %.1f cm in %d ms (grip pose held), start=(x y z)`; `Menu opened (hand swipe (…) finger) at (…), %.0f cm from eyes` | `menu_bugs.py` |
| Меню: меч | `menu: swipe ignored — sword is held in the left\|right hand` | `menu_bugs.py` |
| Меню: нажатие | `Finger press on button %d (%s hand)` | `menu_bugs.py` |
| Меню: статус | `menu status: visible=%d closing=%d` | `menu_bugs.py` |
| Хаптика | `PlaytestRig: haptic side=left\|right\|hmd amplitude=%.2f total=%d` | `menu_bugs.py` |
| HP-пояс | `[i] <name> hp=a/b (%) dead=yes\|no belt=% radius=cm arc=cm yaw=… colour=(r g b)` | `hpbar.py` |
| Кабан | `SaoBoar.Spawn [distanceCm]` → `SaoBoar: spawned <name> at (x y z)`; `SaoBoar.Status` → `[SaoBoar.Status] <name> hp=a/b state=N loc=…`; `SaoBoar.Dead [name]` | `boar.py` |
| Крестовый удар | `Крестовый удар взведён: …`; `Крест (режим N): '<цель>' … xN`; `КРЕСТОВЫЙ УДАР (режим N): пробито … волна … см` | `cross_strike.py` |
| Выпад | `ВЫПАД: … см за … с (… см/с), хитбокс x…` | `skills_lunge.py` |
| Заряд | `Заряд начат: …`, `Скилл заряжен: …`, `Выход из слота … (недозаряжено) — отмена заряда` | `skills_lunge.py`, `menu_bugs.py` |
| Перф | `SAOPERF start/status/RESULT … samples=… frame_med=… draw_p95=… prim_p95=…` | `perf.py` |

## Устройство рига: грип и меню (важно)

PlaytestRig **не доставляет** `OculusTouch_*_Grip_Axis` в Enhanced Input: в плагине
нет grip-кода, поэтому `IA_MenuGrip` не активируется, и свайп-жест не взводится
(`SaoMenuStatus` печатает `pose=off` даже при `api.grip(...)`). Грип при этом
доходит до кисти (`SaoHandsStatus` → `gripAlpha=1.00`), т.е. это именно
consumption ввода, а не мёртвая ось.

Поэтому в сценариях поза жеста ставится напрямую: exec
`SaoMenuGestureDebug 1|0` (`AVRPlayerPawn::SaoMenuGestureDebug` →
`SetSwipePoseActive`). Свайп после этого считается штатно, по реальному кончику
пальца. **На реальных контроллерах путь другой** — там `IA_MenuGrip` получает ось.

## Допущения и риски

1. **Кисть в покое должна быть вне всех слотов.** `FrontLow` — это x ≥ 30, z ≤ 120;
   поза (30, 0, 100) попадает в него и запускает заряд, который каждый тик зовёт
   `SetIgnition()` и сбрасывает гашение. Нейтральная поза в сценариях — (20, 0, 150).
2. **Шлейф живёт 0.09 с** (`TrailLifeTime`): `Status`/`Extent` снимаются в середине
   взмаха, иначе сэмплы уже пусты (так и было в первой версии).
3. **Меч лежит на столе в 1.9 м** от старта; сценарии берут его `SaoCombat.Equip`
   (штатный тестовый путь). Стол ещё и держит коллизию — перед выпадом сценарий
   стрейфит вправо на ≥2.5 м.
4. **Меч в руке блокирует меню только для свайпающей руки** — сценарий берёт меч
   в левую и свайпает левой; правой рукой меню открывается законно.
5. **Меню ставится по направлению свайпа**, а дистанция зажимается
   `MinSwipeOpenDistanceCm=55 … Max=140` (`SaoVRMenuActor.cpp:103`): при старте
   в 36 см от глаз панель уезжает на 55 см — проверяем угол (≤3°), а не абсолют.
6. **Векторы и struct-операции — только в игровом потоке.** `tip - ctrl`,
   `unreal.Vector(...)`, статические вызовы — через `api._call(...)`; иначе
   `RuntimeError: Attempted to access Unreal API from outside the main game thread`.
7. **`api.wait_for` съедает весь кадр лога** и отдаёт первую подошедшую строку:
   события одного кадра (нажатие+хаптика, свайп+отказ+открытие, хаптика+`Скилл
   заряжен`) читаются одним окном `_rig.read_lines`.
8. **Цвет пояса/свечения** читается из `GetTierColor()`/лог-строк, а не из пикселей:
   аниме-пост-процесс в карте на проверки не влияет.
9. **Бюджеты перфа** — константы в начале `perf.py` (`FRAME_BUDGET_MS`,
   `DRAW_P95_BUDGET`, `PRIMITIVE_BUDGET`); источник — `Docs/recon/level.md:327` и
   `SaoPerfSubsystem.cpp`. Когда оптимизация назовёт другую цель — править здесь.
10. **Замер перфа** идёт без HMD в оконном режиме 1280×720; числа не переносятся
    на шлем (сценарий печатает `SAOPERF env …` и пишет его в JSON).

## Ожидаемые красные

- `perf.py` — превышение draw calls p95 5263 (бюджет 600) и primitives p95 4.72M
  (бюджет 1.5M) на каноне города; кадровое время при этом в норме
  (frame_med 5.96 мс). Это работа агента оптимизации, а не дефект сценария.