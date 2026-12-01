param(
    [string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8',
    [ValidateSet('All','CloseMoving','NeutralOrbit')][string]$Case = 'All',
    [switch]$Baseline,
    [switch]$Capture
)
$ErrorActionPreference = 'Stop'
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$projectFile = Join-Path $projectDir 'bigbighdemo.uproject'
$results = Join-Path $projectDir 'Saved\CodexEnemy'
$scriptFile = (Join-Path $PSScriptRoot 'validate_boris_locomotion.py').Replace('\','/').Replace("'","\'")
$scratch = Join-Path $results 'Temp'
New-Item -ItemType Directory -Path $scratch -Force | Out-Null
$env:TEMP = $scratch
$env:TMP = $scratch
$cases = if ($Case -eq 'All') { @('CloseMoving','NeutralOrbit') } else { @($Case) }
$mode = if ($Baseline) { 'baseline' } else { 'validation' }
foreach ($testCase in $cases) {
    $caseName = $testCase.ToLowerInvariant()
    $runName = 'boris-locomotion-' + $caseName + '-' + $mode + $(if ($Capture) { '-capture' } else { '' })
    $reportPath = Join-Path $results ($runName+'.json')
    if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
    $testArgs = @(
        ('"'+$projectFile+'"'), '/Game/SamuraiEnemy/Maps/L_BorisCombatArena',
        '-RenderOffscreen','-Unattended','-NoSplash','-NoP4','-NoSound','-windowed','-ResX=1280','-ResY=720',
        '-SamuraiEnemyPIEValidate','-SamuraiBorisLocomotion',('-SamuraiBorisLocomotionCase='+$caseName),
        ('-ExecCmds="t.MaxFPS 60,py exec(__import__(''pathlib'').Path(r'''+$scriptFile+''').read_text(encoding=''utf-8-sig''))"'),
        ('-abslog="'+(Join-Path $results ($runName+'.log'))+'"')
    )
    if ($Baseline) { $testArgs += '-SamuraiBorisLocomotionBaseline' }
    if ($Capture) { $testArgs += '-SamuraiEnemyPIECapture' }
    $process = Start-Process -FilePath $editor -ArgumentList $testArgs -PassThru -WindowStyle Hidden
    $deadline = [DateTime]::UtcNow.AddMinutes(4)
    while (-not $process.WaitForExit(30000)) {
        if ([DateTime]::UtcNow -gt $deadline) {
            $process.Kill() # Only this run's dedicated process.
            throw "Boris $testCase locomotion run timed out."
        }
    }
    if (-not (Test-Path -LiteralPath $reportPath)) { throw "Missing locomotion report: $reportPath" }
    $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    $expectedStatus = if ($Baseline) { 'sampled' } else { 'passed' }
    if ($process.ExitCode -ne 0 -or $report.status -ne $expectedStatus) { throw "Boris $testCase locomotion run failed: $reportPath" }
    Write-Output ("Boris {0} {1}: {2} frames; near140 {3:N2}s; Orbit {4:P1}; complete {5}; bone max {6:N2}deg." -f
        $testCase,$mode,$report.frames.Count,$report.statistics.near_140_seconds,$report.statistics.orbit_fraction,
        $report.statistics.completed_orbits,$report.statistics.maximum_bone_step)
    if ($Capture) { Write-Output $report.video_command }
}
