param(
    [int[]]$FrameRates = @(30,60,120),
    [string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8'
)
$ErrorActionPreference = 'Stop'
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$results = Join-Path $projectDir 'Saved\CodexCombat'
$env:TEMP = Join-Path $results 'Temp'
$env:TMP = $env:TEMP
foreach ($rate in $FrameRates) {
    if ($rate -notin @(30,60,120)) { throw 'Supported fixed steps are 30,60,120 Hz.' }
    $reportPath = "$results\skill-validation-$rate.json"
    if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
    $testArgs = @("$projectDir\bigbighdemo.uproject", '/Game/Samurai3C/Maps/L_SamuraiMovement', '-game', '-NoSplash', '-NoP4', '-Unattended', '-NoSound', '-SamuraiSkillValidate', '-NullRHI', '-ddc=InstalledNoZenLocalFallback', "-LocalDataCachePath=$projectDir\Saved\Codex3C\DDC", "-Samurai3CTestFPS=$rate", '-UseFixedTimeStep', "-FPS=$rate", "-abslog=$results\skill-$rate.log")
    & $editor @testArgs *> "$results\skill-$rate-stdout.log"
    if ($LASTEXITCODE -ne 0) { throw "Skill validation process failed at $rate Hz." }
    $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    Write-Output "Skill root motion and damage $rate Hz: $($report.checks.Count) checks, $($report.failures) failures."
    if ($report.failures -ne 0 -or $report.checks.Count -lt 15) { throw "Skill assertions failed at $rate Hz; inspect $reportPath" }
}
