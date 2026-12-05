#Requires -Version 5.1
<#
.SYNOPSIS
    Раннер автотестов PlaytestRig — паритет с `unity test` (PlayMode).

.DESCRIPTION
    Пишешь сценарий (JSON) → запускаешь одной командой → получаешь PASS/FAIL,
    JUnit-отчёт и код выхода. Каждый сценарий исполняется в реальной игре
    (UnrealEditor.exe -game) силами плагина PlaytestRig: виртуальный шлем,
    контроллеры, синтетический ввод.

    Аналогия с Unity CLI:
        unity test.list                      ->  playtest.ps1 list
        unity test.run --mode PlayMode       ->  playtest.ps1 run
        отчёт JUnit + exit code 8 при падении ->  то же самое

    Коды выхода (как у unity test):
        0 — все тесты прошли
        8 — хотя бы один тест упал
        6 — инфраструктурная ошибка (нет движка/проекта, таймаут, игра не стартовала)
        2 — неверные аргументы (нет такого теста и т.п.)

.PARAMETER Command
    list  — показать тесты;
    run   — прогнать (по умолчанию).

.PARAMETER Name
    Имя теста (файл Tests\<Name>.json). Без него гоняются все.

.PARAMETER Filter
    Регулярное выражение по имени теста, когда нужно прогнать группу (например '^VR_').

.PARAMETER ReportFormat
    junit | json | console. По умолчанию console + junit-файл, если задан -Output.

.PARAMETER Output
    Путь к файлу отчёта (junit по умолчанию).

.PARAMETER VR
    Запускать с виртуальным шлемом (-PlaytestVR). По умолчанию ВКЛЮЧЕНО;
    выключить: -VR:$false (flat-тесты).

.PARAMETER TimeoutSec
    Таймаут одного теста, по умолчанию 300 с.

.PARAMETER Map
    URL карты, например /Game/XRFramework/Levels/L_XRTemplate.

.EXAMPLE
    .\playtest.ps1 list
    .\playtest.ps1 run -Name VR_MenuSwipe -Output results.xml
    .\playtest.ps1 run -Filter '^VR_' -ReportFormat junit -Output junit.xml
#>

[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [ValidateSet('list', 'run')]
    [string]$Command = 'run',

    [string]$Name = '',
    [string]$Filter = '',
    [ValidateSet('junit', 'json', 'console')]
    [string]$ReportFormat = 'console',
    [string]$Output = '',
    [bool]$VR = $true,
    [int]$TimeoutSec = 300,
    [string]$Map = '/Game/SaoAssets/City/L_TownOfBeginnings',
    [string]$EngineRoot = 'C:\Program Files\Epic Games\UE_5.8',
    [switch]$KeepAlive,
    [switch]$Quiet
)

$ErrorActionPreference = 'Stop'

# ---------------------------------------------------------------------------
# Пути
# ---------------------------------------------------------------------------

$ProjectRoot  = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$uproject     = Join-Path $ProjectRoot 'sao_VR.uproject'
$editor       = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$testsDir     = Join-Path $PSScriptRoot 'tests'
$playtestsDir = Join-Path $ProjectRoot 'Saved\Playtests'
$runsDir      = Join-Path $ProjectRoot 'Saved\Playtests\runs'

function Write-Info([string]$Text) { if (-not $Quiet) { Write-Host $Text -ForegroundColor DarkGray } }
function Write-Bad([string]$Text)  { Write-Host $Text -ForegroundColor Red }
function Write-Ok([string]$Text)   { Write-Host $Text -ForegroundColor Green }
function Write-Warn2([string]$Text){ Write-Host $Text -ForegroundColor Yellow }

# ---------------------------------------------------------------------------
# Каталог тестов
# ---------------------------------------------------------------------------

function Get-Tests {
    if (-not (Test-Path -LiteralPath $testsDir)) { return @() }
    $files = Get-ChildItem -LiteralPath $testsDir -Filter '*.json' -File | Sort-Object Name
    $tests = @()
    foreach ($file in $files) {
        $tags = @()
        $title = $file.BaseName
        $mode = 'VR'
        try {
            $json = Get-Content -LiteralPath $file.FullName -Raw -Encoding UTF8 | ConvertFrom-Json
            if ($json.name) { $title = [string]$json.name }
            if ($json.tags) { $tags = @($json.tags) }
            if ($json.mode) { $mode = [string]$json.mode }
        } catch {
            Write-Warn2 "не разобран JSON теста $($file.Name): $($_.Exception.Message)"
        }
        $tests += [pscustomobject]@{
            Name  = $file.BaseName
            Title = $title
            Path  = $file.FullName
            Tags  = $tags
            Mode  = $mode
        }
    }
    return $tests
}

function Select-Tests([object[]]$All) {
    $result = $All
    if (-not [string]::IsNullOrWhiteSpace($Name)) {
        $result = @($result | Where-Object { $_.Name -eq $Name })
        if ($result.Count -eq 0) {
            Write-Bad "тест '$Name' не найден в $testsDir"
            exit 2
        }
    }
    if (-not [string]::IsNullOrWhiteSpace($Filter)) {
        try { $re = [regex]$Filter } catch { Write-Bad "плохой -Filter: $_"; exit 2 }
        $result = @($result | Where-Object { $re.IsMatch($_.Name) })
    }
    return $result
}

