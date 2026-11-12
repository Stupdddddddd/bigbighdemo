param(
    [ValidateSet('Runtime','Capture','All')][string]$Suite = 'Runtime',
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
$common = @($projectFile, '/Game/Samurai3C/Maps/L_SamuraiMovement', '-game', '-NoSplash', '-NoP4', '-Unattended', '-NoSound', '-SamuraiCombatValidate')
if ($Suite -in @('Runtime','All')) {
    foreach ($rate in @(30,60,120)) {
        $reportPath = "$results\combat-validation-$rate.json"
        if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
        $testArgs = $common + @('-NullRHI', '-ddc=InstalledNoZenLocalFallback', "-LocalDataCachePath=$projectDir\Saved\Codex3C\DDC", "-Samurai3CTestFPS=$rate", '-UseFixedTimeStep', "-FPS=$rate", "-abslog=$results\combat-$rate.log")
        & $editor @testArgs *> "$results\combat-$rate-stdout.log"
        if ($LASTEXITCODE -ne 0) { throw "Combat validation process failed at $rate Hz." }
        $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
        Write-Output "Combat $rate Hz: $($report.checks.Count) checks, $($report.failures) failures."
        if ($report.failures -ne 0 -or $report.checks.Count -lt 20) { throw "Combat assertions failed at $rate Hz; inspect $reportPath" }
    }
}
if ($Suite -in @('Capture','All')) {
    $reportPath = "$results\combat-rendered.json"
    if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
    $testArgs = $common + @('-RenderOffscreen', '-SamuraiCombatCapture', '-windowed', '-ForceRes', '-ResX=1440', '-ResY=900', '-ExecCmds=t.MaxFPS 60', "-abslog=$results\combat-rendered.log")
    & $editor @testArgs *> "$results\combat-rendered-stdout.log"
    if ($LASTEXITCODE -ne 0) { throw 'Combat render process failed.' }
    $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    Write-Output "Combat rendered: $($report.checks.Count) checks, $($report.captures) captures, $($report.failures) failures."
    if ($report.failures -ne 0 -or $report.captures -ne 4) { throw "Combat capture report incomplete or failed; inspect $reportPath" }
}
