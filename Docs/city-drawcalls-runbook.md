# Runbook: город ≤ 700 draw calls — исполнение шаг за шагом

**Для кого:** worker `runner` (и любой агент, который исполняет `city-drawcall-700-plan.md`).
**Правило файла:** каждая строка проверена на диске `C:\projects\games\sao_VR` и в исходниках UE 5.8.4 2026-12-04 02:00–02:36. Если команда отсюда расходится с планом — прав здесь, а расхождение выписано в §1.
**Обновление 02:36:** пока файл писался, в проекте появились `Tools/city_build/ue_500m_snapshot.py` (preopt-копия) и `Tools/city_build/city_slot_picd.py` (контракт PICD), а Фаза 3 уже встроена в `ue_500m_build_level.py` — §0, §1.1, §3 P0.1/P2/P3 и §5 приведены к этому состоянию.
**Связанные файлы:** `Docs/city-drawcalls.md` (отчёт с числами), `AGENTS.md` §2.6/§3/§7.2, план `city-drawcall-700-plan.md`.

---

## 0. Проверено на диске (не копировать из плана слепо)

| Что | Факт | Проверка |
|---|---|---|
| `...\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe` | есть | `Test-Path` → True |
| `...\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe` | есть | True |
| `...\UE_5.8\Engine\Build\BatchFiles\Build.bat` | есть | True |
| `C:\projects\games\sao_VR\sao_VR.uproject` | есть, `EngineAssociation 5.8`, модуль `sao_VR`, `TargetPlatforms: Windows` | чтение файла |
| Цель сборки `sao_VREditor` | валидна: `Source\sao_VREditor.Target.cs` → `Type = TargetType.Editor`, `ExtraModuleNames = sao_VR` | чтение файла |
| Уровень `/Game/SaoAssets/City/L_TownOfBeginnings` | есть: `Content\SaoAssets\City\L_TownOfBeginnings.umap`, 2 717 473 Б, 03.12 22:06 | `Get-ChildItem` |
| Уровень — один пакет? | да: каталога `Content\__ExternalActors__` нет, WP-чанков нет | `Get-ChildItem` |
| `Tools\city_build\ue_500m_materials.py` | есть, 13 560 Б | True |
| `Tools\city_build\ue_500m_build_level.py` | есть, 10 003 Б | True |
| `Tools\city_build\ue_500m_audit.py` | есть, 10 010 Б (обновлён 04.12 01:51 — добавлен PICD) | True |
| `Tools\city_build\ue_500m_snapshot.py` | есть, 9 486 Б, 04.12 02:09 — делает preopt-копию в `/Game/...L_TownOfBeginnings_preopt` | True |
| `Tools\city_build\city_slot_picd.py` | есть, 33 065 Б, 04.12 02:17 — единый контракт PICD (`PICD_FLOATS=210`, `MAX_SLOT=20`, имена мастеров) | True |
| `Tools\playtest\scenarios\city_drawcall_measure.py` | есть, 23 087 Б, 04.12 02:03 — тур по 3 точкам (спавн/площадь/парк) | True |
| `Saved\Profiling\` | сюда пишутся CSV SaoPerf | файлы `SaoPerf_*_summary.csv` |
| `Saved\Playtests\runs\` | сюда пишется `-abslog` (логи), CSV тут **не** лежит | факт |

## 1. Расхождения с планом/брифом — что делать

| # | В плане/брифе | На диске | Что исполнять |
|---|---|---|---|
| 1.1 | `Tools/city_build/ue_500m_snapshot.py` (backup карты) | Сначала файла не было; **04.12 02:09 он создан** (9 486 Б) и делает именно то, что нужно: `duplicate_asset` → `/Game/SaoAssets/City/L_TownOfBeginnings_preopt` + `save_asset`. Оговорки: (а) `EditorAssetLibrary.does_asset_exist` в 5.8 смотрит только в Asset Registry и в командлете может врать — скрипт сам решает по диску, гейтить шаги на `does_asset_exist` нельзя; (б) при существующем `dst` скрипт печатает `status=EXISTS ok=False` и **ничего не перезаписывает** (это не ошибка, rc=0) — но такая «чужая» копия может быть старой, поэтому проверяй `check`-режимом; (в) старая `L_TownOfBeginnings_1km_bak.umap` (03.12 15:28) старше текущего уровня — как preopt не годится | запускай §3 P0.1: git-коммит + `ue_500m_snapshot.py`, вердикт по строке `status=CREATED ok=True` |
| 1.2 | сводный CSV в `Saved/Playtests/runs/*summary.csv` | SaoPerf пишет в `Saved\Profiling` (`SaoPerfSubsystem.cpp:343-349`), имя `SaoPerf_<label>_<YYYYMMDD_HHMMSS>_summary.csv` + `_frames.csv`. В `runs` — только лог от `-abslog` | читать `Saved\Profiling` (§4) |
| 1.3 | `-ExecCmds="SaoPerfTeleport 0 108"` | Команды телепорта нет (греп по `Source/sao_VR` — 0 совпадений). Есть `city_drawcall_measure.py`, он водит голову `Playtest.Head` | тур запускать сценарием (§3, шаг V), а не телепортом |
| 1.4 | тур через `Tools/playtest/run_script.ps1` | `run_script.ps1` жёстко ставит `-resx=1280 -resy=720` и `-PlaytestVR`, но **не** `-emulatestereo/-ForceRes` → стерео 4128×2208 так не получить | тур запускать напрямую `UnrealEditor.exe` с переменными окружения (§3-V). `run_script.ps1` — только для геймплейных регрессов (`sparring_parry.py`, `hpbar.py`) |
| 1.5 | `-ExecCmds="<длинная команда с путём>"` | `-ExecCmds` режется по первому пробелу (`Docs/playtest.md:49`) | пути и аргументы передавать только через окружение (`PLAYTEST_SCRIPT` и т.п.), не через `-ExecCmds` |
| 1.6 | `-run=pythonscript -script=<путь>.py` | корректно: `PythonScriptCommandlet.cpp:20-33` берёт `-Script=`, плагин распознаёт `.py` и исполняет файл (`PythonScriptPlugin.cpp:816-832`) | так и запускать |

---

## 2. Инварианты (нарушение = переделывать)

1. **Один UE-процесс на машине.** Пока идёт замер — редактора нет; пока идёт командлет — не запускать ничего другого.
2. **Сборка только при закрытом редакторе**, `Build.bat ... -WaitMutex`. Live Coding для `.h`/`UCLASS`/дефолтов `UPROPERTY` в этом проекте запрещён (`AGENTS.md` §7.2 — ронял редактор).
3. **Командлеты (`-run=pythonscript`) — только при закрытом редакторе.**
4. **Правка уровня без preopt-копии запрещена** (§3 P0.1).
5. **После сборки — проверь, что бинарник свежий**, и только потом запускай замер.

Одна команда «редактор закрыт?» (пусто = закрыт; для PowerShell 5.1 так):

```powershell
Get-Process UnrealEditor, UnrealEditor-Cmd -ErrorAction SilentlyContinue | Select-Object Id, ProcessName, StartTime
```

То же одной строкой с явным вердиктом:

```powershell
if (Get-Process UnrealEditor, UnrealEditor-Cmd -ErrorAction SilentlyContinue) { 'BUSY — ждать' } else { 'FREE — можно' }
```

---

## 3. Шаги

Общие переменные (ставь в начале сессии, дальше блоки на них ссылаются):

```powershell
$root   = 'C:\projects\games\sao_VR'
$proj   = Join-Path $root 'sao_VR.uproject'
$map    = '/Game/SaoAssets/City/L_TownOfBeginnings'
$exe    = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
$cmdExe = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$build  = 'C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat'
Set-Location $root
```

### P0.1 — Копия уровня ДО любой правки данных

Сначала git (дешёвый откат кода и данных), затем preopt-копия уровня командлетом. Редактор должен быть закрыт (см. §2) — командлет работает с тем же `.umap`.

```powershell
cd C:\projects\games\sao_VR
git status --short
git add -A Source Config Tools/city_build Docs Content/SaoAssets/City
git commit -m "chore(city): snapshot before drawcall optimization"

# 0) посмотреть, есть ли уже копия (ничего не создаёт, rc=0 всегда)
& $cmdExe $proj -run=pythonscript `
  -script="$root\Tools\city_build\ue_500m_snapshot.py --check" `
  -unattended -nosplash -stdout -UTF8Output

# 1) создать копию
$log = Join-Path $root 'Saved\Logs\p0_snapshot.log'
$p = Start-Process -FilePath $cmdExe -WorkingDirectory $root -PassThru -ArgumentList @(
  $proj, '-run=pythonscript', "-script=$root\Tools\city_build\ue_500m_snapshot.py",
  '-unattended', '-nosplash', '-stdout', '-UTF8Output', "-abslog=$log")
if (-not $p.WaitForExit(600000)) { $p.Kill(); throw 'timeout 10 мин' }
"exit=$($p.ExitCode) log=$log"
Select-String -LiteralPath $log -Pattern '\[snapshot\]' | ForEach-Object { $_.Line.Trim() }
Get-ChildItem 'Content\SaoAssets\City' -Filter '*preopt*' | Select-Object Name, Length, LastWriteTime
```

*Успех определяется по строке `status=`, а не только по коду возврата* (`EXISTS` тоже rc=0):

| `status=` | Смысл | Что делать |
|---|---|---|
| `CREATED ok=True` | копия создана сейчас | идти дальше |
| `EXISTS ok=False` | копия уже была, не тронута | проверить `src_disk=yes(...)` и mtime копии; если она старше текущего уровня — перезапустить с `--suffix`, получишь `..._preopt_2` |
| `SRC_MISSING` / `DUPLICATE_FAILED` / `SAVE_FAILED` / `SAVE_WRONG_EXTENSION` | реальный сбой (rc=4) | **не править уровень**; разобрать лог (§5) |

*Дополнительная страховка (30 секунд, работает даже если командлет сломан):*

```powershell
New-Item -ItemType Directory -Force -Path 'Saved\Backups' | Out-Null
Copy-Item 'Content\SaoAssets\City\L_TownOfBeginnings.umap' `
  ('Saved\Backups\L_TownOfBeginnings_preopt_' + (Get-Date -Format 'yyyyMMdd_HHmmss') + '.umap') -Force
```

*Почему обе копии:* preopt-ассет в `Content/` — это штатный откат проекта (виден в Content Browser, открывается как уровень); побайтовая копия в `Saved/` — страховка на случай, если сломается сам ассет или regestry. Восстановление из второй — `Copy-Item` обратно под именем `L_TownOfBeginnings.umap`.

### P0.2 — Базовый замер (`p0_baseline`, окно 6/15)

Требует: редактор закрыт. Рабочая директория — `$root`.

```powershell
$label = 'p0_baseline'
$log   = Join-Path $root "Saved\Playtests\runs\$label.log"
$args  = @($proj, $map, '-game', '-windowed', '-unattended', '-nosplash', '-nohmd',
           '-emulatestereo', '-ForceRes', '-ResX=4128', '-ResY=2208',
           '-SaoPerf', '-SaoPerfSeconds=15', '-SaoPerfWarmup=6', '-SaoPerfExit',
           "-SaoPerfLabel=$label", "-abslog=$log")
$p = Start-Process -FilePath $exe -ArgumentList $args -WorkingDirectory $root -PassThru
if (-not $p.WaitForExit(300000)) { $p.Kill(); throw 'timeout 300 c' }   # 5 мин на загрузку+21 с замера
"exit=$($p.ExitCode)"; "log=$log"
```

*Успех:* `exit=0`; в логе строки `SAOPERF start label=p0_baseline warmup=6.0s seconds=15.0s`, затем `SAOPERF_RESULT label=p0_baseline samples=... draw_med=... draw_p95=...`; в `SAOPERF env_end` — `viewport=4128x2208 msaa=4 screenpct=100.0` (иначе качество нарушено, числа не сравнимы).
*Эталон для сверки дрейфа:* `p0_baseline` уже снят 04.12 01:54 — `draw_med=1225 draw_p95=1875 samples=720`, CSV `Saved\Profiling\SaoPerf_p0_baseline_20261204_015618_summary.csv`. Первый эталон 03.12 (`1224/1874`) снят в окне **5/10** — сравнивать «до/после» можно только внутри одного окна.

### P1 — Сборка после правок C++ (редактор ЗАКРЫТ)

```powershell
if (Get-Process UnrealEditor, UnrealEditor-Cmd -ErrorAction SilentlyContinue) { throw 'UE запущен — закрыть' }
$bout = Join-Path $root 'Saved\Logs\p1_build.log'
$berr = Join-Path $root 'Saved\Logs\p1_build.err.log'
$cli  = '/c ""' + $build + '" sao_VREditor Win64 Development -Project="' + $proj + '" -WaitMutex"'
$p = Start-Process -FilePath $env:ComSpec -ArgumentList $cli -WorkingDirectory $root -PassThru `
       -RedirectStandardOutput $bout -RedirectStandardError $berr
if (-not $p.WaitForExit(900000)) { $p.Kill(); throw 'timeout 15 мин' }   # щедро: первая сборка дольше
"exit=$($p.ExitCode)"
Select-String -LiteralPath $bout,$berr -Pattern 'error|warning C|Succeeded|Failed' | Select-Object -Last 20
Get-Item 'Binaries\Win64\UnrealEditor-sao_VR.dll' | Select-Object Name, Length, LastWriteTime
```

*Успех:* `exit=0`, в логе `Target is up to date` или `Build succeeded`, `UnrealEditor-sao_VR.dll` имеет mtime **свежее начала сборки** (до правки было 03.12 21:59:44 — это опорная точка).
*Цель/платформа/конфигурация проверены:* `sao_VREditor` (Editor-таргет, см. §0), `Win64`, `Development`. `sao_VR` (Game-таргет) для editor-правок не нужен и исторически не собирается из-за editor-зависимости PlaytestRig.

### P1-замер — `p1_mirror`

Тот же блок, что P0.2, с заменой **одной** строки — метки (лог получает своё имя автоматически, потому что имя лога тоже строится от `$label`):

```powershell
$label = 'p1_mirror'      # было 'p0_baseline'; в блоке P0.2 label используется в обоих местах
```

Проверка, что ini применился в рантайме (единственная строка, которая это печатает — `SaoMirrorStatus` на пешке, `VRPlayerPawn.cpp:950` → `GetStatusString()`, `SaoMirrorActor.cpp:494-521`):

```powershell
Select-String -LiteralPath (Join-Path $root 'Saved\Playtests\runs\p1_mirror.log') -Pattern '\[SaoMirror\]|SAOPERF_RESULT|SAOPERF env_end'
```

*Ожидаемо в строке `[SaoMirror]`*: `near=..` `captureHz=12.0` `view=1200cm shadows=0`.
*Если строки `[SaoMirror]` нет:* в чистом `-game` прогоне команда может не успеть — это **не** провал шага. Основное доказательство эффекта — разбивка кадров (§4.3), а окончательное подтверждение `view=/shadows=` придёт на шаге V. Можно попробовать добавить `-ExecCmds=SaoMirrorStatus` (без пробелов внутри — §1.5): команда ставится в очередь и исполняется после инициализации мира (`UnrealEngine.cpp:2552` → `ParseExecCommands::QueueDeferredCommands`).

### P2.1 / P2.2 / P2.3 — Данные уровня (командлеты, редактор ЗАКРЫТ)

Каждый блок: своя рабочая директория (`$root`), свой лог, свой таймаут. Функция `Invoke-SaoPy` определяется один раз в этой же сессии PowerShell и переиспользуется в P3.

```powershell
if (Get-Process UnrealEditor, UnrealEditor-Cmd -ErrorAction SilentlyContinue) { throw 'UE запущен — командлет не запускать' }

function Invoke-SaoPy([string]$script, [string]$logName, [int]$timeoutSec) {
  $log = Join-Path $root "Saved\Logs\$logName"
  $a = @($proj, '-run=pythonscript', "-script=$script", '-unattended', '-nosplash', '-nop4',
          '-NoLiveCoding', '-stdout', '-UTF8Output', "-abslog=$log")
  $p = Start-Process -FilePath $cmdExe -ArgumentList $a -WorkingDirectory $root -PassThru
  if (-not $p.WaitForExit($timeoutSec * 1000)) { $p.Kill(); throw "timeout $timeoutSec c ($logName)" }
  "--- $logName exit=$($p.ExitCode) log=$log"
}

Invoke-SaoPy "$root\Tools\city_build\ue_500m_materials.py"  'p2_materials.log' 1200   # 20 мин
Invoke-SaoPy "$root\Tools\city_build\ue_500m_build_level.py" 'p2_build.log'      900   # 15 мин
Invoke-SaoPy "$root\Tools\city_build\ue_500m_audit.py"       'p2_audit.log'      300   #  5 мин
```

*Порядок обязателен:* материалы → уровень → аудит. `ue_500m_materials.py` первым делом делает `backup_level()` (в `_1km_bak`, если копии нет), затем текстуры, 4 базовых мастера и PICD-мастера (набор пар берётся из `city_slot_picd.py`, своих копий логики в скриптах нет); `ue_500m_build_level.py` **требует `Tools\city_build\city_slot_picd.py`** (без него падает с `RuntimeError` на import, `:19-22`), грузит `L_TownOfBeginnings`, очищает актёров (`clear_level`), спавнит заново с PICD и таблицей Фазы 3, сохраняет. Поэтому preopt-копия из P0.1 — не формальность.

*Успех и опорные строки в логах:*

| Шаг | Префикс в логе | Что должно быть |
|---|---|---|
| P2.1 | `[mat500]` | `PICD contract: FLOATS=210 (slot*10) max_slot=20 pairs=43 (control 43), …`; создание мастеров/MI без `Exception` |
| P2.2 | `[build500]` | `LOAD_LEVEL -> True`, затем `CITY SPAWNED: groups=… (HISM=…, Singletons=…), instances=…`, затем `SAVED level=True dirty_pkgs=True`; допускаются строки `WARN PICD not applied (...)` — их число должно быть мало и объяснимо |
| P2.3 | `[audit500]` | `PICD=… slots=… inst=… hism_actors=… singletons=…`; `HOLES: … mesh_wg_slots=0 … non_block=0` |

`SAVED level=False` или отсутствие `CITY SPAWNED` — уровень пустой/несохранённый: **не запускать замер**, идти в §5.

### P2-замер — `p2_instancing`

Как P0.2, `$label='p2_instancing'`. Плюс проверить, что данные реально доехали до компонентов (это уже в `p2_audit.log`): `PICD=` и `with_picd_nonempty=` не нули там, где ожидаются, `picd_nodata/picd_short` отсутствуют.

### P3 — Только если после P2 `draw_p95 > 700`

Фаза 3 (cull + `cast_shadow`) **уже реализована** внутри `ue_500m_build_level.py`: таблица `CULL_END_BY_PROP` (`:48-56`) и `prop_profile()` (`:118-123`), значения применяются к HISM через `SetCullDistances`, к синглтонам через `set_cull_distance`. Отдельного скрипта Фазы 3 нет и не нужно.

Значит P3 — это **настройка таблицы**, а не новый код: правишь числа в `CULL_END_BY_PROP` / список `NO_SHADOW_PROPS` → повторяешь P2.2 (`build_level`) + аудит → замер.

```powershell
Invoke-SaoPy "$root\Tools\city_build\ue_500m_build_level.py" 'p3_build.log' 900
Invoke-SaoPy "$root\Tools\city_build\ue_500m_audit.py"        'p3_audit.log' 300
# затем замер с $label='p3_cull'
```

`ue_500m_materials.py` на P3 повторять не нужно (материалы не менялись).

### V — Тур по трём точкам (обязательный, это и есть приёмка)

Три точки, координаты — из существующего тура (`city_drawcall_measure.py:78-91`):

| label | x, y | ground_z | yaw | head_z | pitch | что в кадре |
|---|---:|---:|---:|---:|---:|---|
| `p_final_spawn` | -8350, 12400 | 2.2 | 180 | 160 | -10 | спавн, зеркало в 3.5 м |
| `p_final_plaza` | 700, -10100 | 0 | -135 | 540 | -28 | площадь у ратуши, максимум домов |
| `p_final_park` | -7350, 12400 | 0 | 180 | 1100 | -29 | парк сверху, деревья + дома |

Запуск (свой лог, `-nohmd` НЕ передавать, иначе синтетический HMD отключается):

```powershell
$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$env:PLAYTEST_SCRIPT  = "$root\Tools\playtest\scenarios\city_drawcall_measure.py"
$env:PLAYTEST_LOG     = "$root\Saved\Playtests\runs\city_drawcall_measure_$stamp.log"
$env:PLAYTEST_API_DIR = "$root\Tools\playtest"
$env:SAO_MEASURE_WARMUP      = '6'
$env:SAO_MEASURE_SECONDS     = '15'

$a = @($proj, $map, '-game', '-windowed', '-unattended', '-nosplash', '-emulatestereo',
       '-ForceRes', '-ResX=4128', '-ResY=2208', '-Playtest', '-PlaytestVR',
       '-SaoPerfWarmup=0', '-SaoPerfSeconds=0', '-abslog=' + $env:PLAYTEST_LOG)
$p = Start-Process -FilePath $exe -ArgumentList $a -WorkingDirectory $root -PassThru
if (-not $p.WaitForExit(600000)) { $p.Stop(); throw 'timeout 10 мин' }
"exit=$($p.ExitCode)"
Select-String -LiteralPath $env:PLAYTEST_LOG -Pattern '\[playtest\] RESULT|SAOPERF_RESULT|\[measure\]'
```

*Почему `-SaoPerfWarmup=0 -SaoPerfSeconds=0`:* окно целиком задаёт сценарий (`SaoPerf.Start/Stop` по точкам), иначе подсистема закроет замер сама (`SaoPerfSubsystem.cpp:72-81`).
*Успех:* `[playtest] RESULT PASS`; три строки `SAOPERF_RESULT label=p_final_*`; три PNG `Saved\Playtests\Shots\p_final_spawn.png`, `p_final_plaza.png`, `p_final_park.png`; JSON-отчёт `Saved\Playtests\runs\city_drawcall_measure_report_*.json`.
*Одна точка повторно:* `$env:SAO_MEASURE_POINTS='p_final_plaza'`.

### V2 — Регресс геймплея и зеркала

```powershell
cd C:\projects\games\sao_VR\Tools\playtest
.\run_script.ps1 -Script scenarios\sparring_parry.py -TimeoutSec 600   # ожидаем RESULT PASS, exit 0
.\run_script.ps1 -Script scenarios\hpbar.py          -TimeoutSec 600
```
Ручное зеркало: встать в ~2 м перед `SaoMirror_TrainingPark`, `SaoMirrorStatus` → `near=1 menu=1`, в отражении игрок/рама/ближние стены, дальнего города нет (это согласованное поведение Р2).

---

## 4. Как читать замер

### 4.1 Где CSV

| Артефакт | Путь |
|---|---|
| Сводка | `Saved\Profiling\SaoPerf_<label>_<YYYYMMDD_HHMMSS>_summary.csv` |
| Покадрово | `Saved\Profiling\SaoPerf_<label>_<YYYYMMDD_HHMMSS>_frames.csv` |
| Лог прогона | `Saved\Playtests\runs\<label>.log` (из `-abslog`) |
| Скриншоты | `Saved\Playtests\Shots\` |
| Логи командлетов | `Saved\Logs\p2_materials.log`, `p2_build.log`, `p2_audit.log` |

Свежий CSV одной командой:

```powershell
Get-ChildItem 'Saved\Profiling' -Filter "*$label*_summary.csv" | Sort-Object LastWriteTime -Descending | Select-Object -First 1 FullName
```

### 4.2 Столбцы сводки

Формат: 3 строки комментариев, потом `metric,avg,median,p95,max,min` (`SaoPerfSubsystem.cpp:358-396`).

| строка `metric` | что это | какие числа нужны |
|---|---|---|
| `drawcalls` | `GNumDrawCallsRHI[0]` — **все проходы** (тени + base + прозрачность + post + захват зеркала) | `median` → **draw_med**, `p95` → **draw_p95** |
| `frame_ms` | кадр целиком | `median` → frame_med, `p95` → frame_p95 |
| `gpu_ms` | GPU | `median` → gpu_med |
| `game_ms` / `render_ms` | потоки | `median` в отчёт |
| `primitives` | примитивы | `median`, справочно |

Проверка, что замер валиден: в шапке `# label=… samples=… warmup=6.0 seconds=15.0` — `samples` порядка 600–750 (15 с при ~48 FPS ≈ 715). `samples < 300` = мерить нечего.

```powershell
$csv = (Get-ChildItem 'Saved\Profiling' -Filter "*$label*_summary.csv" | Sort-Object LastWriteTime -Descending | Select-Object -First 1).FullName
Get-Content $csv | Select-String '^(#|frame_ms|game_ms|render_ms|gpu_ms|drawcalls|primitives)'
```

### 4.3 Кадры с зеркалом и без (главный эффект Фазы 1)

`_frames.csv`: `frame,frame_ms,game_ms,render_ms,gpu_ms,drawcalls,primitives` — по строке на кадр.

Порог делить **по факту распределения**, а не «>1500»: в `p0_baseline` два облака (≈1217 и ≈1863), после Фазы 1 верхнее облако должно прижаться к нижнему. У `_frames.csv` нет комментариев в шапке, но на всякий случай читаем только строки с цифрой в первом поле:

```powershell
$frames = $csv.Replace('_summary.csv', '_frames.csv')
$rows = Get-Content $frames | Where-Object { $_ -match '^\d' }
$f = @($rows | ConvertFrom-Csv -Header frame,frame_ms,game_ms,render_ms,gpu_ms,drawcalls,primitives |
       Where-Object { $_.frame -ne 'frame' })
# гистограмма по 100 draw — видно разрыв между облаками
$f | ForEach-Object { [math]::Round([double]$_.drawcalls / 100) * 100 } |
     Group-Object | Sort-Object { [int]$_.Name } | Select-Object Name, Count
```

Затем раздели по найденному порогу `$cut` и посчитай медианы обеих групп:

```powershell
$cut = 1500
$hi = @($f | Where-Object { [double]$_.drawcalls -gt $cut } | ForEach-Object { [double]$_.drawcalls })
$lo = @($f | Where-Object { [double]$_.drawcalls -le $cut } | ForEach-Object { [double]$_.drawcalls })
function Med($a, $p) { $s = @($a | Sort-Object); if ($s.Count -eq 0) { return 0 }; $s[[int][math]::Floor(($s.Count - 1) * $p)] }
"frames_with_capture=$($hi.Count) draw_med=$(Med $hi 0.5) draw_p95=$(Med $hi 0.95)"
"frames_plain=$($lo.Count)        draw_med=$(Med $lo 0.5) draw_p95=$(Med $lo 0.95)"
```

*Проверено на `p0_baseline_20261204_015618` этим самым кодом:* `rows=720`, гистограмма `1200:461 / 1300:19 / 1800:31 / 1900:196 / 2000:10 / 3100:2`, при `$cut=1500` → `frames_plain=481 draw_med=1217` и `frames_with_capture=239 draw_med=1863`. Это и есть «до»: доля кадров с захватом 33 %. После Фазы 1 `frames_with_capture.draw_med` должен упасть к уровню `frames_plain`; если он остался ~1800, значит 1200 см почти ничего не срезали (тогда — вопрос про `bFiniteFarPlane`, отдельным шагом P1b).

### 4.4 Как убедиться, что зеркало реально в кадре

Три независимых признака, нужно ≥2:

1. **Строка статуса:** `SaoMirrorStatus` → `[SaoMirror] near=1 … captureHz=12.0 … view=1200cm shadows=0`.
2. **Двугорбость `_frames.csv`:** есть облако кадров с заметно большим `drawcalls`, и его доля ≈ `CaptureHz / FPS` (12 Гц при ~48 FPS ≈ 25 %).
3. **`ProfileGPU`/`stat rhi`** при ручном прогоне: в кадре есть `SaoMirror_TrainingPark` со своим числом draw.

Если после Фазы 1 верхнего облака нет вовсе — захват или выключен (`ActivationRadiusCm=260`, а зеркало в 3.5 м от спавна → на `p_final_spawn` `near=0`), или сломан. Это разные вещи: проверяй пунктом 1, а не гаданием.

---

## 5. Если упало

| Симптом | Где смотреть | Что делать |
|---|---|---|
| `Build.bat` exit ≠ 0 | `Saved\Logs\p1_build.log` + `p1_build.err.log`; последний прогон UBT — `C:\Program Files\Epic Games\UE_5.8\Engine\Programs\UnrealBuildTool\Log.txt` (по mtime) | ошибки `error C####` → это код, не сборка: показать `файл:строка` и ждать правку автора кода. `LNK####` → удалить `Intermediate\Build\Win64\UnrealEditor` и пересобрать |
| Сборка «висит» | mutex от живого редактора | закрыть редактор (§2), повторить; `-WaitMutex` ждёт, а не падает |
| UHT-ошибки после правки `.h` | те же логи | удалить `Intermediate\Build\Win64\UnrealEditor\Inc\sao_VR`, полная сборка (`AGENTS.md` §7.2) |
| Командлет exit ≠ 0 | `Saved\Logs\<p2_*.log>`: искать `LogPython: Error`, `Exception`, `Traceback` | чаще всего: занят пакет (открыт редактор), нет входного JSON, упал `connect_material_expressions`. Показать хвост лога |
| `[snapshot] status=EXISTS ok=False` | `p0_snapshot.log` | копия уже была и **не перезаписана** (rc=0). Проверь `check`-режимом; если копия старше уровня — `--suffix` даст `_preopt_2` |
| `[snapshot] status=SRC_MISSING` при живом `.umap` | тот же лог | это registry-ложь (`does_asset_exist` в командлете), а не отсутствие файла: смотри строки `paths`/`src_disk=` и проверяй `Get-Item Content\SaoAssets\City\L_TownOfBeginnings.umap` |
| `RuntimeError: не найден city_slot_picd.py` | `p2_build.log` | `ue_500m_build_level.py` импортирует контракт PICD; файл `Tools\city_build\city_slot_picd.py` обязателен и должен лежать рядом |
| `WARN PICD not applied` пачками | `p2_build.log` | набор пар в `ue_500m_materials.py` разошёлся с `city_slot_picd.py`: перезапусти материалы (P2.1), число пар в логе должно совпасть с контролем |
| `[build500] SAVED level=False` | `p2_build.log` | уровень не сохранён → замер запрещён; откатить из preopt-копии (§P0.1), разобрать причину |
| Пустой уровень (нет `CITY SPAWNED`) | `p2_build.log` | `build_level` удаляет всех актёров до спавна (`:161-163`); при падении посреди — уровень останется пустым. Восстановить из копии, не сохранять «как есть» |
| Серые материалы / `WorldGridMaterial` | `p2_audit.log`: `mesh_wg_slots`, `lvl_wg_slots`, `holes`, `wg_comps` | известная причина — после смены parent у MI не вызван `MEL.update_material_instance(mi)` (`AGENTS.md` §12, 2026-11-17). Лечение в скрипте материалов, не в уровне |
| `PICD=0` или `picd_nodata` | `p2_audit.log` | данные инстансов не записались: `num_custom_data_floats` ставят **до** `add_instance`; PICD-мастер в слоте, но float-ов нет → проверить порядок в `build_level` |
| Замер: `samples` мало / `SAOPERF_RESULT` нет | `Saved\Playtests\runs\<label>.log` | смотреть `SAOPERF start` есть ли; `-SaoPerfExit` без `-SaoPerf` не запускает замер; при `warmup >= seconds` подсистема пишет `нет ни одного сэмпла` |
| `viewport=0x0` в `SAOPERF env_end` | тот же лог | окно не создалось (`-unattended` + нет дисплея) — числа не сравнимы, перезапустить |
| `[playtest] RESULT FAIL` / `exit=6` в туре | `city_drawcall_measure_*.log` | `exit=6` = таймаут (поднять `WaitForExit`), `PASS/FAIL` — по `api.check`: смотри, какой именно чек упал (позиция пешки, `near`, бюджет) |
| Второй UE-процесс / «package is locked» | `Get-Process UnrealEditor*` | убить нельзя по политике: дождаться. Планировать шаги последовательно |

---

## 6. Нельзя

| Нельзя | Почему | Как правильно |
|---|---|---|
| Два UE-процесса одновременно (редактор + `-game`, два командлета) | блокировка пакетов, битые сохранения, «плавающие» числа | §2, одна команда проверки |
| Live Coding для `.h`, `UCLASS`, дефолтов `UPROPERTY` | роняло редактор (`AGENTS.md` §7.2) | полная сборка при закрытом редакторе |
| Командлеты при открытом редакторе | тот же пакет уровня занят, `save` молча не проходит | сначала `Get-Process` |
| Правка уровня без preopt-копии (git + `Saved\Backups`) | `build_level` удаляет всех актёров, откат иначе невозможен | P0.1 до всего |
| `-nohmd` в туре | отключает синтетический HMD PlaytestRig → нет стерео-кадра | тур без `-nohmd`, с `-Playtest -PlaytestVR` |
| `-NullRHI` для материалов/запекания | материалы/шейдеры не собираются корректно (проект уже ловил это на Niagara) | без `-NullRHI` |
| Пути и аргументы через `-ExecCmds` | режется по первому пробелу | окружение (`PLAYTEST_SCRIPT` и т.п.) |
| Снижать MSAA/разрешение/VRS, чтобы «пролезть в 700» | запрещено §10.2 и `Docs/PCVR-Performance.md`; цель — draw calls | только Фазы 1–4 плана |
| Менять `MaxViewDistanceOverride`/`ActivationRadiusCm` «на глаз» между замерами | тогда дельта не объяснима | одна причина на один замер; каждое изменение — отдельный label |
| Гейтить шаги на `EditorAssetLibrary.does_asset_exist` | в 5.8 он смотрит только в Asset Registry (`EditorAssetSubsystem.cpp:508-543`), в командлете реестр пустой/устаревший → «ассета нет» при живом файле | проверять диск: `Test-Path`, `Get-Item` |

---

## 7. Критерий приёмки (жёсткий, по трём точкам)

| метрика | порог | где проверять |
|---|---|---|
| `draw_p95` | ≤ **700** | `p_final_spawn`, `p_final_plaza`, `p_final_park` |
| `draw_med` | ≤ **550** | там же |
| `frame_med` | ≤ 11.1 мс | там же |
| `frame_p95` | ≤ 13.9 мс | там же |
| `game_med` | без роста > 0.5 мс против `p0_baseline` | там же |
| новые `Error`/`Fatal` | нет | `Saved\Logs\sao_VR.log`, логи прогонов |
| геймплей | `sparring_parry.py`, `hpbar.py` — PASS | `run_script.ps1` |
| зеркало | `near=1 menu=1` в 2 м, отражение читается | `SaoMirrorStatus` + глазами |

Одна точка < 700 — не приёмка: план требует все три, потому что спавн не покрывает площадь и парк.

---

## 8. Что сообщать по итогам шага

```
@coordinator [p<N>] draw_med=… draw_p95=… frame_med=… frame_p95=… gpu_med=… samples=…
 | capture_frames=<n> draw_med=<…> | csv=<путь> | log=<путь> | errors=<да/нет>
```
Числа — только из `Saved\Profiling\*_summary.csv` одного и того же окна (6/15). Если окно другое — писать это явно.