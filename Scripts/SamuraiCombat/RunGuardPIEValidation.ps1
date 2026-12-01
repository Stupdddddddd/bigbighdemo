param([string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8',
    [ValidateSet('None','Precision','Ground','Lift','Apex','Descent','Contact','Slam','GroundImpact')][string]$Capture = 'None',
    [switch]$EnableAudio)
$ErrorActionPreference = 'Stop'
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$projectFile = Join-Path $projectDir 'bigbighdemo.uproject'
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$results = Join-Path $projectDir 'Saved\CodexCombat'
$runName = if ($Capture -eq 'None') { 'guard-pie' } else { 'guard-pie-capture-'+$Capture.ToLowerInvariant() }
if ($EnableAudio) { $runName += '-audio' }
$reportPath = Join-Path $results ($runName+'.json')
$scriptFile = (Join-Path $PSScriptRoot 'validate_guard_pie.py').Replace('\','/').Replace("'", "\'")
$scratch = Join-Path $results 'Temp'
New-Item -ItemType Directory -Path $scratch -Force | Out-Null
$env:TEMP = $scratch
$env:TMP = $scratch
if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
$testArgs = @(('"'+$projectFile+'"'), '/Game/Samurai3C/Maps/L_SamuraiMovement', '-RenderOffscreen', '-Unattended', '-NoSplash', '-NoP4',
    '-windowed', '-ResX=1280', '-ResY=720', '-SamuraiGuardPIEValidate',
    ('-ExecCmds="t.MaxFPS 60,py exec(open(r'''+$scriptFile+''').read())"'),
    ('-abslog="'+$results+'\'+$runName+'.log"'))
if ($EnableAudio) { $testArgs += '-SamuraiGuardPIEAudio' } else { $testArgs += '-NoSound' }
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
    $ground = $report.counter_camera_review.projection_windows.ground
    Write-Output ('Ground foreground: hero screen height {0:P1}; actual camera clearance {1:F2}-{2:F2} cm; roll {3:F2} deg; maximum roll rate {4:F2} deg/s.' -f $ground.head_to_feet_screen_height_fraction.mean,$ground.actual_camera_ground_clearance_cm.minimum,$ground.actual_camera_ground_clearance_cm.maximum,$ground.actual_camera_roll_degrees.mean,$report.counter_camera_review.max_measured_roll_rate_deg_s)
    $impact = $report.slam_feedback_review
    Write-Output ('Slam hit-stop samples {0}; real-time duration bracket [{1:F3}, {2:F3}] s; player/target drift {3:F3}/{4:F3} cm; peak effective push-in {5:F2} cm.' -f $impact.hit_stop_samples,$impact.duration_lower_seconds,$impact.duration_upper_seconds,$impact.player_drift_cm,$impact.target_drift_cm,$impact.peak_effective_push_cm)
    $hero = $report.hero_beat_review
    Write-Output ('Hero beat: {0} real launch event; minimum scale {1:F3}; source 0.44-0.72 visible for {2:F3} real seconds; actual/authored damage {3:F1}/{4:F1}.' -f $hero.count,$hero.minimum_scale,$hero.platform_actual_seconds,$hero.actual_damage,$hero.expected_damage)
    $dive = $report.descent_boost_review
    Write-Output ('Descent: {0} earned boost, peak scale {1:F3}; real apex-to-Slam {2:F3} s (baseline {3:F3} s); maximum actual downward speed {4:F1} cm/s; source boost window {5:F3} real seconds.' -f $dive.count,$dive.maximum_scale,$dive.apex_to_first_slam_seconds,$dive.baseline_comparison.apex_to_first_slam_seconds,$dive.peak_real_downward_speed_cm_s,$dive.boost_source_interval_actual_seconds)
    Write-Output ('Camera lock rejected {0} mapped-input batches; fresh look after release moved {1:F3} degrees with no accumulated drift.' -f $report.camera_input_review.blocked_batches,$report.camera_input_review.fresh_look_delta_degrees)
    $prehit = $report.counter_camera_review.last_precontact_sample
    Write-Output ('Pre-contact source {0:F3} s: pitch {1:F2} deg, FOV {2:F2} deg, ground/player height {3:F2}/{4:F2} cm, player-centre distance {5:F2} cm; Recovery camera unlock source {6:F3} s.' -f $prehit.source_time_seconds,$prehit.camera_pitch,$prehit.fov,$prehit.camera_height_above_counter_ground_cm,$prehit.camera_local_cm[2],$prehit.camera_player_centre_distance_cm,$report.camera_input_review.release_source_seconds)
    $groundFeedback=$report.ground_feedback_review
    Write-Output ('Precision handoff {0:F3} real seconds; real ground rebound {1:F2} cm high / {2:F2} cm backward. Audio enabled: {3}; cut play count {4} records actual playback, ground counts remain requests.' -f $report.precision_handoff.holding_to_counter_seconds,$groundFeedback.peak_rebound_cm,$groundFeedback.backward_distance_cm,$report.audio_enabled,$groundFeedback.final_feedback.cut_play_count)
    if (-not $EnableAudio) { Write-Output 'Audible playback checks skipped for NoSound; validated zero actual cut plays and active voices.' }
} else {
    Write-Output ('Independent '+$Capture+' capture: '+($report.captures -join ', '))
    if ($Capture -in @('Ground','Lift','Apex','Descent')) {
        $shot = $report.capture_request_camera_sample
        Write-Output ('{0} request at source {1:F3} s; player-local camera [{2}]; pitch/roll {3:F2}/{4:F2} deg; takeoff-ground clearance {5:F2} cm; hero screen height {6:P1}.' -f $Capture,$shot.source_time_seconds,($shot.camera_local_cm -join ', '),$shot.camera_pitch,$shot.camera_roll,$shot.camera_height_above_counter_ground_cm,$shot.hero_projection.head_to_feet_screen_height_fraction)
        if ($Capture -eq 'Descent') {
            Write-Output ('Pre-hit descent: FOV {0:F2} deg, player-centre distance {1:F2} cm, downward velocity {2:F2} cm/s, dive envelope {3:F3}, slam feedback count {4}.' -f $shot.fov,$shot.camera_player_centre_distance_cm,$shot.velocity[2],$shot.aerial_dive_weight,$shot.slam_feedback_count)
        }
    } elseif ($Capture -eq 'Contact') {
        $shot = $report.capture_request_camera_sample
        Write-Output ('Contact FX request {0:F4} real seconds after the genuine {1:F1}-damage Slam; source {2:F3} s; impact visuals {3}, trail visible {4}, actual cut plays {5}, active combat voices {6}.' -f $report.capture_contact_age_seconds,$report.first_slam_contact.actual_damage,$shot.source_time_seconds,$shot.feedback.impact_count,$shot.feedback.trail_visible,$shot.feedback.cut_play_count,$shot.feedback.combat_active_voice_count)
    } elseif ($Capture -eq 'Slam') {
        $shot = $report.capture_request_camera_sample
        Write-Output ('Slam impact request at source {0:F3} s; hit-stop active {1}; push-in weight {2:F3}; effective distance {3:F2} cm.' -f $shot.source_time_seconds,$shot.slam_hit_stop_active,$shot.slam_push_in_weight,$shot.slam_push_in_effective_distance_cm)
    } elseif ($Capture -eq 'GroundImpact') {
        $shot = $report.capture_request_camera_sample
        Write-Output ('Real floor-impact capture: ground events {0}, rebound peak {1:F2} cm, ground effects {2}, ground sound requests {3}, actual ground AudioComponent playing {4}.' -f $shot.target_ground_impacts,$shot.target_rebound_peak_height,$shot.feedback.ground_impact_count,$shot.feedback.ground_sound_count,$shot.feedback.ground_audio_playing)
    }
}
