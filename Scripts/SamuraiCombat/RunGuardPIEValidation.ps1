param([string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8',
    [ValidateSet('None','Precision','Lift','Apex','Slam')][string]$Capture = 'None')
$ErrorActionPreference = 'Stop'
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$projectFile = Join-Path $projectDir 'bigbighdemo.uproject'
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$results = Join-Path $projectDir 'Saved\CodexCombat'
$runName = if ($Capture -eq 'None') { 'guard-pie' } else { 'guard-pie-capture-'+$Capture.ToLowerInvariant() }
$reportPath = Join-Path $results ($runName+'.json')
$scriptFile = (Join-Path $PSScriptRoot 'validate_guard_pie.py').Replace('\','/').Replace("'", "\'")
$scratch = Join-Path $results 'Temp'
New-Item -ItemType Directory -Path $scratch -Force | Out-Null
$env:TEMP = $scratch
$env:TMP = $scratch
if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
$testArgs = @(('"'+$projectFile+'"'), '-RenderOffscreen', '-Unattended', '-NoSplash', '-NoP4', '-NoSound',
    '-windowed', '-ResX=1280', '-ResY=720', '-SamuraiGuardPIEValidate',
    ('-ExecCmds="t.MaxFPS 60,py exec(open(r'''+$scriptFile+''').read())"'),
    ('-abslog="'+$results+'\'+$runName+'.log"'))
if ($Capture -ne 'None') { $testArgs += '-SamuraiGuardPIECapture='+$Capture.ToLowerInvariant() }
$process = Start-Process -FilePath $editor -ArgumentList $testArgs -PassThru -WindowStyle Hidden
$deadline = [DateTime]::UtcNow.AddMinutes(4)
while (-not $process.WaitForExit(30000)) {
    if ([DateTime]::UtcNow -gt $deadline) {
        $process.Kill() # Only the dedicated process launched above.
        throw 'Dedicated guard PIE validation editor timed out.'
    }
}
if (-not (Test-Path -LiteralPath $reportPath)) { throw 'Guard PIE report was not written.' }
$report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
if ($process.ExitCode -ne 0 -or $report.status -ne 'passed') { throw "Guard PIE validation failed; inspect $reportPath" }
Write-Output "Original-map guard PIE: $($report.checks.Count) checks, $($report.failures) failures."
if ($Capture -eq 'None') {
    Write-Output ('Counter capsule travel {0:F2} cm; jump height {1:F2} cm; protected input batches {2}.' -f $report.counter_distance_cm,$report.max_counter_root_z_cm,$report.protected_spam_batches)
    Write-Output ('Camera lift samples {0}; maximum measured angular speed {1:F2} deg/s; capsule-relative camera speed {2:F2} cm/s (visual-review metric).' -f $report.counter_camera_review.lift_samples.Count,$report.counter_camera_review.max_measured_angular_speed_deg_s,$report.counter_camera_review.max_measured_capsule_relative_speed_cm_s)
    $impact = $report.slam_feedback_review
    Write-Output ('Slam hit-stop samples {0}; real-time duration bracket [{1:F3}, {2:F3}] s; player/target drift {3:F3}/{4:F3} cm; peak effective push-in {5:F2} cm.' -f $impact.hit_stop_samples,$impact.duration_lower_seconds,$impact.duration_upper_seconds,$impact.player_drift_cm,$impact.target_drift_cm,$impact.peak_effective_push_cm)
} else {
    Write-Output ('Independent '+$Capture+' capture: '+($report.captures -join ', '))
    if ($Capture -eq 'Lift') {
        $shot = $report.capture_request_camera_sample
        Write-Output ('Lift request at source {0:F3} s; player-local camera [{1}]; pitch {2:F2} deg; takeoff-ground clearance {3:F2} cm.' -f $shot.source_time_seconds,($shot.camera_local_cm -join ', '),$shot.camera_pitch,$shot.camera_height_above_counter_ground_cm)
    } elseif ($Capture -eq 'Slam') {
        $shot = $report.capture_request_camera_sample
        Write-Output ('Slam impact request at source {0:F3} s; hit-stop active {1}; push-in weight {2:F3}; effective distance {3:F2} cm.' -f $shot.source_time_seconds,$shot.slam_hit_stop_active,$shot.slam_push_in_weight,$shot.slam_push_in_effective_distance_cm)
    }
}
