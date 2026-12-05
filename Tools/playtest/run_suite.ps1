param(
    [string[]]$Scripts = @('damage_smoke', 'damage_model', 'cross_strike', 'boar', 'menu_bugs', 'trail_glow', 'skills_lunge', 'hpbar')
)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$runner = Join-Path $here 'run_script.ps1'
if (-not (Test-Path -LiteralPath $runner)) {
    Write-Host ("MISSING RUNNER: {0}" -f $runner)
    exit 6
}

$results = @()
$hasFailed = $false
$hasInfraOrMissing = $false

foreach ($name in $Scripts) {
    $script = Join-Path $here ("scenarios\{0}.py" -f $name)
    if (-not (Test-Path -LiteralPath $script)) {
        $results += ("{0}: MISSING" -f $name)
        $hasInfraOrMissing = $true
        continue
    }

    Write-Host ("=== {0} ===" -f $name)
    $out = @()
    $exitCode = 0
    $prevPref = $ErrorActionPreference
    try {
        # In PS 5.1, native stderr redirected via 2>&1 becomes a terminating error
        # under ErrorActionPreference=Stop. Temporarily use Continue while running.
        $ErrorActionPreference = 'Continue'
        $out = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $runner -Script $script -TimeoutSec 480 2>&1
        $exitCode = $LASTEXITCODE
    }
    finally {
        $ErrorActionPreference = $prevPref
    }

    $lines = @($out | ForEach-Object { $_.ToString() })
    $logLine = $lines | Select-String -Pattern ('script_{0}_' -f $name) -SimpleMatch | Select-Object -Last 1
    $runLogPath = $null
    if ($logLine) {
        $logText = $logLine.Line.Trim()
        Write-Host ("  " + $logText)
        if ($logText -match '((?:[A-Za-z]:\\|\\\\)[^\r\n]*script_[^\r\n]+\.log)\s*$') {
            $runLogPath = $Matches[1].Trim()
        }
    }

    $verdict = $lines | Select-String -Pattern 'RESULT (PASS|FAIL)' | Select-Object -Last 1
    if (-not $verdict -and $runLogPath -and (Test-Path -LiteralPath $runLogPath)) {
        $verdict = Select-String -LiteralPath $runLogPath -Pattern 'RESULT (PASS|FAIL)' -ErrorAction SilentlyContinue | Select-Object -Last 1
    }

    if ($verdict -and $verdict.Line -match 'RESULT PASS' -and $exitCode -eq 0) {
        $line = $verdict.Line.Trim()
    }
    elseif (($verdict -and $verdict.Line -match 'RESULT FAIL') -or $exitCode -eq 8) {
        $hasFailed = $true
        $line = if ($verdict) { $verdict.Line.Trim() } else { "RESULT FAIL (exit $exitCode)" }
    }
    else {
        $hasInfraOrMissing = $true
        $line = if ($verdict) { "{0} (exit {1})" -f $verdict.Line.Trim(), $exitCode } else { "NO RESULT (exit $exitCode)" }
    }

    $results += ("{0}: {1}" -f $name, $line)
    Write-Host $results[-1]
}
Write-Host ''
Write-Host '==== SUITE ===='
$results | ForEach-Object { Write-Host $_ }

if ($results.Count -eq 0) { exit 6 }
if ($hasFailed) { exit 8 }
if ($hasInfraOrMissing) { exit 6 }
exit 0