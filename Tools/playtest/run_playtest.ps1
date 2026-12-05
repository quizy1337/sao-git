#Requires -Version 5.1
<#
.SYNOPSIS
    Автозапуск сценария PlaytestRig (виртуальный игрок) в sao_VR без человека.

.DESCRIPTION
    Запускает UnrealEditor.exe в режиме -game со сценарием, пишет журнал прогона
    в Saved\Playtests\runs\scenario_<Имя>_<штамп>.log (через -abslog), ждёт в нём
    строку завершения, печатает PASS/FAIL и таблицу шагов из свежего отчёта,
    затем закрывает игру. Годен и для Windows PowerShell 5.1, и для pwsh 7 —
    только встроенные средства, внешних модулей нет.

    Почему так, а не иначе (проверено ранее, см. AGENTS.md проекта):
      * свой -abslog на прогон: общий Saved\Logs\sao_VR.log ротируется любым другим
        экземпляром UE, и строка завершения могла прийти из чужого сценария (так
        и вышло при параллельном запуске трёх прогонов 26.11 — «VRMenuSwipe» отчитался
        результатом «VRSwordSwing»). Отчёт тоже сверяется по полю name сценария.
      * -nohmd НЕ добавляется: он отключает HMD-модули, а плагин подсовывает движку
        собственный (фальшивый) шлем — с -nohmd виртуальный шлем не поднимется.
      * Binaries\Win64\sao_VR.exe без cooked-контента падает на ShaderCodeLibrary,
        поэтому запускаем именно UnrealEditor.exe -game (редакторные модули).
      * Кавычки в -ExecCmds критичны: FParse::Value читает значение до первого пробела.
        Поэтому по умолчанию команды идут БЕЗ пробелов, а при явной карте-URL
        (параметр -Map) каждая команда уезжает отдельным повтором -ExecCmds=.

.PARAMETER Scenario
    Имя сценария (ищется Saved\Playtests\<Имя>.json, затем Plugins\PlaytestRig\Scenarios\<Имя>.json
    и копируется в Saved\Playtests, если там ещё нет) или путь к JSON.

.PARAMETER TimeoutSec
    Сколько секунд ждать строку завершения, по умолчанию 600.

.PARAMETER VR
    Включён по умолчанию: добавляет -PlaytestVR. Выключить: -VR:$false (flat-прогон).

.PARAMETER Map
    Необязательный URL карты, например /Game/SaoAssets/City/L_TownOfBeginnings.
    Без него игра берёт стартовую карту из DefaultEngine.ini.

.PARAMETER ExtraArgs
    Дополнительные аргументы командной строки одной строкой (разбиваются по пробелам).

.PARAMETER ExecCmds
    Команды для -ExecCmds (по умолчанию Playtest.Status). Без -Map склеиваются в один
    -ExecCmds через запятую, пробелы вырезаются.

.PARAMETER EngineRoot
    Каталог движка, по умолчанию C:\Program Files\Epic Games\UE_5.8.

.PARAMETER ProjectRoot
    Каталог проекта; по умолчанию определяется от расположения скрипта.

.PARAMETER ReportFile
    Диагностика: не запускать игру, а разобрать уже готовый отчёт.

.PARAMETER KeepAlive
    Диагностика: не закрывать игру после завершения сценария.

.PARAMETER DryRun
    Показать команду запуска и выйти, ничего не запуская.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File Tools\playtest\run_playtest.ps1 -Scenario VRMenuSwipe

.EXAMPLE
    pwsh -File Tools\playtest\run_playtest.ps1 -Scenario FlatWalk -VR:$false -TimeoutSec 300
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$Scenario,

    [int]$TimeoutSec = 600,

    [switch]$VR = $true,

    # Удобная замена -VR:$false: при вызове через powershell.exe -File двоеточие
    # и $false часто съедает внешняя оболочка, а отдельный переключатель надёжнее.
    [switch]$NoVR,

    [string]$Map = '',

    [string]$ExtraArgs = '',

    [string[]]$ExecCmds = @('Playtest.Status'),

    [string]$EngineRoot = 'C:\Program Files\Epic Games\UE_5.8',

    [string]$ProjectRoot = '',

    [string]$ReportFile = '',

    [switch]$KeepAlive,

    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'

