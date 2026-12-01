param(
    [string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8',
    [ValidateSet('All','Guard','Attack','Retreat','Orbit')][string]$Case = 'All'
)
$ErrorActionPreference = 'Stop'
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$projectFile = Join-Path $projectDir 'bigbighdemo.uproject'
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$results = Join-Path $projectDir 'Saved\CodexEnemy'
$scriptFile = (Join-Path $PSScriptRoot 'validate_boris_responses.py').Replace('\', '/').Replace("'", "\'")
$scratch = Join-Path $results 'Temp'
New-Item -ItemType Directory -Path $scratch -Force | Out-Null
$env:TEMP = $scratch
$env:TMP = $scratch
$cases = if ($Case -eq 'All') { @('Guard', 'Attack', 'Retreat', 'Orbit') } else { @($Case) }
$reports = @()
foreach ($testCase in $cases) {
    $caseName = $testCase.ToLowerInvariant()
    $runName = 'boris-responses-' + $caseName
    $reportPath = Join-Path $results ($runName + '.json')
    if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
    $testArgs = @(
        ('"' + $projectFile + '"'), '/Game/SamuraiEnemy/Maps/L_BorisCombatArena',
        '-RenderOffscreen', '-Unattended', '-NoSplash', '-NoP4', '-NoSound', '-windowed', '-ResX=1280', '-ResY=720',
        '-SamuraiEnemyPIEValidate', '-SamuraiBorisResponses', ('-SamuraiBorisResponseCase=' + $caseName),
        ('-ExecCmds="t.MaxFPS 60,py exec(__import__(''pathlib'').Path(r''' + $scriptFile + ''').read_text(encoding=''utf-8-sig''))"'),
        ('-abslog="' + (Join-Path $results ($runName + '.log')) + '"')
    )
    $process = Start-Process -FilePath $editor -ArgumentList $testArgs -PassThru -WindowStyle Hidden
    $deadline = [DateTime]::UtcNow.AddMinutes(4)
    while (-not $process.WaitForExit(30000)) {
        if ([DateTime]::UtcNow -gt $deadline) {
            $process.Kill() # Only this runner's dedicated editor process.
            throw "Boris $testCase response PIE timed out; inspect its dedicated log."
        }
    }
    if (-not (Test-Path -LiteralPath $reportPath)) { throw "Missing response report: $reportPath" }
    $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    if ($process.ExitCode -ne 0 -or $report.status -ne 'passed') { throw "Boris $testCase response validation failed; inspect $reportPath" }
    $reports += $report
    Write-Output ("Boris {0}: {1} checks, {2} failures. Actual outcomes: {3}" -f $testCase, $report.checks.Count, $report.failures, ($report.actual_outcomes -join ', '))
}
if ($Case -eq 'All') {
    # Fresh processes share authored defaults; only their mapped player behavior differs.
    # Compare observed actions, not random-count or diagnostic-counter differences.
    $guard = @($reports | Where-Object { $_.case -eq 'guard' })[0]
    $attack = @($reports | Where-Object { $_.case -eq 'attack' })[0]
    $retreat = @($reports | Where-Object { $_.case -eq 'retreat' })[0]
    $orbit = @($reports | Where-Object { $_.case -eq 'orbit' })[0]
    $compared = @($guard.actual_outcomes) -contains 'guard_finisher'
    $compared = $compared -and (@($attack.actual_outcomes | Where-Object { $_ -like 'attack_*' }).Count -gt 0)
    $compared = $compared -and (@($retreat.actual_outcomes | Where-Object { $_ -like 'retreat_*' }).Count -gt 0)
    if (-not $compared) { throw 'Actual response A/B outcomes did not distinguish guard, attack and retreat.' }
    if (-not (@($orbit.actual_outcomes) -contains 'long_orbit') -or $orbit.statistics.completed_long_orbits -lt 1) {
        throw 'The independent real-spacing case did not complete a long orbit with the original movement thresholds.'
    }
    $summary = [ordered]@{
        status = 'passed'; cases = @($reports | ForEach-Object { [ordered]@{ case = $_.case; checks = $_.checks.Count; actual_outcomes = $_.actual_outcomes; statistics = $_.statistics } })
        checks = ($reports | ForEach-Object { $_.checks.Count } | Measure-Object -Sum).Sum
        comparison = 'Fresh authored PIE cases differ in real player behavior and actual boss commits/navigation; no AI/state/health/asset edits.'
    }
    $summary | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $results 'boris-responses-summary.json') -Encoding utf8
    Write-Output 'Guard/Attack/Retreat A/B and independent long Orbit: actual actions and movement verified in four authored PIE cases.'
}
