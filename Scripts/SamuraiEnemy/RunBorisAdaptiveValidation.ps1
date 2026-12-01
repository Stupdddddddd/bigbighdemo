param([ValidateSet('Close','Retreat','Showcase')][string]$Case='Close',[switch]$Capture)
$ErrorActionPreference='Stop'
$project=(Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$name='boris-adaptive-'+$Case.ToLower()+$(if($Capture){'-capture'}else{''})
$result=Join-Path $project ('Saved\CodexEnemy\'+$name+'.json')
if(Test-Path -LiteralPath $result){Remove-Item -LiteralPath $result}
$script=(Join-Path $PSScriptRoot 'validate_boris_adaptive.py').Replace('\','/')
$args=@(('"'+$project+'\bigbighdemo.uproject"'),'/Game/SamuraiEnemy/Maps/L_BorisCombatArena','-RenderOffscreen','-Unattended','-NoSplash','-NoP4','-NoSound','-windowed','-ResX=1280','-ResY=720','-SamuraiEnemyPIEValidate','-SamuraiBorisAdaptive',('-AdaptiveCase='+$Case.ToLower()),('-ExecCmds="t.MaxFPS 60,py exec(__import__(''pathlib'').Path(r'''+$script+''').read_text(encoding=''utf-8-sig''))"'),('-abslog="'+$project+'\Saved\CodexEnemy\'+$name+'.log"'))
if($Capture){$args+='-SamuraiEnemyPIECapture'}
$p=Start-Process 'D:\unreal\UE_5.8\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe' -ArgumentList $args -PassThru -WindowStyle Hidden
$deadline=[DateTime]::UtcNow.AddMinutes(4)
while(-not $p.WaitForExit(30000)){if([DateTime]::UtcNow -gt $deadline){$p.Kill();throw 'Dedicated adaptive validation timed out'}}
$r=Get-Content -LiteralPath $result -Raw|ConvertFrom-Json
if($p.ExitCode -ne 0 -or $r.status -ne 'passed'){throw "Adaptive validation failed: $result"}
Write-Output "$Case : $($r.checks.Count) checks / $($r.failures) failures"
