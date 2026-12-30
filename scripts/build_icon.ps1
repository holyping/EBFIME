param(
    [string]$AssetsDir = (Join-Path (Split-Path -Parent $PSScriptRoot) "assets")
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

if (-not (Test-Path $AssetsDir)) {
    New-Item -ItemType Directory -Force -Path $AssetsDir | Out-Null
}

function Write-IcoFromFrames([string]$outPath, $images) {
    $fs = [System.IO.File]::Create($outPath)
    $bw = New-Object System.IO.BinaryWriter($fs)
    try {
        # ICONDIR header: reserved(0), type(1=icon), count
        $bw.Write([uint16]0)
        $bw.Write([uint16]1)
        $bw.Write([uint16]$images.Count)

        $offset = 6 + (16 * $images.Count)
        foreach ($img in $images) {
            $sz = [int]$img[0]
            $data = [byte[]]$img[1]
            $dim = if ($sz -ge 256) { [byte]0 } else { [byte]$sz }
            $bw.Write($dim)                 # Width
            $bw.Write($dim)                 # Height
            $bw.Write([byte]0)              # ColorCount
            $bw.Write([byte]0)              # Reserved
            $bw.Write([uint16]1)            # Planes
            $bw.Write([uint16]32)           # BitCount
            $bw.Write([uint32]$data.Length) # BytesInRes
            $bw.Write([uint32]$offset)      # ImageOffset
            $offset += $data.Length
        }

        foreach ($img in $images) {
            $data = [byte[]]$img[1]
            $bw.Write($data)
        }
    } finally {
        $bw.Dispose()
        $fs.Dispose()
    }
}

function Render-MainIconPng([int]$size) {
    $bmp = New-Object System.Drawing.Bitmap($size, $size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    try {
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
        $g.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality

        $s = [float]$size / 16.0

        # Background: linearGradient from (0,0) #E6E6E6 to (0,7.5) #ABABAB (clamped below 7.5)
        $topBg = [System.Drawing.Color]::FromArgb(255, 0xE6, 0xE6, 0xE6)
        $botBg = [System.Drawing.Color]::FromArgb(255, 0xAB, 0xAB, 0xAB)
        $g.Clear($botBg)
        $gradRect = New-Object System.Drawing.RectangleF(0, 0, [float]$size, (7.5 * $s))
        $gradBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
            (New-Object System.Drawing.PointF(0, 0)),
            (New-Object System.Drawing.PointF(0, (7.5 * $s))),
            $topBg,
            $botBg
        )
        $g.FillRectangle($gradBrush, $gradRect)
        $gradBrush.Dispose()

        # Left red polygon: M0 0 L8 7.5 V16 H0 Z (#FF0000)
        $redPts = @(
            (New-Object System.Drawing.PointF(0, 0)),
            (New-Object System.Drawing.PointF((8.0 * $s), (7.5 * $s))),
            (New-Object System.Drawing.PointF((8.0 * $s), [float]$size)),
            (New-Object System.Drawing.PointF(0, [float]$size))
        )
        $redBrush = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 0xFF, 0x00, 0x00))
        $g.FillPolygon($redBrush, $redPts)
        $redBrush.Dispose()

        # Right green polygon: M16 0 V16 H8 V7.5 Z (#008000)
        $greenPts = @(
            (New-Object System.Drawing.PointF([float]$size, 0)),
            (New-Object System.Drawing.PointF([float]$size, [float]$size)),
            (New-Object System.Drawing.PointF((8.0 * $s), [float]$size)),
            (New-Object System.Drawing.PointF((8.0 * $s), (7.5 * $s)))
        )
        $greenBrush = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 0x00, 0x80, 0x00))
        $g.FillPolygon($greenBrush, $greenPts)
        $greenBrush.Dispose()

        # Semi-transparent white Y line
        $penColor = [System.Drawing.Color]::FromArgb(140, 255, 255, 255)
        $penWidth = [float](0.6 * $s)
        $pen = New-Object System.Drawing.Pen($penColor, $penWidth)
        $pen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Miter
        $g.DrawLines($pen, @(
            (New-Object System.Drawing.PointF(0, 0)),
            (New-Object System.Drawing.PointF((8.0 * $s), (7.5 * $s))),
            (New-Object System.Drawing.PointF([float]$size, 0))
        ))
        $g.DrawLine($pen, (8.0 * $s), (7.5 * $s), (8.0 * $s), [float]$size)
        $pen.Dispose()

        $ms = New-Object System.IO.MemoryStream
        $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
        return ,$ms.ToArray()
    } finally {
        $g.Dispose()
        $bmp.Dispose()
    }
}

function Render-GlyphIconPng([string]$glyph, [int]$size) {
    $bmp = New-Object System.Drawing.Bitmap($size, $size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    try {
        $g.Clear([System.Drawing.Color]::Transparent)
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit

        $fontSize = [float]($size * 0.72)
        $font = New-Object System.Drawing.Font("Microsoft YaHei UI", $fontSize, [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
        $brush = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 255, 255, 255))
        $sf = New-Object System.Drawing.StringFormat
        $sf.Alignment = [System.Drawing.StringAlignment]::Center
        $sf.LineAlignment = [System.Drawing.StringAlignment]::Center

        $rect = New-Object System.Drawing.RectangleF(0, 0, [float]$size, [float]$size)
        $g.DrawString($glyph, $font, $brush, $rect, $sf)

        $sf.Dispose()
        $brush.Dispose()
        $font.Dispose()

        $ms = New-Object System.IO.MemoryStream
        $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
        return ,$ms.ToArray()
    } finally {
        $g.Dispose()
        $bmp.Dispose()
    }
}

# 1. Main app/IME icon
$mainSizes = @(16, 24, 32, 48, 64, 256)
$mainImages = @()
foreach ($sz in $mainSizes) {
    $mainImages += ,@($sz, (Render-MainIconPng $sz))
}
$mainOut = Join-Path $AssetsDir "ebfime.ico"
Write-IcoFromFrames $mainOut $mainImages
Write-Host "Generated $mainOut"

# 2. Taskbar 中 / 英 mode icons (transparent white glyph for TF_LBI_STYLE_TEXTCOLORICON)
$modeSizes = @(16, 20, 24, 32, 48, 64)
foreach ($entry in @(@("mode_cn.ico", "中"), @("mode_en.ico", "英"))) {
    $name = $entry[0]
    $glyph = $entry[1]
    $imgs = @()
    foreach ($sz in $modeSizes) {
        $imgs += ,@($sz, (Render-GlyphIconPng $glyph $sz))
    }
    $out = Join-Path $AssetsDir $name
    Write-IcoFromFrames $out $imgs
    Write-Host "Generated $out ($glyph)"
}
