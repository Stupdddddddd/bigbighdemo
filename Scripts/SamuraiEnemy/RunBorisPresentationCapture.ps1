param(
    [string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8',
    [ValidateSet('All','Pounce','Heavy','Leap')][string]$Case = 'All'
)
$ErrorActionPreference = 'Stop'
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$projectFile = Join-Path $projectDir 'bigbighdemo.uproject'
$editor = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$results = Join-Path $projectDir 'Saved\CodexEnemy'
$script = (Join-Path $PSScriptRoot 'capture_boris_presentation.py').Replace('\', '/').Replace("'", "\'")
$scratch = Join-Path $results 'Temp'
New-Item -ItemType Directory -Path $scratch -Force | Out-Null
$env:TEMP = $scratch
$env:TMP = $scratch
$cases = if ($Case -eq 'All') { @('Pounce','Heavy','Leap') } else { @($Case) }
foreach ($testCase in $cases) {
    $caseName = $testCase.ToLowerInvariant()
    $runName = 'boris-presentation-' + $caseName
    $reportPath = Join-Path $results ($runName + '.json')
    if (Test-Path -LiteralPath $reportPath) { Remove-Item -LiteralPath $reportPath }
    $testArgs = @(
        ('"' + $projectFile + '"'), '/Game/SamuraiEnemy/Maps/L_BorisCombatArena',
        '-RenderOffscreen', '-Unattended', '-NoSplash', '-NoP4', '-NoSound', '-windowed', '-ResX=1280', '-ResY=720',
        '-SamuraiEnemyPIEValidate', '-SamuraiEnemyPIECapture', '-SamuraiBorisPresentation', ('-SamuraiBorisPresentationCase=' + $caseName),
        ('-ExecCmds="t.MaxFPS 60,py exec(__import__(''pathlib'').Path(r''' + $script + ''').read_text(encoding=''utf-8-sig''))"'),
        ('-abslog="' + (Join-Path $results ($runName + '.log')) + '"')
    )
    $process = Start-Process -FilePath $editor -ArgumentList $testArgs -PassThru -WindowStyle Hidden
    $deadline = [DateTime]::UtcNow.AddMinutes(4)
    while (-not $process.WaitForExit(30000)) {
        if ([DateTime]::UtcNow -gt $deadline) {
            $process.Kill() # Only this capture's dedicated editor.
            throw "Boris $testCase visual capture timed out."
        }
    }
    if (-not (Test-Path -LiteralPath $reportPath)) { throw "Missing capture report: $reportPath" }
    $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    if ($process.ExitCode -ne 0 -or $report.status -ne 'passed') { throw "Boris $testCase visual capture failed; inspect $reportPath" }
    Write-Output ("Boris {0} visual capture: {1} checks, {2} failures. Images: {3}" -f $testCase, $report.checks.Count, $report.failures, ($report.captures -join ', '))
}