function Write-Step { param([string]$Text) Write-Host "==> $Text" -ForegroundColor Cyan }
function Write-Ok   { param([string]$Text) Write-Host "OK  $Text" -ForegroundColor Green }
function Write-Bad  { param([string]$Text) Write-Host "!!  $Text" -ForegroundColor Red }
function Write-Info { param([string]$Text) Write-Host "    $Text" }

# Обрезает длинный текст для таблицы шагов.
function Limit-Text {
    param([string]$Text, [int]$Max = 44)
    if ($null -eq $Text) { return '' }
    $t = [string]$Text
    if ($t.Length -le $Max) { return $t }
    return $t.Substring(0, $Max - 3) + '...'
}

# Читает только ДОПИСАННЫЙ хвост файла: игру нельзя останавливать ради чтения лога,
# а UE держит файл открытым, поэтому нужен FileShare.ReadWrite|Delete и seek по смещению.
function Read-AppendedText {
    param([string]$Path, [long]$Offset)
    $result = @{ Text = ''; Offset = $Offset; Exists = $false }
    if (-not (Test-Path -LiteralPath $Path)) { return $result }

    $fs = $null
    try {
        $share = [System.IO.FileShare]::ReadWrite -bor [System.IO.FileShare]::Delete
        $fs = New-Object System.IO.FileStream($Path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, $share)
        $result.Exists = $true
        if ($Offset -gt $fs.Length) { $Offset = 0 }   # файл пересоздали/обрезали
        $fs.Seek($Offset, [System.IO.SeekOrigin]::Begin) | Out-Null
        $count = [int]($fs.Length - $Offset)
        if ($count -le 0) {
            $result.Offset = $fs.Length
            return $result
        }
        $buffer = New-Object byte[] $count
        $read = $fs.Read($buffer, 0, $count)
        $result.Text = [System.Text.Encoding]::UTF8.GetString($buffer, 0, $read)
        $result.Offset = $Offset + $read
    }
    catch {
        $result.Text = ''
    }
    finally {
        if ($null -ne $fs) { $fs.Dispose() }
    }
    return $result
}

# Последние строки лога — печатаются при таймауте и падении.
function Get-LogTail {
    param([string]$Path, [int]$Count = 40)
    if (-not (Test-Path -LiteralPath $Path)) { return @() }

    $fs = $null
    try {
        $share = [System.IO.FileShare]::ReadWrite -bor [System.IO.FileShare]::Delete
        $fs = New-Object System.IO.FileStream($Path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, $share)
        # 400 байт на строку — с запасом: строки лога UE длинные.
        $length = [int64]$Count * 400
        if ($length -gt $fs.Length) { $length = $fs.Length }
        if ($length -le 0) { return @() }
        $fs.Seek(-$length, [System.IO.SeekOrigin]::End) | Out-Null
        $buffer = New-Object byte[] ([int]$length)
        $read = $fs.Read($buffer, 0, [int]$length)
        $text = [System.Text.Encoding]::UTF8.GetString($buffer, 0, $read)
        $lines = $text -split "`r?`n"
        if ($lines.Count -gt 1) { $lines = $lines[1..($lines.Count - 1)] }  # первая строка обрезана
        return @($lines | Select-Object -Last $Count)
    }
    catch {
        return @()
    }
    finally {
        if ($null -ne $fs) { $fs.Dispose() }
    }
}

