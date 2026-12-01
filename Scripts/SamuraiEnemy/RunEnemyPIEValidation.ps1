param(
    [string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8',
    [switch]$Capture,
    [switch]$CaptureImpact,
    [switch]$NavigationLifecycle,
    [switch]$TapParry,
    [switch]$Turning,
    [switch]$Pressure,
    [switch]$BossFSM,
    [switch]$CaptureBossFSM,
    [switch]$RootMotionAI,
    [switch]$CaptureRootMotionAI,
    [switch]$LeapVisibility,
    [switch]$LowGrabImpact,
    [switch]$PounceImpact,
    [switch]$CaptureLowGrabAir,
    [switch]$CaptureLowGrabDown,
    [switch]$RapidGuard,
    [switch]$CaptureStrongHit,
    [switch]$CaptureTapReaction,
    [switch]$EnableAudio
)
$ErrorActionPreference = 'Stop'
if ($Pressure -or $RootMotionAI -or $CaptureRootMotionAI -or $LeapVisibility) {
    throw 'The old immediate-pressure, fixed-burst orbit and forced-signature tests are retired. Use -BossFSM or -CaptureBossFSM for the layered state machine. Physical defense/feedback modes remain available.'
}
if ((@($Capture, $CaptureImpact, $NavigationLifecycle, $TapParry, $Turning, $BossFSM, $CaptureBossFSM, $Pressure, $RootMotionAI, $CaptureRootMotionAI, $LeapVisibility, $LowGrabImpact, $PounceImpact, $CaptureLowGrabAir, $CaptureLowGrabDown, $RapidGuard, $CaptureStrongHit, $CaptureTapReaction) | Where-Object { $_ }).Count -gt 1) { throw 'Run each PIE validation/capture mode separately.' }
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$projectFile = Join-Path $projectDir 'bigbighdemo.uproject'
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$results = Join-Path $projectDir 'Saved\CodexEnemy'
$runName = if ($LeapVisibility) { 'enemy-pie-leap-visibility' } elseif ($CaptureRootMotionAI) { 'enemy-pie-capture-root-motion-ai' } elseif ($RootMotionAI) { 'enemy-pie-root-motion-ai' } elseif ($CaptureTapReaction) { 'enemy-pie-capture-tap-reaction' } elseif ($CaptureStrongHit) { 'enemy-pie-capture-strong-hit' } elseif ($RapidGuard) { 'enemy-pie-rapid-guard' } elseif ($Pressure) { 'enemy-pie-pressure' } elseif ($CaptureImpact) { 'enemy-pie-capture-impact' } elseif ($Turning) { 'enemy-pie-turning' } elseif ($TapParry) { 'enemy-pie-tap-parry' } elseif ($NavigationLifecycle) { 'enemy-pie-navigation' } elseif ($Capture) { 'enemy-pie-capture' } else { 'enemy-pie' }
if ($LowGrabImpact) { $runName = 'enemy-pie-low-grab-impact' }
elseif ($PounceImpact) { $runName = 'enemy-pie-pounce-impact' }
elseif ($CaptureLowGrabAir) { $runName = 'enemy-pie-capture-low-grab-air' }
elseif ($CaptureLowGrabDown) { $runName = 'enemy-pie-capture-low-grab-down' }
elseif ($BossFSM) { $runName = 'enemy-pie-boss-fsm' }
elseif ($CaptureBossFSM) { $runName = 'enemy-pie-capture-boss-fsm' }
$reportPath = Join-Path $results ($runName + '.json')
$scriptFile = (Join-Path $PSScriptRoot 'validate_enemy_pie.py').Replace('\', '/').Replace("'", "\'")
$scratch = Join-Path $results 'Temp'
New-Item -ItemType Directory -Path $scratch -Force | Out-Null
$env:TEMP = $scratch
$env:TMP = $scratch
if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
$testArgs = @(
    ('"' + $projectFile + '"'), '/Game/SamuraiEnemy/Maps/L_BorisCombatArena', '-RenderOffscreen', '-Unattended', '-NoSplash', '-NoP4',
    '-windowed', '-ResX=1280', '-ResY=720', '-SamuraiEnemyPIEValidate',
    ('-ExecCmds="t.MaxFPS 60,py exec(open(r''' + $scriptFile + ''').read())"'),
    ('-abslog="' + $results + '\' + $runName + '.log"')
)
if ($Capture -or $CaptureImpact -or $CaptureStrongHit -or $CaptureTapReaction -or $CaptureRootMotionAI -or $CaptureLowGrabAir -or $CaptureLowGrabDown -or $CaptureBossFSM) { $testArgs += '-SamuraiEnemyPIECapture' }
if ($BossFSM -or $CaptureBossFSM) { $testArgs += '-SamuraiEnemyBossFSM' }
if ($CaptureBossFSM) { $testArgs += '-SamuraiEnemyCaptureBossFSM' }
if ($LowGrabImpact) { $testArgs += '-SamuraiEnemyLowGrabImpact' }
if ($PounceImpact) { $testArgs += '-SamuraiEnemyPounceImpact' }
if ($CaptureLowGrabAir) { $testArgs += '-SamuraiEnemyCaptureLowGrabAir' }
if ($CaptureLowGrabDown) { $testArgs += '-SamuraiEnemyCaptureLowGrabDown' }
if ($CaptureRootMotionAI) { $testArgs += '-SamuraiEnemyCaptureRootMotionAI' }
if ($CaptureTapReaction) { $testArgs += '-SamuraiEnemyCaptureTapReaction' }
if ($CaptureStrongHit) { $testArgs += '-SamuraiEnemyCaptureStrongHit' }
if ($RapidGuard) { $testArgs += '-SamuraiEnemyRapidGuard' }
if ($CaptureImpact) { $testArgs += '-SamuraiEnemyPIECaptureImpact' }
if ($NavigationLifecycle) { $testArgs += '-SamuraiEnemyNavigationLifecycle' }
if ($TapParry) { $testArgs += '-SamuraiEnemyTapParry' }
if ($Turning) { $testArgs += '-SamuraiEnemyTurning' }
if ($Pressure) { $testArgs += '-SamuraiEnemyPressure' }
if ($LeapVisibility) { $testArgs += '-SamuraiEnemyLeapVisibility' }
if ($RootMotionAI -or $CaptureRootMotionAI) { $testArgs += '-SamuraiEnemyRootMotionAI' }
if (-not $EnableAudio) { $testArgs += '-NoSound' }
$process = Start-Process -FilePath $editor -ArgumentList $testArgs -PassThru -WindowStyle Hidden
$deadline = [DateTime]::UtcNow.AddMinutes(4)
while (-not $process.WaitForExit(30000)) {
    if ([DateTime]::UtcNow -gt $deadline) {
        $process.Kill() # Only the dedicated validation process created above.
        throw 'Dedicated enemy PIE validation editor timed out.'
    }
}
if (-not (Test-Path -LiteralPath $reportPath)) { throw 'Enemy PIE report was not written.' }
$report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
if ($process.ExitCode -ne 0 -or $report.status -ne 'passed') {
    throw "Enemy PIE validation failed; inspect $reportPath"
}
Write-Output "Enemy PIE: $($report.checks.Count) checks, $($report.failures) failures."
if ($BossFSM -or $CaptureBossFSM) {
    Write-Output ('Boss FSM: {0} commitments, {1} natural completions, {2} real recovery punishes, {3} completed orbits, tap/re-contact {4}.' -f
        $report.boss_fsm_statistics.starts, $report.boss_fsm_statistics.natural_ends, $report.boss_fsm_statistics.punishes,
        $report.boss_fsm_statistics.completed_orbits, $report.boss_fsm_statistics.tap_then_contact)
    if ($CaptureBossFSM) { Write-Output ('Post-validation real sequence: ' + ($report.captures -join ', ')) }
} elseif ($LowGrabImpact -or $PounceImpact -or $CaptureLowGrabAir -or $CaptureLowGrabDown) {
    $impactLabel = if ($PounceImpact) { 'Pounce' } else { 'LowGrab' }
    Write-Output ($impactLabel + (': {0}; {1} autonomous starts; {2} real knockdowns.' -f $report.low_grab_phase,
        $report.low_grab_statistics.low_grab_starts, $report.low_grab_statistics.knockdowns))
    if ($CaptureLowGrabAir -or $CaptureLowGrabDown) { Write-Output ('Rendered capture: ' + ($report.captures -join ', ')) }
} elseif ($LeapVisibility) {
    Write-Output ('Leap visibility: {0} real LeapSlam starts; first at attack {1}; {2} actual guard edges; {3:F1} cm player travel.' -f
        $report.leap_visibility_statistics.leap_starts, $report.leap_visibility_statistics.first_leap_attack_index,
        $report.leap_visibility_statistics.guard_edges, $report.leap_visibility_statistics.player_travel_cm)
} elseif ($RootMotionAI -or $CaptureRootMotionAI) {
    Write-Output ('Root-motion AI: {0} autonomous starts, {1} completed orbits, {2} real close-pressure interruptions.' -f
        $report.root_motion_ai_statistics.starts, $report.root_motion_ai_statistics.completed_orbits,
        $report.root_motion_ai_statistics.close_pressure_interruptions)
    if ($CaptureRootMotionAI) { Write-Output ('Rendered capture after all behavior checks: ' + ($report.captures -join ', ')) }
} elseif ($RapidGuard) {
    Write-Output ('Rapid guard: {0} protected reuses, {1} input edges, {2} actual health damage.' -f
        $report.rapid_guard_statistics.protected_reuses, $report.rapid_guard_statistics.input_edges,
        $report.rapid_guard_statistics.actual_health_damage)
} elseif ($Pressure) {
    Write-Output ('Pressure: {0} starts, {1} actual contacts; median {2:F3}s; longest ready wait {3:F3}s.' -f
        $report.pressure_statistics.starts, $report.pressure_statistics.actual_contacts,
        $report.pressure_statistics.median_contact_interval_seconds, $report.pressure_statistics.maximum_ready_melee_wait_seconds)
} elseif ($Turning) {
    Write-Output ('Turning: {0} moving frames; average {1:F2} deg/s; stalled {2:P1}; maximum frame step {3:F2} deg.' -f
        $report.turning_statistics.tracking_frames, $report.turning_statistics.average_angular_speed_degrees_per_second,
        $report.turning_statistics.stalled_tracking_fraction, $report.turning_statistics.maximum_yaw_step_degrees)
} elseif ($TapParry) {
    Write-Output ('Tap parries: {0}; contact interval median: {1:F3}s; p90: {2:F3}s.' -f
        $report.tap_contacts.Count, $report.median_contact_interval_seconds, $report.p90_contact_interval_seconds)
} elseif ($NavigationLifecycle) {
    Write-Output ('Escaped, returned home and visually reacquired the moving player. Final target match: ' + $report.final_sample.ai_target_is_player)
} elseif ($Capture -or $CaptureImpact -or $CaptureStrongHit -or $CaptureTapReaction) {
    Write-Output ('Rendered capture: ' + ($report.captures -join ', '))
} else {
    Write-Output ('Autonomous selections: {0}; physical travel: {1:F1} cm; actual blocks: {2}.' -f
        $report.final_sample.ai_selections, $report.maximum_enemy_travel_cm, $report.final_sample.blocks)
}
