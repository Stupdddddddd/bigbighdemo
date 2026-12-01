param([string[]]$Cases=@('tap','precision','cancel'),[int[]]$FrameRates=@(60))
$ErrorActionPreference='Stop'
$project=(Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$script=(Join-Path $PSScriptRoot 'validate_boris_combo_deflection.py').Replace('\','/')
foreach($fps in $FrameRates){foreach($case in $Cases){
    $result=Join-Path $project "Saved\CodexEnemy\boris-combo-deflection-$case-$fps.json"
    if(Test-Path -LiteralPath $result){Remove-Item -LiteralPath $result}
    $args=@(('"'+$project+'\bigbighdemo.uproject"'),'/Game/SamuraiEnemy/Maps/L_BorisCombatArena','-RenderOffscreen','-Unattended','-NoSplash','-NoP4','-NoSound','-windowed','-ResX=1280','-ResY=720','-SamuraiEnemyPIEValidate','-SamuraiEnemyPIECapture','-SamuraiComboDeflectionValidate',"-ComboCase=$case","-ComboFPS=$fps",('-ExecCmds="t.MaxFPS '+$fps+',py exec(__import__(''pathlib'').Path(r'''+$script+''').read_text(encoding=''utf-8-sig''))"'),('-abslog="'+$project+"\Saved\CodexEnemy\boris-combo-deflection-$case-$fps.log"+'"'))
    $p=Start-Process 'D:\unreal\UE_5.8\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe' -ArgumentList $args -PassThru -WindowStyle Hidden
    $deadline=[DateTime]::UtcNow.AddMinutes(4)
    while(-not $p.WaitForExit(30000)){if([DateTime]::UtcNow -gt $deadline){$p.Kill();throw 'Dedicated combo fixture timed out'}}
    $r=Get-Content -LiteralPath $result -Raw|ConvertFrom-Json
    if($p.ExitCode -ne 0 -or $r.status -ne 'passed'){throw "Combo deflection fixture failed: $result"}
    Write-Output "Combo $case $fps : $($r.checks.Count) checks / $($r.failures) failures"
}}