if ($Command -eq 'list') {
    $all = Get-Tests
    if ($all.Count -eq 0) { Write-Warn2 "тестов нет: положи JSON-сценарии в $testsDir"; exit 0 }
    Write-Host "Тесты PlaytestRig ($($all.Count)):"
    foreach ($test in $all) {
        $tagText = if ($test.Tags.Count -gt 0) { ' [' + ($test.Tags -join ',') + ']' } else { '' }
        Write-Host ("  {0,-24} {1}{2}" -f $test.Name, $test.Title, $tagText)
    }
    exit 0
}

# ---------------------------------------------------------------------------
# Запуск одного теста
# ---------------------------------------------------------------------------

function Invoke-OneTest {
    param([object]$Test, [bool]$UseVR)

    $started = Get-Date
    if (-not (Test-Path -LiteralPath $runsDir)) { New-Item -ItemType Directory -Path $runsDir -Force | Out-Null }
    $logPath = Join-Path $runsDir ($Test.Name + '_' + $started.ToString('yyyyMMdd_HHmmss') + '.log')

    # Сценарий: кладём во временную папку Saved\Playtests под уникальным именем,
    # чтобы отчёт и лог не смешались с чужими прогонами.
    $runName = 'T_' + $Test.Name + '_' + $started.ToString('HHmmss')
    $scenarioCopy = Join-Path $playtestsDir ($runName + '.json')
    $text = Get-Content -LiteralPath $Test.Path -Raw -Encoding UTF8
    $text = $text -replace '("name"\s*:\s*")[^"]*(")', ('${1}' + $runName + '${2}')
    Set-Content -LiteralPath $scenarioCopy -Value $text -Encoding UTF8

    $args = @(
        $uproject,
        $Map,
        '-game', '-windowed', '-unattended', '-nosplash',
        '-resx=1280', '-resy=720',
        '-Playtest'
    )
    if ($UseVR) { $args += '-PlaytestVR' }
    $args += ('-PlaytestScenario=' + $runName)
    $args += ('-abslog=' + $logPath)

    $proc = Start-Process -FilePath $editor -ArgumentList $args -PassThru
    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    $finished = $false
    $resultLine = ''

    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 700
        if (Test-Path -LiteralPath $logPath) {
            $escapedRunName = [regex]::Escape($runName)
            $hit = Select-String -LiteralPath $logPath -Pattern "scenario '$escapedRunName' finished:" -ErrorAction SilentlyContinue | Select-Object -Last 1
            if ($hit) { $resultLine = $hit.Line; $finished = $true; break }
        }
        if ($proc.HasExited) {
            # Игра упала до финиша — это инфраструктурная ошибка.
            $exitNote = "процесс завершился с кодом $($proc.ExitCode) до финиша сценария"
            break
        }
    }

    Start-Sleep -Milliseconds 800
    if (-not $KeepAlive -and -not $proc.HasExited) {
        try { Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue } catch { }
    }

    $report = $null
    if (Test-Path -LiteralPath $playtestsDir) {
        $candidates = Get-ChildItem -LiteralPath $playtestsDir -Filter ($runName + '_report_*.json') -File -ErrorAction SilentlyContinue |
                      Sort-Object LastWriteTime -Descending
        if ($candidates.Count -gt 0) {
            try { $report = Get-Content -LiteralPath $candidates[0].FullName -Raw -Encoding UTF8 | ConvertFrom-Json } catch { }
        }
    }

    $duration = ((Get-Date) - $started).TotalSeconds
    $status = 'error'
    $message = ''
    if ($report -ne $null) {
        if ([string]$report.result -eq 'PASS') { $status = 'passed' }
        else { $status = 'failed'; $message = 'сценарий вернул FAIL' }
        if ($null -ne $report.steps_failed -and [int]$report.steps_failed -gt 0) {
            $bad = @($report.steps | Where-Object { [string]$_.result -notin @('ok', 'passed', 'note') })
            if ($bad.Count -gt 0) {
                $message = ($bad | ForEach-Object { "[$($_.kind)] $($_.text): $($_.detail)" }) -join '; '
            }
        }
    } elseif ($finished) {
        if ($resultLine -match 'PASS') { $status = 'passed' } else { $status = 'failed'; $message = $resultLine }
    } else {
        $message = if ($exitNote) { $exitNote } else { "таймаут $TimeoutSec с" }
    }

    # Следы не копим: временный сценарий прогона больше не нужен.
    Remove-Item -LiteralPath $scenarioCopy -Force -ErrorAction SilentlyContinue

    return [pscustomobject]@{
        Name     = $Test.Name
        Title    = $Test.Title
        Status   = $status
        Duration = [math]::Round($duration, 2)
        Steps    = if ($report) { [int]$report.steps_total } else { 0 }
        Failed   = if ($report) { [int]$report.steps_failed } else { 0 }
        Message  = $message
        Log      = $logPath
        Report   = if ($report) { $candidates[0].FullName } else { '' }
    }
}

