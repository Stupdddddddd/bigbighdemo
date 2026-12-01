param([string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8')
$ErrorActionPreference = 'Stop'
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$projectFile = Join-Path $projectDir 'bigbighdemo.uproject'
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$results = Join-Path $projectDir 'Saved\CodexCombat'
$reportPath = Join-Path $results 'root-motion-pie.json'
$scriptFile = (Join-Path $PSScriptRoot 'validate_root_motion_pie.py').Replace('\','/').Replace("'", "\'")
$scratch = Join-Path $results 'Temp'
New-Item -ItemType Directory -Path $scratch -Force | Out-Null
$env:TEMP = $scratch
$env:TMP = $scratch
if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
$testArgs = @(('"'+$projectFile+'"'), '/Game/Samurai3C/Maps/L_SamuraiMovement', '-RenderOffscreen', '-Unattended', '-NoSplash', '-NoP4', '-NoSound',
    '-windowed', '-ResX=1280', '-ResY=720', '-SamuraiRootMotionPIEValidate',
    ('-ExecCmds="t.MaxFPS 60,py exec(open(r'''+$scriptFile+''').read())"'),
    ('-abslog="'+$results+'\root-motion-pie.log"'))
$process = Start-Process -FilePath $editor -ArgumentList $testArgs -PassThru -WindowStyle Hidden
$deadline = [DateTime]::UtcNow.AddMinutes(4)
while (-not $process.WaitForExit(30000)) {
    if ([DateTime]::UtcNow -gt $deadline) {
        # This is the dedicated process started above, never an interactive editor.
        $process.Kill()
        throw 'Dedicated PIE validation editor timed out.'
    }
}
if (-not (Test-Path -LiteralPath $reportPath)) { throw 'PIE validation report was not written.' }
$report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
if ($process.ExitCode -ne 0 -or $report.status -ne 'passed') { throw "PIE validation failed; inspect $reportPath" }
Write-Output "Original-map PIE: $($report.checks.Count) checks, $($report.failures) failures."
foreach ($action in $report.actions) {
    Write-Output ('{0}: actual {1:F3} cm, endpoint error {2:F4} cm' -f $action.action,$action.distance_cm,$action.endpoint_error_cm)
}
