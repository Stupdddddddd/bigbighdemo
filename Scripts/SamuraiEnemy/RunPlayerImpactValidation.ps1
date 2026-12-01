param([string]$Cases='',[ValidateSet(30,60,120)][int]$FrameRate=60,[switch]$Sound)
$ErrorActionPreference='Stop'
$project=(Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$script=(Join-Path $PSScriptRoot 'validate_player_impact.py').Replace('\','/')
$result=Join-Path $project 'Saved\CodexEnemy\player-impact-validation.json'
if(Test-Path -LiteralPath $result){Remove-Item -LiteralPath $result}
$args=@(('"'+$project+'\bigbighdemo.uproject"'),'/Game/SamuraiEnemy/Maps/L_BorisCombatArena','-RenderOffscreen','-Unattended','-NoSplash','-NoP4','-NoSound','-windowed','-ResX=1280','-ResY=720','-SamuraiEnemyPIEValidate','-SamuraiEnemyPIECapture','-SamuraiPlayerImpactValidate',('-ExecCmds="t.MaxFPS 60,py exec(__import__(''pathlib'').Path(r'''+$script+''').read_text(encoding=''utf-8-sig''))"'),('-abslog="'+$project+'\Saved\CodexEnemy\player-impact-validation.log"'))
if($Cases){$args+="-ImpactCases=$Cases"}
if($Sound){$args=$args | Where-Object { $_ -ne '-NoSound' };$args+='-SamuraiImpactAudioValidate'}
$args=$args | ForEach-Object { $_.Replace('t.MaxFPS 60',"t.MaxFPS $FrameRate") }
$p=Start-Process 'D:\unreal\UE_5.8\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe' -ArgumentList $args -PassThru -WindowStyle Hidden
$deadline=[DateTime]::UtcNow.AddMinutes(7)
while(-not $p.WaitForExit(30000)){if([DateTime]::UtcNow -gt $deadline){$p.Kill();throw 'Dedicated player impact fixture timed out'}}
$r=Get-Content -LiteralPath $result -Raw|ConvertFrom-Json
$archive=Join-Path $project 'Saved\CodexEnemy\PlayerImpactRuns'
New-Item -ItemType Directory -Path $archive -Force | Out-Null
Copy-Item -LiteralPath $result -Destination (Join-Path $archive ((Get-Date -Format 'yyyyMMdd-HHmmss-fff')+"-$FrameRate.json"))
if($p.ExitCode -ne 0 -or $r.status -ne 'passed'){throw "Player impact fixture failed: $result"}
Write-Output "Player impact: $($r.cases.Count) scenarios / $($r.checks.Count) checks / $($r.failures) failures"