# ---------------------------------------------------------------------------
# Прогон
# ---------------------------------------------------------------------------

if (-not (Test-Path -LiteralPath $uproject)) { Write-Bad "нет проекта: $uproject"; exit 6 }
if (-not (Test-Path -LiteralPath $editor))  { Write-Bad "нет движка: $editor"; exit 6 }

$tests = Select-Tests (Get-Tests)
if ($tests.Count -eq 0) { Write-Warn2 "нечего гонять: $testsDir пуст"; exit 6 }

Write-Host ''
Write-Host "PlaytestRig: $($tests.Count) тест(ов), VR=$VR, карта $Map" -ForegroundColor Cyan
Write-Host ''

$results = @()
foreach ($test in $tests) {
    $useVR = $VR
    if ($test.Mode -eq 'Flat') { $useVR = $false }
    Write-Host ("  {0,-24} ... " -f $test.Name) -NoNewline
    $one = Invoke-OneTest -Test $test -UseVR $useVR
    $results += $one
    switch ($one.Status) {
        'passed' { Write-Ok   ("PASS  {0:N1}s" -f $one.Duration) }
        'failed' { Write-Bad  ("FAIL  {0:N1}s  {1}" -f $one.Duration, $one.Message) }
        default  { Write-Warn2 ("ERR   {0:N1}s  {1}" -f $one.Duration, $one.Message) }
    }
    if ($one.Status -ne 'passed' -and $one.Log) { Write-Info "        лог: $($one.Log)" }
}

$passed = @($results | Where-Object { $_.Status -eq 'passed' }).Count
$failed = @($results | Where-Object { $_.Status -eq 'failed' }).Count
$errors = @($results | Where-Object { $_.Status -eq 'error' }).Count
$totalTime = ($results | Measure-Object -Property Duration -Sum).Sum

Write-Host ''
$color = if ($failed -eq 0 -and $errors -eq 0) { 'Green' } else { 'Red' }
Write-Host ("ИТОГ: прошло {0}, упало {1}, ошибок {2} из {3} ({4:N1}s)" -f $passed, $failed, $errors, $results.Count, $totalTime) -ForegroundColor $color

# ---------------------------------------------------------------------------
# Отчёт
# ---------------------------------------------------------------------------

if ($Output) {
    $format = $ReportFormat
    if ($format -eq 'console') { $format = 'junit' }
    $dir = Split-Path -Parent $Output
    if ($dir -and -not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Path $dir -Force | Out-Null }

    if ($format -eq 'junit') {
        $esc = { param($s) [System.Security.SecurityElement]::Escape([string]$s) }
        $sb = New-Object System.Text.StringBuilder
        [void]$sb.AppendLine('<?xml version="1.0" encoding="UTF-8"?>')
        $safeProject = & $esc 'PlaytestRig'
        [void]$sb.AppendLine(([string]::Format([System.Globalization.CultureInfo]::InvariantCulture, '<testsuite name="{0}" tests="{1}" failures="{2}" errors="{3}" time="{4:0.000}">', $safeProject, $results.Count, $failed, $errors, $totalTime)))
        foreach ($r in $results) {
            $caseName = & $esc $r.Name
            $caseTime = if ($r.Duration) { $r.Duration } else { 0 }
            if ($r.Status -eq 'passed') {
                [void]$sb.AppendLine(([string]::Format([System.Globalization.CultureInfo]::InvariantCulture, '  <testcase classname="PlaytestRig" name="{0}" time="{1:0.000}" />', $caseName, $caseTime)))
            } else {
                $kind = if ($r.Status -eq 'failed') { 'failure' } else { 'error' }
                $msg = & $esc $r.Message
                [void]$sb.AppendLine(([string]::Format([System.Globalization.CultureInfo]::InvariantCulture, '  <testcase classname="PlaytestRig" name="{0}" time="{1:0.000}">', $caseName, $caseTime)))
                [void]$sb.AppendLine(('    <{0} message="{1}">Steps: {2}, failed: {3}&#10;Log: {4}&#10;Report: {5}</{0}>' -f $kind, $msg, $r.Steps, $r.Failed, (& $esc $r.Log), (& $esc $r.Report)))
                [void]$sb.AppendLine('  </testcase>')
            }
        }
        [void]$sb.AppendLine('</testsuite>')
        Set-Content -LiteralPath $Output -Value $sb.ToString() -Encoding UTF8
    } else {
        $jsonOut = [pscustomobject]@{
            suite   = 'PlaytestRig'
            total   = $results.Count
            passed  = $passed
            failed  = $failed
            errors  = $errors
            time_s  = [math]::Round($totalTime, 2)
            tests   = $results
        }
        $jsonOut | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $Output -Encoding UTF8
    }
    Write-Info "отчёт: $Output"
}

if ($errors -gt 0 -and $passed -eq 0 -and $failed -eq 0) { exit 6 }
if ($failed -gt 0 -or $errors -gt 0) { exit 8 }
exit 0