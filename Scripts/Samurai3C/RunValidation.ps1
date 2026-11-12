param(
    [ValidateSet('Movement','Camera','Showcase','Tracking','TrackingCapture','All')][string]$Suite = 'Movement',
    [string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8'
)
$ErrorActionPreference = 'Stop'
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$projectFile = Join-Path $projectDir 'bigbighdemo.uproject'
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$results = Join-Path $projectDir 'Saved\Codex3C'
$scratch = Join-Path $results 'Temp'
New-Item -ItemType Directory -Path $results,$scratch -Force | Out-Null
$env:TEMP = $scratch
$env:TMP = $scratch
$common = @($projectFile, '-NoSplash', '-NoP4', '-Unattended', '-NoSound')
$headless = $common + @('-ddc=InstalledNoZenLocalFallback', "-LocalDataCachePath=$results\DDC")
if ($Suite -in @('Movement','All')) {
    foreach ($rate in @(30,60,120)) {
        $reportPath = "$results\runtime-validation-$rate.json"
        if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
        $testArgs = $headless + @('/Game/Samurai3C/Maps/L_SamuraiMovement', '-game', '-NullRHI', '-Samurai3CValidate', "-Samurai3CTestFPS=$rate", '-UseFixedTimeStep', "-FPS=$rate", "-abslog=$results\runtime-$rate.log")
        & $editor @testArgs *> "$results\runtime-$rate-stdout.log"
        if ($LASTEXITCODE -ne 0) { throw "Movement validation failed at $rate FPS. Inspect $results\runtime-$rate.log" }
        $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
        Write-Output "Movement $rate Hz: $($report.checks.Count) checks, $($report.failures) failures."
        if ($report.failures -ne 0) { throw "Movement assertions failed at $rate Hz; inspect runtime-validation-$rate.json" }
    }
}
if ($Suite -in @('Camera','All')) {
    $reportPath = "$results\CameraTests\index.json"
    if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
    $testArgs = $headless + @('-NullRHI', '-ExecCmds=Automation RunTests Samurai.3C.Camera', '-TestExit=Automation Test Queue Empty', "-ReportExportPath=$results\CameraTests", "-abslog=$results\camera-automation.log")
    & $editor @testArgs *> "$results\camera-automation-stdout.log"
    if ($LASTEXITCODE -ne 0) { throw "Camera tests failed. Inspect $results\camera-automation.log" }
    $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    Write-Output "Camera automation: $($report.succeeded) passed, $($report.failed) failed, $($report.notRun) not run."
    if ($report.failed -ne 0 -or $report.notRun -ne 0 -or $report.succeeded -lt 6) { throw 'Camera assertion report is incomplete or failed.' }
}
if ($Suite -in @('Tracking','All')) {
    foreach ($rate in @(30,60,120)) {
        $reportPath = "$results\camera-tracking-$rate.json"
        if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
        $testArgs = $headless + @('/Game/Samurai3C/Maps/L_SamuraiMovement', '-game', '-NullRHI', '-SamuraiCameraTrackValidate', "-Samurai3CTestFPS=$rate", '-UseFixedTimeStep', "-FPS=$rate", "-abslog=$results\camera-tracking-$rate.log")
        & $editor @testArgs *> "$results\camera-tracking-$rate-stdout.log"
        if ($LASTEXITCODE -ne 0) { throw "Camera tracking validation failed at $rate Hz." }
        $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
        Write-Output "Camera tracking $rate Hz: $($report.checks.Count) checks, $($report.failures) failures."
        if ($report.failures -ne 0) { throw "Camera tracking assertions failed at $rate Hz; inspect camera-tracking-$rate.json" }
    }
}
if ($Suite -in @('Showcase','All')) {
    $reportPath = "$results\showcase-validation.json"
    if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
    # Reuse the normal engine shader cache; keep this suite on the real renderer.
    $testArgs = $common + @('/Game/Samurai3C/Maps/L_SamuraiMovement', '-game', '-RenderOffscreen', '-Samurai3CShowcase', '-windowed', '-ForceRes', '-ResX=1440', '-ResY=900', '-ExecCmds=t.MaxFPS 60', "-abslog=$results\showcase.log")
    & $editor @testArgs *> "$results\showcase-stdout.log"
    if ($LASTEXITCODE -ne 0) { throw "Showcase failed. Inspect $results\showcase.log" }
    $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    Write-Output "Input showcase: $($report.checks.Count) checks, $($report.captures) captures, $($report.failures) failures."
    if ($report.failures -ne 0 -or $report.captures -ne 8) { throw 'Showcase assertion report is incomplete or failed.' }
    Write-Output "Review screenshots in $results\Captures"
}
if ($Suite -in @('TrackingCapture','All')) {
    $reportPath = "$results\camera-tracking-rendered.json"
    if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
    $testArgs = $common + @('/Game/Samurai3C/Maps/L_SamuraiMovement', '-game', '-RenderOffscreen', '-SamuraiCameraTrackValidate', '-SamuraiCameraTrackCapture', '-Samurai3CTestFPS=60', '-windowed', '-ForceRes', '-ResX=1440', '-ResY=900', '-ExecCmds=t.MaxFPS 60', "-abslog=$results\camera-tracking-capture.log")
    & $editor @testArgs *> "$results\camera-tracking-capture-stdout.log"
    if ($LASTEXITCODE -ne 0) { throw 'Camera tracking capture failed.' }
    $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    Write-Output "Rendered camera tracking: $($report.checks.Count) checks, $($report.captures) captures, $($report.failures) failures."
    if ($report.failures -ne 0) { throw 'Rendered camera tracking assertions failed.' }
    Write-Output "Review tracking screenshots in $results\CameraTrackingCaptures"
}
