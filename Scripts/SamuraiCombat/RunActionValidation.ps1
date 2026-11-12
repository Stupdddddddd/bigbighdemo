param(
    [int[]]$FrameRates = @(30,60,120),
    [string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8'
)
$ErrorActionPreference = 'Stop'
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$projectFile = Join-Path $projectDir 'bigbighdemo.uproject'
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$results = Join-Path $projectDir 'Saved\CodexCombat'
$scratch = Join-Path $results 'Temp'
New-Item -ItemType Directory -Path $results,$scratch -Force | Out-Null
$env:TEMP = $scratch
$env:TMP = $scratch
foreach ($rate in $FrameRates) {
    if ($rate -notin @(30,60,120)) { throw 'Supported fixed steps are 30,60,120 Hz.' }
    $reportPath = "$results\action-validation-$rate.json"
    if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
    $testArgs = @($projectFile, '/Game/Samurai3C/Maps/L_SamuraiMovement', '-game', '-NoSplash', '-NoP4', '-Unattended', '-NoSound', '-SamuraiActionValidate', '-NullRHI', '-ddc=InstalledNoZenLocalFallback', "-LocalDataCachePath=$projectDir\Saved\Codex3C\DDC", "-Samurai3CTestFPS=$rate", '-UseFixedTimeStep', "-FPS=$rate", "-abslog=$results\action-$rate.log")
    & $editor @testArgs *> "$results\action-$rate-stdout.log"
    if ($LASTEXITCODE -ne 0) { throw "Action validation process failed at $rate Hz." }
    $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    Write-Output "Action timeline $rate Hz: $($report.checks.Count) checks, $($report.failures) failures."
    if ($report.failures -ne 0 -or $report.checks.Count -lt 15) { throw "Action assertions failed at $rate Hz; inspect $reportPath" }
}
