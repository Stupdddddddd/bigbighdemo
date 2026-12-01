param(
    [string]$EngineRoot = 'D:\unreal\UE_5.8\UE_5.8',
    [ValidateSet('Development','Shipping')][string]$Configuration = 'Shipping',
    [string]$ArchiveDirectory = ''
)
$ErrorActionPreference = 'Stop'
$project = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$projectFile = Join-Path $project 'bigbighdemo.uproject'
$runUat = Join-Path $EngineRoot 'Engine\Build\BatchFiles\RunUAT.bat'
if (-not (Test-Path -LiteralPath $runUat)) { throw "RunUAT not found: $runUat" }
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
if (-not $ArchiveDirectory) { $ArchiveDirectory = Join-Path $project "Saved\Packages\Boris-Win64-$Configuration-$stamp" }
$ArchiveDirectory = [IO.Path]::GetFullPath($ArchiveDirectory)
if (Test-Path -LiteralPath $ArchiveDirectory) { throw "Choose a new archive directory: $ArchiveDirectory" }
$logDirectory = Join-Path $project 'Saved\CodexPackage'
$tempDirectory = Join-Path $project 'Saved\PackageTemp'
$cacheDirectory = Join-Path $project 'Saved\PackageDDC'
New-Item -ItemType Directory -Force -Path $logDirectory,$tempDirectory,$cacheDirectory | Out-Null
$log = Join-Path $logDirectory "Boris-Win64-$Configuration-$stamp.log"
$record = Join-Path $logDirectory 'current-run.json'
$oldTemp = [Environment]::GetEnvironmentVariable('TEMP', 'Process')
$oldTmp = [Environment]::GetEnvironmentVariable('TMP', 'Process')
$oldCache = [Environment]::GetEnvironmentVariable('UE-LocalDataCachePath', 'Process')
$buildArgs = @('BuildCookRun', "-project=$projectFile", '-nop4', '-unattended', '-utf8output',
    '-platform=Win64', "-clientconfig=$Configuration", '-UbtArgs=-NoUBA', '-build', '-cook',
    '-map=/Game/SamuraiEnemy/Maps/L_BorisCombatArena',
    '-AdditionalCookerOptions=-SkipZenStore', '-ddc=InstalledNoZenLocalFallback',
    '-stage', '-pak', '-iostore', '-compressed', '-prereqs', '-package', '-archive', '-nodebuginfo',
    "-archivedirectory=$ArchiveDirectory", '-unrealexe=UnrealEditor-Cmd.exe')
@{Archive=$ArchiveDirectory; Log=$log; Configuration=$Configuration; Status='running'} |
    ConvertTo-Json | Set-Content -LiteralPath $record -Encoding utf8
try {
    [Environment]::SetEnvironmentVariable('TEMP', $tempDirectory, 'Process')
    [Environment]::SetEnvironmentVariable('TMP', $tempDirectory, 'Process')
    [Environment]::SetEnvironmentVariable('UE-LocalDataCachePath', $cacheDirectory, 'Process')
    & $runUat @buildArgs *> $log
    $code = $LASTEXITCODE
    if ($code -ne 0) { throw "BuildCookRun failed ($code). See $log" }
    $exe = Join-Path $ArchiveDirectory 'Windows\bigbighdemo.exe'
    if (-not (Test-Path -LiteralPath $exe)) { throw "Package executable missing: $exe" }
    @{Archive=$ArchiveDirectory; Executable=$exe; Log=$log; Configuration=$Configuration; Status='passed'} |
        ConvertTo-Json | Set-Content -LiteralPath $record -Encoding utf8
    Write-Output "Package complete: $exe"
} finally {
    [Environment]::SetEnvironmentVariable('TEMP', $oldTemp, 'Process')
    [Environment]::SetEnvironmentVariable('TMP', $oldTmp, 'Process')
    [Environment]::SetEnvironmentVariable('UE-LocalDataCachePath', $oldCache, 'Process')
}
