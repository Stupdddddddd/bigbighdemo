param([string]$Cases='', [ValidateSet(30,60,120)][int]$FrameRate=60, [switch]$Capture)
$ErrorActionPreference='Stop'
$project=(Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$script=(Join-Path $PSScriptRoot 'validate_just_finisher_launch.py').Replace('\','/')
$result=Join-Path $project "Saved\CodexEnemy\just-finisher-launch-$FrameRate.json"
if(Test-Path -LiteralPath $result){Remove-Item -LiteralPath $result}
$args=@(('"'+$project+'\bigbighdemo.uproject"'),'/Game/SamuraiEnemy/Maps/L_BorisCombatArena','-RenderOffscreen','-Unattended','-NoSplash','-NoP4','-AudioMixer','-windowed','-ResX=1280','-ResY=720','-SamuraiEnemyPIEValidate','-SamuraiEnemyPIECapture','-SamuraiContactValidate','-SamuraiJustValidate','-SamuraiJustLaunchValidate',"-JustFPS=$FrameRate",'-ini:Engine:[Audio]:UnfocusedVolumeMultiplier=1.0',('-ExecCmds="t.MaxFPS '+$FrameRate+',au.DisableAppVolume 1,py exec(__import__(''pathlib'').Path(r'''+$script+''').read_text(encoding=''utf-8-sig''))"'),('-abslog="'+$project+"\Saved\CodexEnemy\just-finisher-launch-$FrameRate.log"+'"'))
if($Cases){$args+="-JustCases=$Cases"}
if($Capture){$args+='-JustCapture'}
$process=Start-Process 'D:\unreal\UE_5.8\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe' -ArgumentList $args -PassThru -WindowStyle Hidden
$deadline=[DateTime]::UtcNow.AddMinutes(8)
while(-not $process.WaitForExit(30000)){
    if([DateTime]::UtcNow -gt $deadline){$process.Kill();throw 'Just finisher launch fixture timed out'}
}
if(-not(Test-Path -LiteralPath $result)){throw "Just finisher launch fixture produced no report: $result"}
$report=Get-Content -LiteralPath $result -Raw|ConvertFrom-Json
if($process.ExitCode -ne 0 -or $report.status -ne 'passed'){throw "Just finisher launch fixture failed: $result"}
Write-Output "Just finisher launch $FrameRate Hz: $($report.cases.Count) scenarios / $($report.checks.Count) checks / $($report.failures) failures"
