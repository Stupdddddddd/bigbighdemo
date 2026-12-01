param([string]$Cases='')
$ErrorActionPreference='Stop'
$project=(Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$script=(Join-Path $PSScriptRoot 'validate_user_audio.py').Replace('\','/')
$result=Join-Path $project 'Saved\CodexEnemy\user-audio-validation.json'
if(Test-Path -LiteralPath $result){Remove-Item -LiteralPath $result}
$args=@(('"'+$project+'\bigbighdemo.uproject"'),'/Game/SamuraiEnemy/Maps/L_BorisCombatArena','-RenderOffscreen','-Unattended','-NoSplash','-NoP4','-windowed','-ResX=1280','-ResY=720','-SamuraiEnemyPIEValidate','-SamuraiContactValidate','-SamuraiUserAudioValidate',('-ExecCmds="t.MaxFPS 60,au.DisableAppVolume 1,py exec(__import__(''pathlib'').Path(r'''+$script+''').read_text(encoding=''utf-8-sig''))"'),('-abslog="'+$project+'\Saved\CodexEnemy\user-audio-validation.log"'))
# No -NoSound: event counters increment only when an actual audio voice starts.
# Command-line config override applies only to this fixture's process/cache.
$args+='-AudioMixer'
$args+='-ini:Engine:[Audio]:UnfocusedVolumeMultiplier=1.0'
if($Cases){$args+="-AudioCases=$Cases"}
$p=Start-Process 'D:\unreal\UE_5.8\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe' -ArgumentList $args -PassThru -WindowStyle Hidden
$deadline=[DateTime]::UtcNow.AddMinutes(5)
while(-not $p.WaitForExit(30000)){
    if([DateTime]::UtcNow -gt $deadline){$p.Kill();throw 'User audio fixture timed out'}
}
if(-not(Test-Path -LiteralPath $result)){throw "User audio fixture produced no report: $result"}
$r=Get-Content -LiteralPath $result -Raw|ConvertFrom-Json
if($p.ExitCode -ne 0 -or $r.status -ne 'passed'){throw "User audio fixture failed: $result"}
Write-Output "User combat audio: $($r.cases.Count) scenarios / $($r.checks.Count) checks / $($r.failures) failures"
