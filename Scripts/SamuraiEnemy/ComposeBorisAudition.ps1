# Diagnostic layout only: original rendered PNG frames remain unchanged.
param([switch]$ExtraOnly, [switch]$PresentationOnly)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$projectDir = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$directory = Join-Path $projectDir $(if ($PresentationOnly) {'Saved\CodexEnemy\PresentationAudition'} else {'Saved\CodexEnemy\Audition'})
$report = Get-Content -LiteralPath (Join-Path $directory $(if ($PresentationOnly) {'boris-audition-presentation.json'} elseif ($ExtraOnly) {'boris-audition-extra.json'} else {'boris-audition-preview.json'})) -Raw | ConvertFrom-Json
if ($report.status -ne 'complete') { throw 'A complete rendered audition is required.' }
$font = [System.Drawing.Font]::new('Consolas', 13, [System.Drawing.FontStyle]::Regular, [System.Drawing.GraphicsUnit]::Pixel)
$brush = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::FromArgb(225,235,245))
try {
    foreach ($group in ($report.frames | Group-Object name)) {
        $width = 640; $height = 430; $columns = 3
        $rows = [int][Math]::Ceiling($group.Count / 3.0)
        $bitmap = [System.Drawing.Bitmap]::new($width * $columns, $height * $rows)
        $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
        try {
            $graphics.Clear([System.Drawing.Color]::FromArgb(18,19,24))
            $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $index = 0
            foreach ($frame in $group.Group) {
                $source = [System.Drawing.Image]::FromFile($frame.image)
                try {
                    $x = ($index % $columns) * $width; $y = [Math]::Floor($index / $columns) * $height
                    $scale = [Math]::Min($width / [double]$source.Width, ($height - 52) / [double]$source.Height)
                    $w = [int][Math]::Round($source.Width * $scale); $h = [int][Math]::Round($source.Height * $scale)
                    $graphics.DrawImage($source, [System.Drawing.Rectangle]::new([int]($x + ($width-$w)/2), [int]$y, $w, $h))
                    $graphics.DrawString($group.Name, $font, $brush, [single]($x+10), [single]($y+$height-46))
                    $label = 'actual source {0:F4}s | requested {1:F4}s' -f $frame.actual_source_time, $frame.requested_source_time
                    $graphics.DrawString($label, $font, $brush, [single]($x+10), [single]($y+$height-25))
                } finally { $source.Dispose() }
                $index++
            }
            $destination = Join-Path $directory ($group.Name + '_contact_sheet.png')
            $bitmap.Save($destination, [System.Drawing.Imaging.ImageFormat]::Png)
            Write-Output $destination
        } finally { $graphics.Dispose(); $bitmap.Dispose() }
    }
} finally { $font.Dispose(); $brush.Dispose() }
