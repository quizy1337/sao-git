param(
    [string]$Script = 'scenarios\hud_debug.py',
    [int]$TimeoutSec = 300
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$uproject = Join-Path $root 'sao_VR.uproject'
$editor = 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
$runs = Join-Path $root 'Saved\Playtests\runs'
New-Item -ItemType Directory -Force $runs | Out-Null
$stamp = (Get-Date).ToString('yyyyMMdd_HHmmss')
$log = Join-Path $runs ("stereo_hud_$stamp.log")
$script = (Resolve-Path (Join-Path $PSScriptRoot $Script)).Path
$env:PLAYTEST_SCRIPT = $script
$env:PLAYTEST_LOG = $log
$env:PLAYTEST_API_DIR = $PSScriptRoot
$argsList = @(
    $uproject, '/Game/SaoAssets/City/L_TownOfBeginnings',
    '-game', '-windowed', '-unattended', '-nosplash',
    '-emulatestereo', '-ForceRes', '-ResX=4128', '-ResY=2208',
    '-Playtest', ('-abslog=' + $log)
)
$p = Start-Process -FilePath $editor -ArgumentList $argsList -PassThru
$deadline = (Get-Date).AddSeconds($TimeoutSec)
while ((Get-Date) -lt $deadline -and -not $p.HasExited) {
    Start-Sleep -Seconds 3
    if (Test-Path $log) {
        if (Select-String -Path $log -Pattern 'RESULT (PASS|FAIL)' -Quiet -ErrorAction SilentlyContinue) { break }
    }
}
Start-Sleep -Seconds 2
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
Write-Host "log: $log"
if (Test-Path $log) {
    Select-String -Path $log -Pattern 'RESULT (PASS|FAIL)|shot hud' | ForEach-Object { $_.Line.Trim() } | Select-Object -Last 5
}