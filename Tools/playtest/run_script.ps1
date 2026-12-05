#Requires -Version 5.1
<#
.SYNOPSIS
    Запуск playtest-скрипта на Python внутри игры (паритет с `unity command script.eval`).

.DESCRIPTION
    Скрипт исполняется ВНУТРИ игры: он двигает голову и кисти, жмёт грип/триггер/стики,
    читает мир — то есть играет как живой игрок. Ничего в геймплее не подменяется.

    Как это работает:
      1. ставим PLAYTEST_SCRIPT=<файл> и PLAYTEST_LOG=<лог игры>;
      2. запускаем UnrealEditor.exe -game;
      3. плагин PlaytestRig при старте (Content/Python/init_unreal.py) исполняет скрипт;
      4. ждём в логе строку "[playtest] RESULT PASS|FAIL";
      5. закрываем игру, печатаем итог, отдаём код выхода.

    Коды выхода: 0 — PASS, 8 — FAIL, 6 — инфраструктура (таймаут/нет движка).

.EXAMPLE
    .\run_script.ps1 -Script examples\menu_swipe.py
    .\run_script.ps1 -Script C:\tests\combat.py -Map /Game/SaoAssets/City/L_TownOfBeginnings
#>

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$Script,

    [string]$Map = '/Game/SaoAssets/City/L_TownOfBeginnings',
    [int]$TimeoutSec = 300,
    [bool]$VR = $true,
    [string]$EngineRoot = 'C:\Program Files\Epic Games\UE_5.8',
    [switch]$KeepAlive
)

$ErrorActionPreference = 'Stop'

$ProjectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$uproject    = Join-Path $ProjectRoot 'sao_VR.uproject'
$editor      = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$runsDir     = Join-Path $ProjectRoot 'Saved\Playtests\runs'

if (-not (Test-Path -LiteralPath $Script)) { Write-Host "нет скрипта: $Script" -ForegroundColor Red; exit 6 }
$Script = (Resolve-Path -LiteralPath $Script).Path

if (-not (Test-Path -LiteralPath $uproject)) { Write-Host "нет проекта: $uproject" -ForegroundColor Red; exit 6 }
if (-not (Test-Path -LiteralPath $editor))  { Write-Host "нет движка: $editor" -ForegroundColor Red; exit 6 }

if (-not (Test-Path -LiteralPath $runsDir)) { New-Item -ItemType Directory -Path $runsDir -Force | Out-Null }
$stamp = (Get-Date).ToString('yyyyMMdd_HHmmss')
$logPath = Join-Path $runsDir ("script_" + [System.IO.Path]::GetFileNameWithoutExtension($Script) + "_$stamp.log")

# Скрипт находит лог и сам скрипт через окружение — это единственный надёжный
# канал: -ExecCmds обрезает значение по первому пробелу, а путь с пробелами ломает разбор.
$env:PLAYTEST_SCRIPT = $Script
$env:PLAYTEST_LOG    = $logPath
$env:PLAYTEST_API_DIR = $PSScriptRoot

$args = @(
    $uproject, $Map,
    '-game', '-windowed', '-unattended', '-nosplash',
    '-resx=1280', '-resy=720',
    '-Playtest'
)
if ($VR) { $args += '-PlaytestVR' }
$args += ('-abslog=' + $logPath)

Write-Host ''
Write-Host ("Playtest-скрипт: {0}" -f $Script) -ForegroundColor Cyan
Write-Host ("Карта: {0}, VR={1}" -f $Map, $VR) -ForegroundColor DarkGray

$proc = Start-Process -FilePath $editor -ArgumentList $args -PassThru
$deadline = (Get-Date).AddSeconds($TimeoutSec)
$resultLine = $null

while ((Get-Date) -lt $deadline) {
    Start-Sleep -Milliseconds 700
    if (Test-Path -LiteralPath $logPath) {
        $hit = Select-String -LiteralPath $logPath -Pattern '\[playtest\] RESULT (PASS|FAIL)' -ErrorAction SilentlyContinue | Select-Object -Last 1
        if ($hit) { $resultLine = $hit.Line; break }
    }
    if ($proc.HasExited) { break }
}

Start-Sleep -Milliseconds 800
if (-not $KeepAlive -and -not $proc.HasExited) {
    try { Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue } catch { }
}

if (Test-Path -LiteralPath $logPath) {
    $checks = Select-String -LiteralPath $logPath -Pattern '\[playtest\] (PASS|FAIL)' -ErrorAction SilentlyContinue
    foreach ($c in $checks) {
        $line = $c.Line -replace '^.*\[playtest\]\s*', ''
        if ($line -match '^PASS') { Write-Host ("  " + $line) -ForegroundColor Green }
        else { Write-Host ("  " + $line) -ForegroundColor Red }
    }
}

Write-Host ''
Write-Host ("Лог: {0}" -f $logPath) -ForegroundColor DarkGray

if ($null -eq $resultLine) {
    Write-Host "ИТОГ: скрипт не дошёл до finish() (таймаут $TimeoutSec с или падение)" -ForegroundColor Red
    exit 6
}

$verdict = if ($resultLine -match 'RESULT PASS') { 'PASS' } else { 'FAIL' }
$color = if ($verdict -eq 'PASS') { 'Green' } else { 'Red' }
Write-Host ("ИТОГ: {0}" -f $verdict) -ForegroundColor $color

if ($verdict -eq 'PASS') { exit 0 }
exit 8