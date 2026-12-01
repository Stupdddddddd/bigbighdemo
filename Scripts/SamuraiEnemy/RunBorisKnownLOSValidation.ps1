param([string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8')
$ErrorActionPreference = 'Stop'
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$resultDir = Join-Path $projectDir 'Saved\CodexEnemy'
$reportPath = Join-Path $resultDir 'boris-known-los.json'
$scratch = Join-Path $resultDir 'Temp'
New-Item -ItemType Directory -Path $scratch -Force | Out-Null
$env:TEMP = $scratch
$env:TMP = $scratch
$scriptFile = (Join-Path $PSScriptRoot 'validate_boris_known_los.py').Replace('\','/').Replace("'","\'")
if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
$runArgs = @(
    ('"'+(Join-Path $projectDir 'bigbighdemo.uproject')+'"'),'/Game/SamuraiEnemy/Maps/L_BorisCombatArena',
    '-RenderOffscreen','-Unattended','-NoSplash','-NoP4','-NoSound','-windowed','-ResX=1280','-ResY=720',
    '-SamuraiEnemyPIEValidate','-SamuraiBorisKnownLOS',
    ('-ExecCmds="t.MaxFPS 60,py exec(__import__(''pathlib'').Path(r'''+$scriptFile+''').read_text(encoding=''utf-8-sig''))"'),
    ('-abslog="'+(Join-Path $resultDir 'boris-known-los.log')+'"')
)
$process = Start-Process -FilePath $editor -ArgumentList $runArgs -PassThru -WindowStyle Hidden
$deadline = [DateTime]::UtcNow.AddMinutes(3)
while (-not $process.WaitForExit(30000)) {
    if ([DateTime]::UtcNow -gt $deadline) { $process.Kill(); throw 'Dedicated LOS fixture timed out.' }
}
if (-not (Test-Path -LiteralPath $reportPath)) { throw "Missing LOS report: $reportPath" }
$report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
if ($process.ExitCode -ne 0 -or $report.status -ne 'passed' -or -not $report.fixture_destroyed -or -not $report.inputs_released) {
    throw "LOS fixture failed: $reportPath"
}
Write-Output ("Boris deliberate LOS fixture: {0} checks / {1} failures; owned cube destroyed and input released." -f $report.checks.Count,$report.failures)
