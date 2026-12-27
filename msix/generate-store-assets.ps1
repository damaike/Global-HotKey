$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$assetsDir = Join-Path $PSScriptRoot 'Assets'
New-Item -ItemType Directory -Force -Path $assetsDir | Out-Null

function New-RoundedRect([float]$x, [float]$y, [float]$w, [float]$h, [float]$r) {
    $d = $r * 2
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $p.AddArc($x, $y, $d, $d, 180, 90)
    $p.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
    $p.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90)
    $p.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
    $p.CloseFigure()
    return $p
}

function Render-LightningIcon([int]$canvasW, [int]$canvasH, [float]$badgeRatio, [string]$outPath) {
    $bmp = New-Object System.Drawing.Bitmap($canvasW, $canvasH, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.Clear([System.Drawing.Color]::Transparent)

    $minDim = [float][Math]::Min($canvasW, $canvasH)
    $badgeSize = $minDim * $badgeRatio
    $bx = ($canvasW - $badgeSize) / 2.0
    $by = ($canvasH - $badgeSize) / 2.0
    $radius = $badgeSize * 0.24

    $rect = New-Object System.Drawing.RectangleF($bx, $by, $badgeSize, $badgeSize)
    $path = New-RoundedRect $bx $by $badgeSize $badgeSize $radius
    $bgTop = [System.Drawing.Color]::FromArgb(59, 130, 246)
    $bgBottom = [System.Drawing.Color]::FromArgb(37, 99, 235)
    $brush = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
        (New-Object System.Drawing.PointF($bx, $by)),
        (New-Object System.Drawing.PointF(($bx + $badgeSize), ($by + $badgeSize))),
        $bgTop, $bgBottom)
    $g.FillPath($brush, $path)

    # Crisp white lightning bolt scaled proportionally to the 32x32 original badge (28x28 inner)
    $scale = $badgeSize / 28.0
    $ox = $bx - (2.0 * $scale)
    $oy = $by - (2.0 * $scale)
    $bolt = [System.Drawing.PointF[]]@(
        (New-Object System.Drawing.PointF(($ox + 18.2 * $scale), ($oy + 6.5 * $scale))),
        (New-Object System.Drawing.PointF(($ox + 10.0 * $scale), ($oy + 17.5 * $scale))),
        (New-Object System.Drawing.PointF(($ox + 15.6 * $scale), ($oy + 17.5 * $scale))),
        (New-Object System.Drawing.PointF(($ox + 13.8 * $scale), ($oy + 25.5 * $scale))),
        (New-Object System.Drawing.PointF(($ox + 22.0 * $scale), ($oy + 14.5 * $scale))),
        (New-Object System.Drawing.PointF(($ox + 16.4 * $scale), ($oy + 14.5 * $scale)))
    )
    $whiteBrush = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::White)
    $g.FillPolygon($whiteBrush, $bolt)

    $bmp.Save($outPath, [System.Drawing.Imaging.ImageFormat]::Png)

    $whiteBrush.Dispose()
    $brush.Dispose()
    $path.Dispose()
    $g.Dispose()
    $bmp.Dispose()
}

Render-LightningIcon 50 50 0.86 (Join-Path $assetsDir 'StoreLogo.png')
Render-LightningIcon 44 44 0.86 (Join-Path $assetsDir 'Square44x44Logo.png')
Render-LightningIcon 24 24 0.90 (Join-Path $assetsDir 'Square44x44Logo.targetsize-24_altform-unplated.png')
Render-LightningIcon 48 48 0.90 (Join-Path $assetsDir 'Square44x44Logo.targetsize-48_altform-unplated.png')
Render-LightningIcon 150 150 0.72 (Join-Path $assetsDir 'Square150x150Logo.png')
Render-LightningIcon 310 150 0.72 (Join-Path $assetsDir 'Wide310x150Logo.png')
Render-LightningIcon 300 300 0.84 (Join-Path $assetsDir 'StoreAppIcon300x300.png')

Write-Host "Generated Store visual assets in $assetsDir" -ForegroundColor Green