# Отчёт опознаём по содержимому (result + steps), а не по имени: файлы сценариев лежат
# в той же папке Saved\Playtests, и «самый свежий *.json» легко оказывается сценарием.
# Имя сценария (поле name в отчёте) сверяем обязательно: при параллельных прогонах
# самый свежий отчёт может принадлежать другому сценарию.
function Find-PlaytestReport {
    param([string]$Directory, [datetime]$Since, [string]$ExcludePath, [string]$Name)

    if (-not (Test-Path -LiteralPath $Directory)) { return $null }

    $candidates = @(Get-ChildItem -LiteralPath $Directory -Filter '*.json' -File -ErrorAction SilentlyContinue |
        Where-Object { $_.LastWriteTime -ge $Since } |
        Sort-Object LastWriteTime -Descending)

    foreach ($file in $candidates) {
        if ($ExcludePath -and $file.FullName -eq $ExcludePath) { continue }
        try {
            $json = Get-Content -LiteralPath $file.FullName -Raw -Encoding UTF8 | ConvertFrom-Json
        }
        catch {
            continue
        }
        $props = @($json.PSObject.Properties.Name)
        if (($props -contains 'result') -and ($props -contains 'steps')) {
            if (-not [string]::IsNullOrWhiteSpace($Name)) {
                if ($null -eq $json.name -or [string]$json.name -ne $Name) { continue }
            }
            return @{ Path = $file.FullName; Json = $json }
        }
    }
    return $null
}

function Show-PlaytestReport {
    param([string]$Path, $Json)

    Write-Host ''
    Write-Step "Отчёт: $Path"

    $result = ''
    if ($null -ne $Json.result) { $result = [string]$Json.result }
    $total = ''
    if ($null -ne $Json.steps_total) { $total = [string]$Json.steps_total }
    $failed = ''
    if ($null -ne $Json.steps_failed) { $failed = [string]$Json.steps_failed }
    $duration = ''
    if ($null -ne $Json.duration_s) { $duration = [string]$Json.duration_s }

    $color = 'Yellow'
    if ($result -eq 'PASS') { $color = 'Green' }
    elseif ($result -eq 'FAIL') { $color = 'Red' }
    Write-Host ("ИТОГ ОТЧЁТА: {0} (шагов {1}, провалено {2}, время {3} с)" -f $result, $total, $failed, $duration) -ForegroundColor $color

    $steps = @()
    if ($null -ne $Json.steps) { $steps = @($Json.steps) }
    if ($steps.Count -eq 0) {
        Write-Info 'в отчёте нет массива steps'
        return $result
    }

    $rows = @()
    $index = 0
    foreach ($step in $steps) {
        $index++
        $at = ''
        if ($null -ne $step.at) { $at = ('{0:N2}' -f [double]$step.at) }
        $rows += [pscustomobject][ordered]@{
            '#'      = $index
            'at'     = $at
            'kind'   = [string]$step.kind
            'text'   = Limit-Text ([string]$step.text) 40
            'result' = [string]$step.result
            'detail' = Limit-Text ([string]$step.detail) 40
        }
    }

    $table = $rows | Format-Table -AutoSize | Out-String -Width 200
    Write-Host $table.TrimEnd()
    return $result
}

# ---------------------------------------------------------------------------
# 1. Пути
# ---------------------------------------------------------------------------

if ([string]::IsNullOrWhiteSpace($ProjectRoot)) {
    $ProjectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
}
else {
    $ProjectRoot = (Resolve-Path -LiteralPath $ProjectRoot).Path
}

$uproject = Join-Path $ProjectRoot 'sao_VR.uproject'

