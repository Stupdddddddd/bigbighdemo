param([string]$Cases='',[ValidateSet(30,60,120)][int]$FrameRate=60)
$ErrorActionPreference='Stop'
$project=(Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$script=(Join-Path $PSScriptRoot 'validate_boris_balance.py').Replace('\','/')
$result=Join-Path $project "Saved\CodexEnemy\boris-balance-validation-$FrameRate.json"
if(Test-Path -LiteralPath $result){Remove-Item -LiteralPath $result}
$args=@(('"'+$project+'\bigbighdemo.uproject"'),'/Game/SamuraiEnemy/Maps/L_BorisCombatArena','-RenderOffscreen','-Unattended','-NoSplash','-NoP4','-NoSound','-windowed','-ResX=1280','-ResY=720','-SamuraiEnemyPIEValidate','-SamuraiEnemyPIECapture','-SamuraiBorisBalanceValidate',"-BalanceFPS=$FrameRate",('-ExecCmds="t.MaxFPS '+$FrameRate+',py exec(__import__(''pathlib'').Path(r'''+$script+''').read_text(encoding=''utf-8-sig''))"'),('-abslog="'+$project+"\Saved\CodexEnemy\boris-balance-validation-$FrameRate.log"+'"'))
if($Cases){$args+="-BalanceCases=$Cases"}
$p=Start-Process 'D:\unreal\UE_5.8\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe' -ArgumentList $args -PassThru -WindowStyle Hidden
$deadline=[DateTime]::UtcNow.AddMinutes(7)
while(-not $p.WaitForExit(30000)){if([DateTime]::UtcNow -gt $deadline){$p.Kill();throw 'Dedicated balance fixture timed out'}}
$r=Get-Content -LiteralPath $result -Raw|ConvertFrom-Json
$archive=Join-Path $project 'Saved\CodexEnemy\BalanceRuns';New-Item -ItemType Directory -Path $archive -Force | Out-Null
Copy-Item -LiteralPath $result -Destination (Join-Path $archive ((Get-Date -Format 'yyyyMMdd-HHmmss-fff')+"-$FrameRate.json"))
if($p.ExitCode -ne 0 -or $r.status -ne 'passed'){throw "Balance fixture failed: $result"}
Write-Output "Balance: $($r.cases.Count) scenarios / $($r.checks.Count) checks / $($r.failures) failures"
