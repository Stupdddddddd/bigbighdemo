param([string]$Cases='',[int]$FrameRate=60,[switch]$Capture)
$ErrorActionPreference='Stop'
$project=(Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$script=(Join-Path $PSScriptRoot 'validate_tap_rework.py').Replace('\','/')
$result=Join-Path $project "Saved\CodexEnemy\tap-rework-$FrameRate.json"
if(Test-Path -LiteralPath $result){Remove-Item -LiteralPath $result}
$args=@(('"'+$project+'\bigbighdemo.uproject"'),'/Game/SamuraiEnemy/Maps/L_BorisCombatArena','-RenderOffscreen','-Unattended','-NoSplash','-NoP4','-windowed','-ResX=1280','-ResY=720','-SamuraiEnemyPIEValidate','-SamuraiEnemyPIECapture','-SamuraiTapReworkValidate',"-TapFPS=$FrameRate",('-ExecCmds="t.MaxFPS '+$FrameRate+',py exec(__import__(''pathlib'').Path(r'''+$script+''').read_text(encoding=''utf-8-sig''))"'),('-abslog="'+$project+"\Saved\CodexEnemy\tap-rework-$FrameRate.log"+'"'))
if($Cases){$args+="-TapCases=$Cases"}
if($Capture){$args+='-TapCapture'}
$p=Start-Process 'D:\unreal\UE_5.8\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe' -ArgumentList $args -PassThru -WindowStyle Hidden
$deadline=[DateTime]::UtcNow.AddMinutes(9)
while(-not $p.WaitForExit(30000)){if([DateTime]::UtcNow -gt $deadline){$p.Kill();throw 'Tap rework fixture timed out'}}
$r=Get-Content -LiteralPath $result -Raw|ConvertFrom-Json
if($p.ExitCode -ne 0 -or $r.status -ne 'passed'){throw "Tap rework fixture failed: $result"}
Write-Output "Tap rework $FrameRate : $($r.cases.Count) scenarios / $($r.checks.Count) checks / $($r.failures) failures"
