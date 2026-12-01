param([string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8', [switch]$PreviewOnly, [switch]$ExtraOnly, [switch]$PresentationOnly)
$ErrorActionPreference = 'Stop'
if ($ExtraOnly -and $PresentationOnly) { throw 'Choose one dedicated audition set.' }
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$projectFile = Join-Path $projectDir 'bigbighdemo.uproject'
$results = Join-Path $projectDir $(if ($PresentationOnly) { 'Saved\CodexEnemy\PresentationAudition' } else { 'Saved\CodexEnemy\Audition' })
New-Item -ItemType Directory -Path $results -Force | Out-Null
function Wait-AuditionProcess($Process, $ReportPath) {
    $deadline = [DateTime]::UtcNow.AddMinutes(6)
    while (-not $Process.WaitForExit(10000)) {
        if ([DateTime]::UtcNow -gt $deadline) {
            $Process.Kill()
            throw "Dedicated audition timed out: $ReportPath"
        }
    }
    if (-not (Test-Path -LiteralPath $ReportPath)) { throw "Missing audition report: $ReportPath" }
    $report = Get-Content -LiteralPath $ReportPath -Raw | ConvertFrom-Json
    if ($Process.ExitCode -ne 0 -or $report.status -ne 'complete') { throw "Audition failed: $ReportPath" }
}
if (-not $PreviewOnly -and -not $ExtraOnly) {
    $auditArgs = @(('"' + $projectFile + '"'), '-run=pythonscript',
        ('-script="' + (Join-Path $PSScriptRoot 'audition_boris_audit.py') + '"'),
        '-NullRHI', '-NoSound', '-NoP4', '-Unattended', ('-abslog="' + $results + '\audit.log"'))
    if ($PresentationOnly) { $auditArgs += '-SamuraiBorisAuditionPresentation' }
    $audit = Start-Process -FilePath (Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe') -ArgumentList $auditArgs -PassThru -WindowStyle Hidden
    Wait-AuditionProcess $audit (Join-Path $results 'boris-audition-index.json')
    Write-Output 'Read-only full bone audition completed.'
}
$script = (Join-Path $PSScriptRoot 'audition_boris_preview.py').Replace('\', '/').Replace("'", "\'")
$previewArgs = @(('"' + $projectFile + '"'), '/Game/SamuraiEnemy/Maps/L_BorisCombatArena',
    '-RenderOffscreen', '-windowed', '-ResX=1600', '-ResY=1000', '-NoSound', '-NoP4', '-NoSplash', '-Unattended',
    '-SamuraiBorisAudition', '-SamuraiEnemyPIEValidate', '-SamuraiEnemyPIECapture',
    ('-ExecCmds="t.MaxFPS 60,py exec(open(r''' + $script + ''').read())"'), ('-abslog="' + $results + $(if ($ExtraOnly) {'\preview-extra.log"'} else {'\preview.log"'})))
if ($ExtraOnly) { $previewArgs += '-SamuraiBorisAuditionExtra' }
if ($PresentationOnly) { $previewArgs += '-SamuraiBorisAuditionPresentation' }
$preview = Start-Process -FilePath (Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe') -ArgumentList $previewArgs -PassThru -WindowStyle Hidden
Wait-AuditionProcess $preview (Join-Path $results $(if ($PresentationOnly) {'boris-audition-presentation.json'} elseif ($ExtraOnly) {'boris-audition-extra.json'} else {'boris-audition-preview.json'}))
Write-Output "Rendered source audition completed; original PNG frames and recorded source times: $results"
& (Join-Path $PSScriptRoot 'ComposeBorisAudition.ps1') -ExtraOnly:$ExtraOnly -PresentationOnly:$PresentationOnly