# В UE 5.8 редактор лежит в Engine\Binaries\Win64\UnrealEditor.exe; путь
# Engine\UnrealEditor.exe из ТЗ оставлен вторым кандидатом на случай другой сборки.
$editorCandidates = @(
    (Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'),
    (Join-Path $EngineRoot 'Engine\UnrealEditor.exe')
)
$editor = $null
foreach ($candidate in $editorCandidates) {
    if (Test-Path -LiteralPath $candidate) { $editor = $candidate; break }
}
$savedDir = Join-Path $ProjectRoot 'Saved'
$logDir   = Join-Path $savedDir 'Logs'
$playtestsDir = Join-Path $savedDir 'Playtests'
$scenariosDir = Join-Path $ProjectRoot 'Plugins\PlaytestRig\Scenarios'

if (-not (Test-Path -LiteralPath $uproject)) {
    Write-Bad "не найден проект: $uproject"
    exit 2
}
if ($null -eq $editor) {
    Write-Bad "не найден UnrealEditor.exe ни по одному пути: $($editorCandidates -join '; ') (проверь -EngineRoot)"
    exit 2
}
if ($TimeoutSec -lt 5) {
    Write-Bad '-TimeoutSec должен быть не меньше 5 секунд'
    exit 2
}

# ---------------------------------------------------------------------------
# 2. Диагностический разбор готового отчёта (без запуска игры)
# ---------------------------------------------------------------------------

if (-not [string]::IsNullOrWhiteSpace($ReportFile)) {
    if (-not (Test-Path -LiteralPath $ReportFile)) {
        Write-Bad "отчёт не найден: $ReportFile"
        exit 2
    }
    $json = Get-Content -LiteralPath $ReportFile -Raw -Encoding UTF8 | ConvertFrom-Json
    $result = Show-PlaytestReport -Path (Resolve-Path -LiteralPath $ReportFile).Path -Json $json
    if ($result -eq 'PASS') { exit 0 }
    exit 1
}

# ---------------------------------------------------------------------------
# 3. Сценарий: имя → Saved\Playtests\<Имя>.json (примеры лежат в Plugins\PlaytestRig\Scenarios)
# ---------------------------------------------------------------------------

$scenarioArg = $Scenario
$scenarioPath = $null
$isPath = $Scenario.EndsWith('.json', [System.StringComparison]::OrdinalIgnoreCase) -or
          ($Scenario -match '[\\/]')

if ($isPath) {
    $candidate = $Scenario
    if (-not [System.IO.Path]::IsPathRooted($candidate)) {
        $candidate = Join-Path $ProjectRoot $candidate
    }
    if (-not (Test-Path -LiteralPath $candidate)) {
        Write-Bad "файл сценария не найден: $candidate"
        exit 2
    }
    $scenarioPath = (Resolve-Path -LiteralPath $candidate).Path
    $scenarioArg = $scenarioPath
}
else {
    $name = $Scenario
    if ($name.EndsWith('.json', [System.StringComparison]::OrdinalIgnoreCase)) {
        $name = $name.Substring(0, $name.Length - 5)
    }

    $inSaved = Join-Path $playtestsDir ($name + '.json')
    $inPlugin = Join-Path $scenariosDir ($name + '.json')

    if (Test-Path -LiteralPath $inSaved) {
        $scenarioPath = (Resolve-Path -LiteralPath $inSaved).Path
    }
    elseif (Test-Path -LiteralPath $inPlugin) {
        # Примеры лежат под контролем версий, а плагин читает только Saved\Playtests.
        # Копируем, если цели ещё нет: чужой файл не перезаписываем.
        if (-not (Test-Path -LiteralPath $playtestsDir)) {
            New-Item -ItemType Directory -Path $playtestsDir -Force | Out-Null
        }
        Copy-Item -LiteralPath $inPlugin -Destination $inSaved -Force:$false
        $scenarioPath = (Resolve-Path -LiteralPath $inSaved).Path
        Write-Info "сценарий развёрнут: $inPlugin -> $inSaved"
    }
    else {
        Write-Bad "сценарий '$name' не найден ни в $playtestsDir, ни в $scenariosDir"
        exit 2
    }
    $scenarioArg = $name
}

# Имя сценария из JSON — по нему опознаётся отчёт (Run.Name пишется движком из поля
# "name", а имя файла может отличаться). Если JSON не читается, берём имя файла.
$scenarioName = [System.IO.Path]::GetFileNameWithoutExtension($scenarioPath)
try {
    $scenarioJson = Get-Content -LiteralPath $scenarioPath -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($null -ne $scenarioJson.name -and -not [string]::IsNullOrWhiteSpace([string]$scenarioJson.name)) {
        $scenarioName = [string]$scenarioJson.name
    }
}
catch {
    Write-Info "JSON сценария не разобран ($($_.Exception.Message)) — имя отчёта беру из файла"
}

# ---------------------------------------------------------------------------
# 4. Командная строка
# ---------------------------------------------------------------------------

$arguments = New-Object System.Collections.Generic.List[string]
$useVR = ([bool]$VR) -and (-not [bool]$NoVR)
$arguments.Add($uproject)
if (-not [string]::IsNullOrWhiteSpace($Map)) { $arguments.Add($Map.Trim()) }
$arguments.Add('-game')
$arguments.Add('-windowed')
$arguments.Add('-resx=1280')
$arguments.Add('-resy=720')
$arguments.Add('-Playtest')
if ($useVR) { $arguments.Add('-PlaytestVR') }
$arguments.Add('-PlaytestScenario=' + $scenarioArg)

# Свой журнал на каждый прогон. Общий Saved\Logs\sao_VR.log ротируется при старте
# любого другого экземпляра UE (а параллельные прогоны пишут в те же файлы), поэтому
# строка завершения легко приходит из чужого сценария — доказательство становится
# ложным. -abslog уводит журнал в файл, который принадлежит только этому запуску.
$runsDir = Join-Path $playtestsDir 'runs'
if (-not (Test-Path -LiteralPath $runsDir)) {
    New-Item -ItemType Directory -Path $runsDir -Force | Out-Null
}
$absLogName = 'scenario_{0}_{1}.log' -f ($scenarioName -replace '[^\w\.\-]', '_'), (Get-Date).ToString('yyyyMMdd_HHmmss_fff')
$absLog = Join-Path $runsDir $absLogName
$arguments.Add('-abslog=' + $absLog)

$commands = @($ExecCmds | Where-Object { $_ -and $_.Trim().Length -gt 0 })
if ($commands.Count -gt 0) {
    if (-not [string]::IsNullOrWhiteSpace($Map)) {
        # При явной карте-URL движок разбирает каждый повтор -ExecCmds= отдельно.
        foreach ($command in $commands) { $arguments.Add('-ExecCmds=' + $command.Trim()) }
    }
    else {
        # Без карты-URL пробел внутри значения ломает разбор: только один -ExecCmds
        # и только команды без пробелов (проверено 17.11: 9 из 9 выполнились).
        $clean = @()
        foreach ($command in $commands) {
            $trimmed = $command.Trim()
            if ($trimmed -match '\s') {
                Write-Bad "команда exec содержит пробел и будет испорчена: '$trimmed' (убери пробелы или задай -Map)"
            }
            $clean += ($trimmed -replace '\s+', '')
        }
        $arguments.Add('-ExecCmds=' + ($clean -join ','))
    }
}

if (-not [string]::IsNullOrWhiteSpace($ExtraArgs)) {
    foreach ($token in ($ExtraArgs -split '\s+' | Where-Object { $_.Length -gt 0 })) {
        $arguments.Add($token)
    }
}

# Start-Process склеивает -ArgumentList через пробел и сам аргументы НЕ квотирует:
# путь с пробелом (каталог проекта, -abslog, -PlaytestScenario) без кавычек
# обрезался бы до первого пробела — FParse::Value читает значение до пробела,
# если оно не в кавычках (Parse.cpp:242; кавычки он понимает). Поэтому квотируем
# один раз здесь и этим же списком пользуемся и для запуска, и для печати, чтобы
# DryRun показывал ровно ту команду, которая будет выполнена.
$quotedArgs = @($arguments | ForEach-Object {
    $arg = [string]$_
    if ($arg -match '\s' -and -not ($arg.StartsWith('"') -and $arg.EndsWith('"'))) {
        '"' + $arg + '"'
    }
    else {
        $arg
    }
})
$commandLine = $quotedArgs -join ' '

Write-Step 'PlaytestRig: запуск'
Write-Info "движок:  $editor"
Write-Info "проект:  $uproject"
Write-Info "сценарий: $scenarioPath"
Write-Info "VR:      $(if ($useVR) { 'да (-PlaytestVR)' } else { 'нет (flat)' })"
Write-Info "таймаут: $TimeoutSec с"
Write-Info "журнал:  $absLog"
Write-Info "команда: UnrealEditor.exe $commandLine"

if ($DryRun) {
    Write-Ok 'DryRun: игра не запускается'
    exit 0
}

# ---------------------------------------------------------------------------
# 5. Запуск и ожидание строки завершения
# ---------------------------------------------------------------------------

$startedAt = Get-Date

$process = Start-Process -FilePath $editor -ArgumentList $quotedArgs -WorkingDirectory $ProjectRoot -PassThru
Write-Info "процесс PID=$($process.Id), жду строку завершения в своём журнале: $absLog"

# Строку ищем без привязки к имени сценария: имя берётся из поля name сценария и
# может отличаться от имени файла. Но журнал — свой на запуск, поэтому чужая
# строка сюда попасть не может: конкурирующие прогоны пишут в другие файлы.
$finishPattern = [regex]"PlaytestRig: scenario '(?<name>[^']*)' finished: (?<result>PASS|FAIL) \(steps=(?<steps>\d+), failed=(?<failed>\d+), time=(?<time>[0-9.]+)s\)"
$deadline = $startedAt.AddSeconds($TimeoutSec)
$finish = $null
$lastLog = $absLog
$watchOffset = [int64]0
# Строка лога может попасть на границу двух чтений (читаем раз в 750 мс):
# держим хвост предыдущего куска и склеиваем с новым, иначе начало строки
# теряется навсегда и прогон ложно уходит в таймаут.
$carry = ''
$reportPathFromLog = ''

while ((Get-Date) -lt $deadline) {
    Start-Sleep -Milliseconds 750

    $chunk = Read-AppendedText -Path $absLog -Offset $watchOffset
    $watchOffset = $chunk.Offset
    if ($chunk.Exists -and $chunk.Text.Length -gt 0) {
        $text = $carry + $chunk.Text
        # В хвост оставляем последние 2000 символов — больше длины любой строки лога.
        $carry = if ($text.Length -gt 2000) { $text.Substring($text.Length - 2000) } else { $text }

        # Точный путь отчёта этого прогона плагин печатает сам, перед строкой
        # завершения: «PlaytestRig: report '<путь>'». Это надёжнее поиска «самый
        # свежий JSON» — при двух одновременных прогонах одного сценария имена
        # отчётов совпадают по полю name.
        $reportMatch = [regex]::Matches($text, "PlaytestRig: report '([^']+)'")
        if ($reportMatch.Count -gt 0) {
            $reportPathFromLog = $reportMatch[$reportMatch.Count - 1].Groups[1].Value
        }

        $found = $finishPattern.Matches($text)
        if ($found.Count -gt 0) {
            $m = $found[$found.Count - 1]
            $finish = @{
                Name      = $m.Groups['name'].Value
                Result    = $m.Groups['result'].Value
                Steps     = [int]$m.Groups['steps'].Value
                Failed    = [int]$m.Groups['failed'].Value
                Time      = [double]$m.Groups['time'].Value
                LogPath   = $absLog
                Raw       = $m.Value
            }
        }
    }
    if ($null -ne $finish) { break }
    if ($process.HasExited) { break }
}

# Останавливаем игру: сценарий её не закрывает сам, а без этого прогон не «без человека».
function Stop-GameProcess {
    param($Process)
    if ($null -eq $Process) { return }
    try {
        if (-not $Process.HasExited) {
            # /T — вместе с дочерними (CrashReportClient и прочие спутники UE).
            & taskkill.exe /PID $Process.Id /T /F 2>$null | Out-Null
            if (-not $Process.HasExited) { $Process.WaitForExit(10000) | Out-Null }
        }
    }
    catch {
        Write-Info "процесс уже завершён: $($_.Exception.Message)"
    }
}

if ($null -eq $finish) {
    $exited = $process.HasExited
    Write-Bad $(if ($exited) { "игра завершилась (код $($process.ExitCode)) до строки завершения сценария" } else { "таймаут $TimeoutSec с: строка завершения не появилась" })
    Stop-GameProcess -Process $process

    Write-Host ''
    Write-Step "Последние 40 строк лога: $lastLog"
    $tail = Get-LogTail -Path $lastLog -Count 40
    if ($tail.Count -eq 0) { Write-Info '(лог пуст или недоступен)' } else { $tail | ForEach-Object { Write-Host $_ } }
    exit 1
}

Write-Ok "сценарий '$($finish.Name)' завершён: $($finish.Result) (steps=$($finish.Steps), failed=$($finish.Failed), time=$($finish.Time)s)"
if ($finish.Name -ne $scenarioArg) {
    Write-Info "имя в логе ('$($finish.Name)') отличается от запрошенного ('$scenarioArg') — так задано в JSON"
}

# Отчёт: сначала пробуем путь, который плагин напечатал в нашем журнале (точное
# попадание), и только если его нет — поиск по каталогу с фильтром по имени.
$report = $null
$reportDeadline = (Get-Date).AddSeconds(10)

# Путь к отчёту плагин печатает сам, но он может быть и абсолютным
# (FPaths::ProjectSavedDir()), и относительным (от каталога запуска игры).
# Поэтому: абсолютный берём как есть, относительный разрешаем от корня проекта,
# а если файла по нему нет — пробуем одноимённый в Saved\Playtests.
function Resolve-ReportPathFromLog {
    param([string]$LoggedPath, [string]$ProjectRoot, [string]$PlaytestsDir)

    $candidates = @()
    if ([System.IO.Path]::IsPathRooted($LoggedPath)) {
        $candidates += $LoggedPath
    }
    else {
        $candidates += (Join-Path $ProjectRoot $LoggedPath)
        $candidates += (Join-Path $PlaytestsDir (Split-Path -Leaf $LoggedPath))
    }

    foreach ($candidate in $candidates) {
        # PowerShell 5.1 отказывает Test-Path на путях с '..', уводящих за диск
        # («outside the base 'C:'»), а плагин печатает именно относительный путь
        # вида ../../../../../projects/... Поэтому сначала нормализуем.
        $normalized = $null
        try { $normalized = [System.IO.Path]::GetFullPath($candidate) } catch { continue }
        if (Test-Path -LiteralPath $normalized) { return $normalized }
    }
    return $null
}

while ((Get-Date) -lt $reportDeadline) {
    if (-not [string]::IsNullOrWhiteSpace($reportPathFromLog)) {
        $candidate = Resolve-ReportPathFromLog -LoggedPath $reportPathFromLog -ProjectRoot $ProjectRoot -PlaytestsDir $playtestsDir
        if ($null -ne $candidate) {
            try {
                $json = Get-Content -LiteralPath $candidate -Raw -Encoding UTF8 | ConvertFrom-Json
                $props = @($json.PSObject.Properties.Name)
                if (($props -contains 'result') -and ($props -contains 'steps')) {
                    $report = @{ Path = $candidate; Json = $json }
                }
            }
            catch {
                Write-Info "отчёт из лога не разобран: $($_.Exception.Message)"
            }
        }
    }
    if ($null -eq $report) {
        $report = Find-PlaytestReport -Directory $playtestsDir -Since $startedAt.AddSeconds(-2) -ExcludePath $scenarioPath -Name $scenarioName
    }
    if ($null -ne $report) { break }
    Start-Sleep -Milliseconds 500
}

if (-not $KeepAlive) { Stop-GameProcess -Process $process }

$reportResult = ''
if ($null -ne $report) {
    $reportResult = Show-PlaytestReport -Path $report.Path -Json $report.Json
}
else {
    Write-Bad "свежий отчёт в $playtestsDir не найден (шаги и детали недоступны)"
}

if ($finish.Result -ne 'PASS') {
    Write-Host ''
    Write-Step "Хвост лога (20 строк): $($finish.LogPath)"
    Get-LogTail -Path $finish.LogPath -Count 20 | ForEach-Object { Write-Host $_ }
}

Write-Host ''
if (($finish.Result -eq 'PASS') -and ($null -ne $report)) {
    Write-Ok 'ИТОГ: PASS'
    exit 0
}

if ($finish.Result -eq 'PASS') {
    Write-Bad 'ИТОГ: PASS по логу, но отчёта нет — доказательство неполное'
}
else {
    Write-Bad "ИТОГ: $($finish.Result)"
}
exit 1
