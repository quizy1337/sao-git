#Requires -Version 5.1
<#
.SYNOPSIS
    Run all playtest scenarios of sao_VR with one command.

.DESCRIPTION
    Calls Tools\playtest\run_script.ps1 for every scenario in turn (one game process
    per scenario) and prints a verdict table.

    Exit codes: 0 - all PASS, 8 - at least one FAIL, 6 - infrastructure
    (game did not start / timeout / script did not reach finish()).

    NOTE: this file is intentionally ASCII-only. Windows PowerShell 5.1 reads
    .ps1 files as ANSI (CP1251 on this machine); UTF-8 Cyrillic string literals
    broke the parser ("Unexpected token").

.EXAMPLE
    .\scenarios\run_all.ps1
    .\scenarios\run_all.ps1 -Only damage_model,perf -TimeoutSec 900
    .\scenarios\run_all.ps1 -VR $false -Map /Game/XRFramework/Levels/L_XRTemplate
#>

[CmdletBinding()]
param(
    [string]$Only = '',
    [int]$TimeoutSec = 600,
    [bool]$VR = $true,
    [string]$Map = ''
)

$ErrorActionPreference = 'Stop'

# `powershell -File run_all.ps1 -Only a,b,c` binds the comma list as ONE string,
# so it is a [string] here and split into names below (works from -File directly).
$runner = Join-Path (Split-Path -Parent $PSScriptRoot) 'run_script.ps1'
if (-not (Test-Path -LiteralPath $runner)) {
    Write-Host "no run_script.ps1: $runner" -ForegroundColor Red
    exit 6
}

# Fast/simple scenarios first, slow ones last.
$all = @(
    'damage_smoke',
    'reset_release',
    'damage_model',
    'trail_glow',
    'skills_lunge',
    'cross_strike',
    'hpbar',
    'boar',
    'perf',
    'menu_bugs'
)
$scripts = if ($Only) {
    @($Only.Split(',') | ForEach-Object { $_.Trim() } | Where-Object { $_ })
} else { $all }

$rows = @()
$worst = 0
foreach ($name in $scripts) {
    $path = Join-Path $PSScriptRoot ($name + '.py')
    Write-Host ''
    Write-Host ("=== {0} ===" -f $name) -ForegroundColor Cyan
    if (-not (Test-Path -LiteralPath $path)) {
        Write-Host ("missing scenario: {0}" -f $path) -ForegroundColor Red
        $rows += [pscustomobject]@{ Script = $name; Exit = 6; Verdict = 'NO FILE' }
        $worst = 6
        continue
    }

    # NOTE: splat an ARRAY here and PowerShell passes it positionally, so
    # "-TimeoutSec" itself lands in $TimeoutSec ("Cannot convert value ...").
    # A hashtable is the only correct named splat for a .ps1.
    $runArgs = @{
        Script     = $path
        TimeoutSec = $TimeoutSec
        VR         = $VR
    }
    if ($Map) { $runArgs['Map'] = $Map }
    & $runner @runArgs
    $code = $LASTEXITCODE
    $verdict = switch ($code) {
        0 { 'PASS' }
        8 { 'FAIL' }
        6 { 'INFRA (timeout/crash)' }
        default { "UNKNOWN ($code)" }
    }
    $rows += [pscustomobject]@{ Script = $name; Exit = $code; Verdict = $verdict }
    if ($code -eq 6) { $worst = 6 }
    elseif ($code -ne 0 -and $worst -lt 8) { $worst = 8 }
}

Write-Host ''
Write-Host '=== SUMMARY ===' -ForegroundColor Cyan
$rows | Format-Table -AutoSize | Out-String | Write-Host
Write-Host ("Exit code: {0}" -f $worst) -ForegroundColor $(if ($worst -eq 0) { 'Green' } else { 'Yellow' })
exit $worst
