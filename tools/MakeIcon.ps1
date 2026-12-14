using namespace System.Drawing
using namespace System.Drawing.Drawing2D
using namespace System.Drawing.Imaging
using namespace System.IO

# Rebuild the executable icon from vector geometry with PowerShell 7 on Windows.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$destination = [Path]::GetFullPath((Join-Path $PSScriptRoot '..\src\GT-Zone.ico'))
$previewPath = [Path]::GetFullPath((Join-Path $PSScriptRoot '..\obj\icon-preview.png'))
[Directory]::CreateDirectory([Path]::GetDirectoryName($previewPath)) | Out-Null

# Match the flat, rounded dark tile of the companion desktop applications.
function New-GTZoneTile {
    $path = [GraphicsPath]::new()
    $path.AddArc(0,0,116,116,180,90)
    $path.AddArc(140,0,116,116,270,90)
    $path.AddArc(140,140,116,116,0,90)
    $path.AddArc(0,140,116,116,90,90)
    $path.CloseFigure()
    return $path
}

function New-GTZoneBitmap([int]$size) {
    $high = [Bitmap]::new(4*$size, 4*$size, [PixelFormat]::Format32bppPArgb)
    $result = [Bitmap]::new($size, $size, [PixelFormat]::Format32bppArgb)
    $g = [Graphics]::FromImage($high)
    $output = [Graphics]::FromImage($result)
    $tile = New-GTZoneTile
    $background = [SolidBrush]::new([ColorTranslator]::FromHtml('#0C111B'))
    $blue = [SolidBrush]::new([ColorTranslator]::FromHtml('#A6C8FF'))
    $glass = [SolidBrush]::new([ColorTranslator]::FromHtml('#101C30'))
    $small = $size -le 28

    # The monitor bezel is a single wrap-around glasses frame. The lower
    # edge rises over the nose bridge; the stand sits just below both lenses.
    $frame = [GraphicsPath]::new([FillMode]::Alternate)
    $frame.AddBezier(57,63, 84,61, 172,61, 199,63)
    $frame.AddBezier(199,63, 216,64, 225,74, 222,92)
    $frame.AddLine(222,92, 215,137)
    $frame.AddBezier(215,137, 212,156, 203,163, 186,163)
    $frame.AddLine(186,163, 158,163)
    $frame.AddBezier(158,163, 144,163, 140,155, 135,146)
    $frame.AddBezier(135,146, 131,139, 125,139, 121,146)
    $frame.AddBezier(121,146, 116,155, 112,163, 98,163)
    $frame.AddLine(98,163, 70,163)
    $frame.AddBezier(70,163, 53,163, 44,156, 41,137)
    $frame.AddLine(41,137, 34,92)
    $frame.AddBezier(34,92, 31,74, 40,64, 57,63)
    $frame.CloseFigure()
    $lenses = [GraphicsPath]::new()
    $lenses.AddBezier(61,77, 50,77, 46,81, 48,93)
    $lenses.AddLine(48,93, 55,135)
    $lenses.AddBezier(55,135, 57,146, 61,149, 72,149)
    $lenses.AddLine(72,149, 96,149)
    $lenses.AddBezier(96,149, 107,149, 108,142, 114,135)
    $lenses.AddBezier(114,135, 120,128, 121,126, 121,115)
    $lenses.AddLine(121,115, 121,91)
    $lenses.AddBezier(121,91, 121,81, 116,77, 107,77)
    $lenses.CloseFigure()
    $right = $lenses.Clone()
    $mirror = [Matrix]::new(-1,0,0,1,256,0)
    $right.Transform($mirror)
    $lenses.AddPath($right, $false)
    $frame.AddPath($lenses, $false)

    # Custom open G and flat-topped T use the same rounded strokes as the stand.
    $letters = [GraphicsPath]::new()
    $letters.AddArc(66,92,40,41,310,-275)
    $letters.AddLine(103,124,103,114)
    $letters.AddLine(103,114,89,114)
    $letters.StartFigure()
    $letters.AddLine(152,94,190,94)
    $letters.StartFigure()
    $letters.AddLine(171,94,171,133)
    $glyph = [Pen]::new([ColorTranslator]::FromHtml('#F4F8FF'), $(if($small){12.5}else{10.5}))
    $glyph.LineJoin = [LineJoin]::Round
    $glyph.StartCap = $glyph.EndCap = [LineCap]::Round
    $stand = [GraphicsPath]::new()
    $stand.AddLine(83,180,173,180)
    $stand.StartFigure()
    $stand.AddLine(128,180,128,201)
    $stand.StartFigure()
    $stand.AddLine(100,201,156,201)
    $foot = [Pen]::new($blue, 12)
    $foot.StartCap = $foot.EndCap = [LineCap]::Round
    try {
        $g.SmoothingMode = [SmoothingMode]::AntiAlias
        $g.PixelOffsetMode = [PixelOffsetMode]::HighQuality
        $g.ScaleTransform($size/64.0, $size/64.0)
        $g.FillPath($background, $tile)
        $g.FillPath($glass,$lenses)
        $g.FillPath($blue,$frame)
        $g.DrawPath($glyph,$letters)
        $g.DrawPath($foot,$stand)
        $output.InterpolationMode = [InterpolationMode]::HighQualityBicubic
        $output.PixelOffsetMode = [PixelOffsetMode]::HighQuality
        $output.DrawImage($high, [Rectangle]::new(0,0,$size,$size))
        return $result
    } finally {
        foreach ($item in @($output,$foot,$stand,$glyph,$letters,$mirror,$right,$lenses,
                            $frame,$glass,$blue,$background,$tile,$g,$high)) {
            $item.Dispose()
        }
    }
}

