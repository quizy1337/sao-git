# Copyright quizy. Установка PlaytestRig как engine-плагина (для ВСЕХ проектов UE 5.8).
#
# Зачем: плагин живёт в Engine\Plugins\Runtime\PlaytestRig и включён по умолчанию
# (EnabledByDefault=true), поэтому доступен в любом проекте. Обновление движка
# стирает Engine\Plugins — тогда просто запусти этот скрипт снова.
#
# Исходники (git):      Plugins\PlaytestRig (+ плагин-компаньон Plugins\PlaytestRigMCP)
# Установка:            <Engine>\Engine\Plugins\Runtime\PlaytestRig
# MCP-инструменты:      <Engine>\Engine\Plugins\Experimental\PlaytestRigMCP — только
#                       по флагу -WithMCP (Editor-only, зависит от PlaytestRig;
#                       без него ядро PlaytestRig полностью работает)
#
# Настройки:            плагин держит у себя ТОЛЬКО [HMDPluginPriority] PlaytestRig=1000.
# Поведенческие ключи ([PlaytestRig]: Enabled/XR/Tremor/TimeScale) живут в коде и в
# Config\DefaultEngine.ini ПРОЕКТА — но помнить: конфиг плагина это динамический слой
# с приоритетом выше проектного (ConfigCacheIni.cpp:3752-3757), поэтому ключи,
# объявленные внутри плагина, проект перебить не может; переопределение — только через
# <Project>\Config\PluginOverrideEngine.ini.
#
# Параметры:
#   -EngineRoot "C:\Program Files\Epic Games\UE_5.8"   (по умолчанию — этот движок)
#   -Build                                             сразу собрать sao_VREditor после установки
#   -WithMCP                                           поставить ещё и MCP-компаньон
#                                                      (по умолчанию НЕ ставится: он Editor-only,
#                                                       выключен по умолчанию и зависит от проектного
#                                                       PlaytestRig — ставить его в движок имеет смысл,
#                                                       только если ядро тоже стоит в движке)
#   -Uninstall                                         удалить плагины из движка

param(
    [string]$EngineRoot = 'C:\Program Files\Epic Games\UE_5.8',
    [switch]$Build,
    [switch]$WithMCP,
    [switch]$Uninstall
)

$ErrorActionPreference = 'Stop'

$repoRoot     = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)   # C:\projects\games\sao_VR
$pluginSource = Join-Path $repoRoot 'Plugins\PlaytestRig'
$mcpSource    = Join-Path $repoRoot 'Plugins\PlaytestRigMCP'
$runtimeDir   = Join-Path $EngineRoot 'Engine\Plugins\Runtime'
$expDir       = Join-Path $EngineRoot 'Engine\Plugins\Experimental'
$runtimeDst   = Join-Path $runtimeDir 'PlaytestRig'
$mcpDst       = Join-Path $expDir    'PlaytestRigMCP'
$project      = Join-Path $repoRoot 'sao_VR.uproject'

if ($Uninstall) {
    foreach ($d in @($runtimeDst, $mcpDst)) {
        if (Test-Path $d) {
            Remove-Item -Recurse -Force $d
            Write-Host "Удалён $d"
        } else {
            Write-Host "Плагина нет: $d"
        }
    }
    return
}

if (-not (Test-Path $pluginSource)) { throw "Нет исходников плагина: $pluginSource" }
if (-not (Test-Path $EngineRoot))   { throw "Нет движка: $EngineRoot" }

# 1) Ядро плагина — в Runtime (себе и в -game, и в упакованную игру).
#    Копируем без Binaries/Intermediate — они собираются под конкретный движок.
if (-not (Test-Path $runtimeDir)) { New-Item -ItemType Directory -Path $runtimeDir -Force | Out-Null }
robocopy $pluginSource $runtimeDst /E /XD Binaries Intermediate /NFL /NDL /NJH /NJS | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy вернул $LASTEXITCODE" }
Write-Host "Ядро установлено: $runtimeDst"

# 2) MCP-компаньон — ТОЛЬКО по -WithMCP.
#    Почему не всегда: он Editor-only и зависит от плагина PlaytestRig. Если
#    положить его в Engine\Plugins\Experimental, он виден ВСЕМ проектам на этой
#    установке движка; проект без PlaytestRig получил бы PluginMissing и диалог
#    зависимостей ещё до старта редактора. Поэтому по умолчанию компаньон лежит
#    только в репозитории как проектный плагин (Plugins/PlaytestRigMCP) и
#    включается в sao_VR.uproject явно.
if ($WithMCP) {
    if (-not (Test-Path $mcpSource)) { throw "Нет исходников компаньона: $mcpSource" }
    if (-not (Test-Path $expDir)) { New-Item -ItemType Directory -Path $expDir -Force | Out-Null }
    robocopy $mcpSource $mcpDst /E /XD Binaries Intermediate /NFL /NDL /NJH /NJS | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy вернул $LASTEXITCODE" }
    Write-Host "MCP-компаньон установлен: $mcpDst"
    Write-Host "  Включается явно в проекте: Plugins: [{ Name: PlaytestRigMCP, Enabled: true }]"
}
else {
    Write-Host "MCP-компаньон не ставится (нужен -WithMCP): он Editor-only и зависит от PlaytestRig"
}

# 3) В BaseEngine.ini БОЛЬШЕ НЕ ПИШЕТСЯ: движок сам вливает в иерархию
#    Config\DefaultEngine.ini самого плагина, и установка идемпотентна.
#    В конфиге плагина теперь ТОЛЬКО [HMDPluginPriority] PlaytestRig=1000:
#    поведенческие ключи ([PlaytestRig]: Enabled/XR/Tremor/TimeScale) читаются
#    кодом и задаются в Config/DefaultEngine.ini проекта. Класть их в конфиг
#    плагина нельзя — слой плагина выше проектного и перебил бы проект;
#    менять приоритет HMD из проекта можно только через
#    <Project>\Config\PluginOverrideEngine.ini.

# 4) Сборка (плагин компилируется в Engine\Plugins\Runtime\PlaytestRig\Binaries).
if ($Build) {
    $buildBat = Join-Path $EngineRoot 'Engine\Build\BatchFiles\Build.bat'
    Write-Host "Сборка sao_VREditor (редактор должен быть закрыт)..."
    & $buildBat sao_VREditor Win64 Development -Project="$project" -WaitMutex
    if ($LASTEXITCODE -ne 0) { throw "Сборка не прошла: $LASTEXITCODE" }
    Write-Host "Сборка прошла"
}
