# -*- coding: utf-8 -*-
# Синхронизация "публичного" репозитория исходников с рабочим деревом sao_VR.
# В репозиторий идёт ТОЛЬКО код (Source/, Config/, Docs/, Plugins/, AGENTS.md,
# README.md, .uproject, .gitignore) и скрипты плейтестов (Tools/playtest/*.py|*.ps1).
# Ассеты (Content/) и инструменты импорта (Tools/city_build, Tools/scabbard_import)
# остаются локально: они не влезают в лимиты GitHub.
#
# Запуск: powershell -ExecutionPolicy Bypass -File Tools\playtest\sync_public.ps1
param(
    [string]$SourceRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path,
    [string]$PublicRoot = 'C:\projects\games\sao_VR_public',
    [string]$Remote = 'https://github.com/nigelmrhackettxqe33-cyber/sao-git.git'
)
$ErrorActionPreference = 'Stop'

function Invoke-Git {
    param(
        [Parameter(Mandatory = $true)][string]$RepoRoot,
        [Parameter(Mandatory = $true)][string[]]$GitArgs
    )
    $out = & git -c core.quotePath=false -C $RepoRoot @GitArgs
    if ($LASTEXITCODE -ne 0) {
        throw ("git -C {0} {1} failed with exit code {2}" -f $RepoRoot, ($GitArgs -join ' '), $LASTEXITCODE)
    }
    return $out
}

