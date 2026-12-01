param([string]$Cases='',[switch]$Interactive)
$ErrorActionPreference='Stop'
$project=(Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$script=(Join-Path $PSScriptRoot 'validate_contact_death.py').Replace('\','/')
$result=Join-Path $project 'Saved\CodexEnemy\contact-validation.json'
if(Test-Path -LiteralPath $result){Remove-Item -LiteralPath $result}
$args=@(('"'+$project+'\bigbighdemo.uproject"'),'/Game/SamuraiEnemy/Maps/L_BorisCombatArena','-RenderOffscreen','-Unattended','-NoSplash','-NoP4','-windowed','-ResX=1280','-ResY=720','-SamuraiEnemyPIEValidate','-SamuraiEnemyPIECapture','-SamuraiContactValidate',('-ExecCmds="t.MaxFPS 60,py exec(__import__(''pathlib'').Path(r'''+$script+''').read_text(encoding=''utf-8-sig''))"'),('-abslog="'+$project+'\Saved\CodexEnemy\contact-validation.log"'))
if($Cases){$args+="-ContactCases=$Cases"}
if($Interactive){$args=@($args | Where-Object {$_ -ne '-RenderOffscreen' -and $_ -ne '-Unattended'});$args+='-SamuraiContactUI'}
$p=Start-Process 'D:\unreal\UE_5.8\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe' -ArgumentList $args -PassThru -WindowStyle Hidden
$deadline=[DateTime]::UtcNow.AddMinutes(8)
while(-not $p.WaitForExit(30000)){if([DateTime]::UtcNow -gt $deadline){$p.Kill();throw 'Contact fixture timed out'}}
$r=Get-Content -LiteralPath $result -Raw|ConvertFrom-Json
if($p.ExitCode -ne 0 -or $r.status -ne 'passed'){throw "Contact fixture failed: $result"}
Write-Output "Contact/death: $($r.cases.Count) scenarios / $($r.checks.Count) checks / $($r.failures) failures"
