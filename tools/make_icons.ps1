# Generates package\Assets\*.png and Conveer.ico from assets\logo.png.
# Run after changing the logo: .\tools\make_icons.ps1
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$root = Split-Path $PSScriptRoot -Parent
$source = Join-Path $root 'assets\logo.png'
$assets = Join-Path $root 'package\Assets'
New-Item -ItemType Directory -Force $assets | Out-Null

function Resize-Bitmap([System.Drawing.Image]$img, [int]$size) {
    $bmp = New-Object System.Drawing.Bitmap $size, $size, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
    $attr = New-Object System.Drawing.Imaging.ImageAttributes
    $attr.SetWrapMode([System.Drawing.Drawing2D.WrapMode]::TileFlipXY)   # no dark fringe at the edges
    $g.DrawImage($img, (New-Object System.Drawing.Rectangle 0, 0, $size, $size), 0, 0, $img.Width, $img.Height, [System.Drawing.GraphicsUnit]::Pixel, $attr)
    $g.Dispose(); $attr.Dispose()
    $bmp
}

# Halve step by step down to just above the target, then do the final resize.
# Bicubic alone skips pixels on big reductions (1024 -> 16) and makes small icons ragged.
function Get-PngBytes([System.Drawing.Image]$logo, [int]$size) {
    $cur = $logo; $owned = $false
    while ($cur.Width -ge $size * 2) {
        $next = Resize-Bitmap $cur ([int]($cur.Width / 2))
        if ($owned) { $cur.Dispose() }
        $cur = $next; $owned = $true
    }
    $bmp = Resize-Bitmap $cur $size
    if ($owned) { $cur.Dispose() }
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    , $ms.ToArray()
}

$logo = [System.Drawing.Image]::FromFile($source)
try {
    foreach ($p in @(@('StoreLogo.png', 50), @('Square44x44Logo.png', 44), @('Square150x150Logo.png', 150))) {
        [System.IO.File]::WriteAllBytes((Join-Path $assets $p[0]), (Get-PngBytes $logo $p[1]))
    }

    # ICO with PNG-compressed entries (supported since Windows Vista).
    $sizes = 16, 20, 24, 32, 40, 48, 64, 256
    $images = foreach ($s in $sizes) { , (Get-PngBytes $logo $s) }
    $ms = New-Object System.IO.MemoryStream
    $w = New-Object System.IO.BinaryWriter $ms
    $w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count)
    $offset = 6 + 16 * $sizes.Count
    for ($i = 0; $i -lt $sizes.Count; $i++) {
        $dim = [byte]($sizes[$i] % 256)   # 0 means 256
        $w.Write($dim); $w.Write($dim); $w.Write([byte]0); $w.Write([byte]0)
        $w.Write([uint16]1); $w.Write([uint16]32)
        $w.Write([uint32]$images[$i].Length); $w.Write([uint32]$offset)
        $offset += $images[$i].Length
    }
    foreach ($img in $images) { $w.Write($img) }
    $w.Flush()
    [System.IO.File]::WriteAllBytes((Join-Path $assets 'Conveer.ico'), $ms.ToArray())
    $w.Dispose()
} finally {
    $logo.Dispose()
}
Write-Host "Icons written to $assets"
