param([int[]]$FrameRates=@(30,60,120), [string]$EngineRoot='D:\unreal\UE_5.8\UE_5.8')
$ErrorActionPreference='Stop'
$projectDir=(Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$editor=Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$results=Join-Path $projectDir 'Saved\CodexEnemy'
$env:TEMP=Join-Path $results 'Temp'
$env:TMP=$env:TEMP
New-Item -ItemType Directory -Path $env:TEMP -Force | Out-Null
foreach($rate in $FrameRates) {
    if($rate -notin @(30,60,120)) { throw 'Supported fixed steps are 30,60,120 Hz.' }
    $name="enemy-validation-$rate"
    $reportPath=Join-Path $results "$name.json"
    if(Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
    $testArgs=@("$projectDir\bigbighdemo.uproject",'/Game/Samurai3C/Maps/L_SamuraiMovement',
        '-game','-NoSplash','-NoP4','-Unattended','-NoSound','-SamuraiEnemyValidate','-SamuraiEnemyPaceHitPause',
        "-Samurai3CTestFPS=$rate","-abslog=$results\$name.log",'-NullRHI','-ddc=InstalledNoZenLocalFallback',
        "-LocalDataCachePath=$projectDir\Saved\Codex3C\DDC",'-UseFixedTimeStep',"-FPS=$rate")
    & $editor @testArgs *> "$results\$name-stdout.log"
    if($LASTEXITCODE -ne 0) { throw "Enemy validation process failed at $rate Hz; inspect $results\$name.log" }
    if(!(Test-Path -LiteralPath $reportPath)) { throw "Enemy validation did not write $reportPath" }
    $report=Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    Write-Output "Enemy $rate Hz: $($report.checks.Count) checks, $($report.failures) failures."
    if(!$report.completed -or $report.failures -ne 0 -or $report.checks.Count -lt 45) { throw "Enemy assertions failed or incomplete; inspect $reportPath" }
}