function ConvertTo-IconFrame([Bitmap]$bitmap) {
    $stream = [MemoryStream]::new()
    $writer = [BinaryWriter]::new($stream)
    $n = $bitmap.Width
    try {
        if ($n -eq 256) {
            $bitmap.Save($stream, [ImageFormat]::Png)
        } else {
            # Traditional 32bpp icon frames include a bottom-up monochrome AND mask.
            $writer.Write([int]40)
            $writer.Write($n)
            $writer.Write([int](2*$n))
            $writer.Write([uint16]1)
            $writer.Write([uint16]32)
            $writer.Write([byte[]]::new(24))
            $maskStride = 4 * [int][Math]::Ceiling($n/32.0)
            $mask = [byte[]]::new($maskStride*$n)
            $line = [byte[]]::new(4*$n)
            $bits = $bitmap.LockBits([Rectangle]::new(0,0,$n,$n), [ImageLockMode]::ReadOnly, [PixelFormat]::Format32bppArgb)
            try {
                for ($i=0; $i -lt $n; ++$i) {
                    $address = [IntPtr]::Add($bits.Scan0, ($n-1-$i)*$bits.Stride)
                    [Runtime.InteropServices.Marshal]::Copy($address, $line, 0, $line.Length)
                    $writer.Write($line)
                    for ($x=0; $x -lt $n; ++$x) {
                        if ($line[4*$x+3] -eq 0) {
                            $index = $i*$maskStride + ($x -shr 3)
                            $mask[$index] = $mask[$index] -bor (128 -shr ($x -band 7))
                        }
                    }
                }
            } finally { $bitmap.UnlockBits($bits) }
            $writer.Write($mask)
        }
        return ,$stream.ToArray()
    } finally { $writer.Dispose() }
}

$sizes = @(16,20,24,28,32,40,48,64,96,128,256)
$frames = foreach ($size in $sizes) {
    $bitmap = New-GTZoneBitmap $size
    try { ConvertTo-IconFrame $bitmap } finally { $bitmap.Dispose() }
}
$ico = [MemoryStream]::new()
$file = [BinaryWriter]::new($ico)
try {
    $file.Write([uint16]0)
    $file.Write([uint16]1)
    $file.Write([uint16]$sizes.Count)
    $offset = 6 + 16*$sizes.Count
    for ($i=0; $i -lt $sizes.Count; ++$i) {
        $side = [byte]($sizes[$i] -band 255)
        $file.Write($side)
        $file.Write($side)
        $file.Write([uint16]0)
        $file.Write([uint16]1)
        $file.Write([uint16]32)
        $file.Write([int]$frames[$i].Length)
        $file.Write([int]$offset)
        $offset += $frames[$i].Length
    }
    foreach ($frame in $frames) { $file.Write([byte[]]$frame) }
    foreach ($size in $sizes) {
        # Some System.Drawing versions interpret ICO's 256px sentinel as 0
        # during nearest-size selection. Decode the embedded PNG directly.
        if ($size -eq 256) {
            $png = [MemoryStream]::new($frames[-1])
            $large = [Bitmap]::new($png)
            try {
                if ($large.Width -ne $size -or $large.Height -ne $size) { throw 'Invalid PNG frame' }
            } finally { $large.Dispose(); $png.Dispose() }
            continue
        }
        $ico.Position = 0
        $icon = [Icon]::new($ico, $size, $size)
        try {
            if ($icon.Width -ne $size -or $icon.Height -ne $size) { throw "Failed to load $size px" }
        } finally { $icon.Dispose() }
    }
    [File]::WriteAllBytes($destination, $ico.ToArray())
    Write-Output "GT-Zone.ico  $($sizes -join ', ') px"
} finally { $file.Dispose() }


# Render preview samples at native resolution on both light and dark surfaces.
$preview = [Bitmap]::new(624,288)
$graphics = [Graphics]::FromImage($preview)
$dark = [SolidBrush]::new([ColorTranslator]::FromHtml('#242B36'))
try {
    $graphics.Clear([ColorTranslator]::FromHtml('#F4F7FA'))
    $graphics.FillRectangle($dark,288,144,336,144)
    $large = New-GTZoneBitmap 256
    try { $graphics.DrawImageUnscaled($large,16,16) } finally { $large.Dispose() }
    $x=307
    foreach ($size in @(96,64,48,28,16)) {
        $sample = New-GTZoneBitmap $size
        try {
            foreach ($y in @(72,216)) {
                $graphics.DrawImageUnscaled($sample,$x,($y-$size/2))
            }
        } finally { $sample.Dispose() }
        $x+=$size+12
    }
    $preview.Save($previewPath,[ImageFormat]::Png)
} finally { $dark.Dispose(); $graphics.Dispose(); $preview.Dispose() }