function Assert-ValidPublicRoot {
    param([string]$Source, [string]$Public)

    if ([string]::IsNullOrWhiteSpace($Public)) {
        throw "PublicRoot пуст"
    }
    if ($Public.Trim() -match '^[A-Za-z]:[\\/]?$') {
        throw "PublicRoot не может быть корнем диска: $Public"
    }
    if (-not [System.IO.Path]::IsPathRooted($Public)) {
        throw "PublicRoot должен быть абсолютным путём: $Public"
    }

    $sourceFull = [System.IO.Path]::GetFullPath($Source).TrimEnd('\', '/')
    $publicFull = [System.IO.Path]::GetFullPath($Public)
    $rootVol = [System.IO.Path]::GetPathRoot($publicFull)
    $publicTrim = $publicFull.TrimEnd('\', '/')

    if ([string]::IsNullOrWhiteSpace($publicTrim) -or $publicTrim.Equals($rootVol.TrimEnd('\', '/'), [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "PublicRoot не может быть корнем диска: $publicFull"
    }
    if ($publicTrim.Equals($sourceFull, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "PublicRoot не может совпадать с SourceRoot: $publicTrim"
    }
    if ($sourceFull.StartsWith($publicTrim + '\', [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "PublicRoot не может быть родительским каталогом SourceRoot: $publicTrim -> $sourceFull"
    }
}

function Assert-NoConfigSecrets {
    param([string]$Root, [string[]]$RelFiles)

    foreach ($rel in $RelFiles) {
        $norm = ($rel -replace '\\', '/').Trim()
        if (-not $norm.StartsWith('Config/', [System.StringComparison]::OrdinalIgnoreCase)) {
            continue
        }
        $full = Join-Path $Root $norm
        if (-not (Test-Path -LiteralPath $full)) { continue }

        $section = ''
        $lineNo = 0
        foreach ($rawLine in (Get-Content -LiteralPath $full -Encoding UTF8)) {
            $lineNo++
            $line = $rawLine.Trim()
            if (-not $line -or $line.StartsWith(';') -or $line.StartsWith('#')) { continue }
            if ($line -match '^\[(.+)\]$') {
                $section = $Matches[1]
                continue
            }
            if ($line -match '(ghp_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,}|AKIA[0-9A-Z]{16}|-----BEGIN [A-Z0-9 ]*PRIVATE KEY-----)') {
                throw ("обнаружен возможный секрет в {0}:{1}" -f $norm, $lineNo)
            }
            if ($line -match '^[\+\-]?\s*([A-Za-z0-9_.-]*(?:api[_-]?key|secret(?:_?key)?|passw(?:or)?d|access[_-]?token|auth[_-]?token|private[_-]?key|client[_-]?secret|security[_-]?token|token)[A-Za-z0-9_.-]*)\s*=\s*(.+)$') {
                $keyName = $Matches[1]
                $val = $Matches[2].Trim().Trim('"', "'")
                if ([string]::IsNullOrWhiteSpace($val) -or $val -in @('false', 'true', '0', 'none', 'null')) {
                    continue
                }
                # Штатный сгенерированный ключ Android File Server в DefaultEngine.ini (Android отключён для shipping).
                if ($norm.Equals('Config/DefaultEngine.ini', [System.StringComparison]::OrdinalIgnoreCase) -and
                    $section.Equals('/Script/AndroidFileServerEditor.AndroidFileServerRuntimeSettings', [System.StringComparison]::OrdinalIgnoreCase) -and
                    $keyName.Equals('SecurityToken', [System.StringComparison]::OrdinalIgnoreCase)) {
                    continue
                }
                throw ("обнаружен возможный секрет в {0}:{1} (ключ {2})" -f $norm, $lineNo, $keyName)
            }
        }
    }
}

Assert-ValidPublicRoot -Source $SourceRoot -Public $PublicRoot

if (-not (Test-Path -LiteralPath (Join-Path $SourceRoot 'sao_VR.uproject'))) {
    throw "не найден проект в $SourceRoot"
}
New-Item -ItemType Directory -Force -Path $PublicRoot | Out-Null
$publicFullTrim = [System.IO.Path]::GetFullPath($PublicRoot).TrimEnd('\', '/')

if (-not (Test-Path -LiteralPath (Join-Path $PublicRoot '.git'))) {
    Invoke-Git $PublicRoot @('init', '-b', 'main') | Out-Null
    Invoke-Git $PublicRoot @('remote', 'add', 'origin', $Remote) | Out-Null
}
Invoke-Git $PublicRoot @('config', 'user.name', 'quizy') | Out-Null
Invoke-Git $PublicRoot @('config', 'user.email', 'quizy@localhost') | Out-Null

# Только код и скрипты: ассеты (Content/), инструменты импорта и черновики
# (Tools/city_build, Tools/scabbard_import, Tools/assetgen, Tools/iconpack)
# в публичный репозиторий не идут.
$files = @()
$files += @(Invoke-Git $SourceRoot @('ls-files', '--', 'Source', 'Config', 'Docs', 'Plugins'))
$files += @(Invoke-Git $SourceRoot @('ls-files', '--', 'AGENTS.md', 'README.md', 'sao_VR.uproject', '.gitignore', '.gitattributes'))
$files += @(Invoke-Git $SourceRoot @('ls-files', '--', 'Tools/playtest'))
$files = @($files | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })

$keptFiles = New-Object 'System.Collections.Generic.HashSet[string]' ([System.StringComparer]::OrdinalIgnoreCase)
$copied = 0
foreach ($f in $files) {
    $norm = ($f -replace '\\', '/').Trim()
    $src = Join-Path $SourceRoot $norm
    if (-not (Test-Path -LiteralPath $src)) { continue }
    $dst = Join-Path $PublicRoot $norm
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dst) | Out-Null
    Copy-Item -LiteralPath $src -Destination $dst -Force
    [void]$keptFiles.Add($norm)
    $copied++
}

# Битый pattern '*.slnx' в старом фильтре случайно затягивал scc-артефакты и файл
# с именем-мусором; в gitignore проекта (источник правды) их нет — чистим копию.
Remove-Item -LiteralPath (Join-Path $PublicRoot '$null') -Force -ErrorAction SilentlyContinue
$excludedDirs = @('Tools/city_build', 'Tools/scabbard_import', 'Tools/assetgen', 'Tools/iconpack')
Invoke-Git $PublicRoot (@('rm', '-r', '--cached', '--quiet', '--ignore-unmatch', '--') + $excludedDirs) | Out-Null
foreach ($excludedDir in $excludedDirs) {
    Remove-Item -LiteralPath (Join-Path $PublicRoot $excludedDir) -Recurse -Force -ErrorAction SilentlyContinue
}

# Удаляем из публичного клона все отслеживаемые файлы, которых больше нет в $files.
$publicTracked = @(Invoke-Git $PublicRoot @('ls-files') | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
foreach ($pf in $publicTracked) {
    $normPf = ($pf -replace '\\', '/').Trim()
    if (-not $keptFiles.Contains($normPf)) {
        Invoke-Git $PublicRoot @('rm', '-f', '--quiet', '--ignore-unmatch', '--', $normPf) | Out-Null
        $staleDisk = Join-Path $PublicRoot $normPf
        if (Test-Path -LiteralPath $staleDisk) {
            Remove-Item -LiteralPath $staleDisk -Force -ErrorAction SilentlyContinue
        }
        $dir = Split-Path -Parent $staleDisk
        while ($dir -and ($dir.TrimEnd('\', '/') -ne $publicFullTrim) -and (Test-Path -LiteralPath $dir)) {
            $entries = @(Get-ChildItem -LiteralPath $dir -Force -ErrorAction SilentlyContinue)
            if ($entries.Count -gt 0) { break }
            Remove-Item -LiteralPath $dir -Force -ErrorAction SilentlyContinue
            $dir = Split-Path -Parent $dir
        }
    }
}

Invoke-Git $PublicRoot @('add', '-A') | Out-Null

$forbidden = @(Invoke-Git $PublicRoot (@('ls-files', '--') + $excludedDirs) | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
if ($forbidden.Count -gt 0) {
    throw ("запрещённые каталоги остались в индексе публичного репозитория: " + ($forbidden -join ', '))
}

$stagedConfig = @(Invoke-Git $PublicRoot @('ls-files', '--', 'Config') | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
Assert-NoConfigSecrets -Root $PublicRoot -RelFiles $stagedConfig

$staged = @(Invoke-Git $PublicRoot @('diff', '--cached', '--numstat') | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
if ($staged.Count -gt 0) {
    $msg = 'sync: ' + (Get-Date).ToString('yyyy-MM-dd HH:mm')
    Invoke-Git $PublicRoot @('commit', '-m', $msg, '--quiet') | Out-Null
}
Invoke-Git $PublicRoot @('push', 'origin', 'main') | Out-Null
$head = (Invoke-Git $PublicRoot @('rev-parse', '--short', 'HEAD') | Select-Object -Last 1)
Write-Host ("sync done: {0} files, commit {1}" -f $copied, $head)