# Draws res\kokodir.ico: a yellow folder filling its square, like Windows' own, standing open with two sheets of paper
# in it, a red bookmark ribbon hanging over its front from above the top edge, and Kokodir's mark on the ribbon: a
# white K, a stem with two arms from its middle. Every shape is drawn here from numbers on a 256 grid, nothing is
# taken from another icon. There is a picture for every size Windows asks for at 100 to 200% scaling. The sizes up to
# 64 are drawn eight times larger and shrunk, each straight edge first moved onto a whole pixel so that it comes out
# solid, and a detail starts at the size that can show it: the second sheet at 32, the shading at 40 and 48, the
# writing on the paper at 64. The K is a letter from 40 up, is set pixel by pixel at 32 and 24, and is left out at 20
# and 16, where the ribbon alone marks the folder. 16 to 32 are stored as plain bitmaps (the title bar and Explorer's
# lists use them most), 40 to 256 PNG-compressed, which Windows reads: about 40 KB in all.
Add-Type -AssemblyName System.Drawing
function Color($html, $alpha = 255) { $c = [System.Drawing.ColorTranslator]::FromHtml($html); [System.Drawing.Color]::FromArgb($alpha, $c) }
function Brush($html, $alpha = 255) { New-Object System.Drawing.SolidBrush (Color $html $alpha) }
function Shade($y, $h, $top, $bottom, $a0 = 255, $a1 = 255) {   # a brush running from $top at $y to $bottom at $y + $h
    New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.RectangleF 0, ([float]$y), 256, ([float]$h)), (Color $top $a0), (Color $bottom $a1), ([float]90)
}
function Across($x, $y, $w, $h, $c0, $c1, $angle) {   # one running over a box in any direction; a unit wider, or its ends wrap
    New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.RectangleF ([float]($x - 1)), ([float]($y - 1)), ([float]($w + 2)), ([float]($h + 2))), $c0, $c1, ([float]$angle)
}
function Pen($brush, $width) { $p = New-Object System.Drawing.Pen $brush, ([float]$width); $p.LineJoin = 'Round'; $p.StartCap = 'Round'; $p.EndCap = 'Round'; $p }
# One pixel of the size being drawn, on the 256 grid (0 above 64); S moves a coordinate onto a whole pixel, and Thick
# is a line's thickness: so much on the grid, but a whole pixel at least.
$script:unit = 0
function S($c) { if ($script:unit) { [Math]::Floor($c / $script:unit + 0.5) * $script:unit } else { $c } }
function Thick($t) { [Math]::Max($script:unit, $t) }
function Box($g, $brush, $x, $y, $w, $h) { $g.FillRectangle($brush, [float]$x, [float]$y, [float]$w, [float]$h) }
function RoundRect($x, $y, $w, $h, $r) {
    $x0 = S $x; $y0 = S $y; $x1 = S ($x + $w); $y1 = S ($y + $h); $r = [Math]::Max((S $r), 1)
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $p.AddArc([float]$x0, [float]$y0, [float](2 * $r), [float](2 * $r), 180, 90); $p.AddArc([float]($x1 - 2 * $r), [float]$y0, [float](2 * $r), [float](2 * $r), 270, 90)
    $p.AddArc([float]($x1 - 2 * $r), [float]($y1 - 2 * $r), [float](2 * $r), [float](2 * $r), 0, 90); $p.AddArc([float]$x0, [float]($y1 - 2 * $r), [float](2 * $r), [float](2 * $r), 90, 90)
    $p.CloseFigure()
    return $p
}
# The folder's back with its tab: a rounded box from ($x0,$top) to ($x1,$bottom) rising to $tabTop over the first
# $tabW of its width, the tab's right side sloping down over $slope.
function Back($x0, $tabTop, $top, $x1, $bottom, $tabW, $slope, $r) {
    $x0 = S $x0; $tabTop = S $tabTop; $top = S $top; $x1 = S $x1; $bottom = S $bottom; $tabW = S $tabW; $slope = S $slope; $r = [Math]::Max((S $r), 1)
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $p.AddArc([float]$x0, [float]$tabTop, [float](2 * $r), [float](2 * $r), 180, 90)
    $p.AddLine([float]($x0 + $r), [float]$tabTop, [float]($x0 + $tabW), [float]$tabTop)
    $p.AddLine([float]($x0 + $tabW), [float]$tabTop, [float]($x0 + $tabW + $slope), [float]$top)
    $p.AddLine([float]($x0 + $tabW + $slope), [float]$top, [float]($x1 - $r), [float]$top)
    $p.AddArc([float]($x1 - 2 * $r), [float]$top, [float](2 * $r), [float](2 * $r), 270, 90)
    $p.AddArc([float]($x1 - 2 * $r), [float]($bottom - 2 * $r), [float](2 * $r), [float](2 * $r), 0, 90)
    $p.AddArc([float]$x0, [float]($bottom - 2 * $r), [float](2 * $r), [float](2 * $r), 90, 90)
    $p.CloseFigure()
    return $p
}
function Shadow($g, $path, $dx, $dy, $alpha) {
    $g.TranslateTransform((S $dx), (S $dy)); $g.FillPath((Brush '#7A4A00' $alpha), $path); $g.TranslateTransform(-(S $dx), -(S $dy))
}
# The ribbon hangs from ($x,$y), its end cut in a V, over a soft shadow. From 48 px its left side is lighter and its
# right side darker, and so is the part that stands above the folder's back, down to $edge. Returns its sides.
function Ribbon($g, $size, $x, $y, $w, $h, $edge) {
    $x0 = S $x; $y0 = S $y; $x1 = S ($x + $w); $y1 = S ($y + $h); $v = S (($x1 - $x0) * 0.45)
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $p.AddLines([System.Drawing.PointF[]]@((New-Object System.Drawing.PointF $x0, $y0), (New-Object System.Drawing.PointF $x1, $y0), (New-Object System.Drawing.PointF $x1, $y1), (New-Object System.Drawing.PointF (($x0 + $x1) / 2), ($y1 - $v)), (New-Object System.Drawing.PointF $x0, $y1)))
    $p.CloseFigure()
    if ($size -gt 32) { Shadow $g $p 4 6 30; Shadow $g $p 1 3 36 } else { Shadow $g $p 0 4 50 }
    $g.FillPath((Shade $y0 ($y1 - $y0) '#E0526E' '#C8375A'), $p)
    if ($size -ge 48) {
        $w = $x1 - $x0; $h = $y1 - $y0; $g.SetClip($p)
        Box $g (Across $x0 $y0 ($w * 0.5) $h (Color '#FFFFFF' 56) (Color '#FFFFFF' 0) 0) $x0 $y0 ($w * 0.5) $h
        Box $g (Across ($x1 - $w * 0.35) $y0 ($w * 0.35) $h (Color '#5A0F28' 0) (Color '#5A0F28' 60) 0) ($x1 - $w * 0.35) $y0 ($w * 0.35) $h
        Box $g (Brush '#5A0F28' 30) $x0 $y0 $w ((S $edge) - $y0)
        Box $g (Brush '#5A0F28' 46) $x0 (S $edge) $w (Thick 2)
        $g.ResetClip()
    }
    return $x0, $x1
}
function Letter($g, $pen) {   # the K: a stem, and two arms from its middle to the right corners
    $kx = S 170; $top = S 90; $bottom = S 128; $mid = ($top + $bottom) / 2
    $g.DrawLine($pen, [float]$kx, [float]$top, [float]$kx, [float]$bottom)
    $g.DrawLine($pen, [float]$kx, [float]$mid, [float](S 201), [float]$top)
    $g.DrawLine($pen, [float]$kx, [float]$mid, [float](S 201), [float]$bottom)
}
function Draw($size) {
    $ss = if ($size -le 64) { 8 } else { 1 }   # the small sizes are drawn this many times larger, then shrunk
    $script:unit = if ($size -le 64) { 256 / $size } else { 0 }
    $big = New-Object System.Drawing.Bitmap ($size * $ss), ($size * $ss)
    $g = [System.Drawing.Graphics]::FromImage($big); $g.SmoothingMode = 'AntiAlias'; $g.PixelOffsetMode = 'HighQuality'
    $g.ScaleTransform($size * $ss / 256.0, $size * $ss / 256.0)   # from here on, the 256 grid
    # The back with its tab, its top edge at 52, and from 48 px a light along that edge.
    $g.FillPath((Shade 24 212 '#F6B52E' '#E39310'), (Back 8 24 52 248 236 92 16 14))
    if ($size -ge 48) { Box $g (Brush '#FFFFFF' 70) 124 (S 52) 110 (Thick 3) }
    # Two sheets of paper stand in the folder, down to behind its front, whose top edge is at $front. The small sizes
    # get plain boxes, and under 32 px only the white sheet; 64 px and up get two lines of writing on it.
    $front = 102; $fy = S $front
    if ($size -gt 64) {
        $g.FillPath((Brush '#DCE2E9'), (RoundRect 36 58 184 ($front + 14 - 58) 6))
        $g.FillPath((Shade 64 ($front - 60) '#FFFFFF' '#EEF1F5'), (RoundRect 24 66 208 ($front + 14 - 66) 7))
    } else {
        if ($size -ge 32) { Box $g (Brush '#DCE2E9') (S 36) (S 58) ((S 220) - (S 36)) ($fy - (S 58)) }
        Box $g (Brush '#FFFFFF') (S 24) (S 66) ((S 232) - (S 24)) ($fy - (S 66))
    }
    if ($size -ge 64) { $ink = Brush '#B5C0CC'; Box $g $ink (S 40) (S 76) ((S 132) - (S 40)) (Thick 4); Box $g $ink (S 40) (S 88) ((S 112) - (S 40)) (Thick 4) }
    if ($size -ge 48) {   # the front's shadow on the paper behind it
        if ($script:unit) { Box $g (Brush '#3B2A00' 30) (S 24) ($fy - $script:unit) ((S 232) - (S 24)) $script:unit }
        else { Box $g (Shade ($front - 9) 10 '#3B2A00' '#3B2A00' 0 44) 24 ($front - 8) 208 8 }
    }
    # The front: lit from the top left from 40 px, and from 48 with a light along its top edge and a darker lip below.
    $box = RoundRect 8 $front 240 (236 - $front) 14
    if ($size -gt 32) { $g.FillPath((Across 8 $front 240 (236 - $front) (Color '#FFE690') (Color '#FFBA28') 58), $box) }
    else { $g.FillPath((Shade $front (236 - $front) '#FFD75A' '#FFBE2E'), $box) }
    if ($size -ge 48) {
        $g.DrawLine((Pen (Color '#FFFFFF' 110) 5), 22, $fy + 2.5, 234, $fy + 2.5)
        Box $g (Brush '#C97F00' 80) 22 ((S 236) - (Thick 4)) 212 (Thick 4)
    }
    $x0, $x1 = Ribbon $g $size 150 36 $(if ($size -eq 16) { 64 } else { 70 }) 166 52   # four pixels wide at 16: five would be a third of the folder
    if ($size -gt 32) {   # the K as a letter, from 64 px over a shadow of its own
        if ($size -ge 64) { $g.TranslateTransform(0, (S 3)); Letter $g (Pen (Color '#8F1F3F' 120) 13); $g.TranslateTransform(0, -(S 3)) }
        Letter $g (Pen (Color '#FFFFFF') 13)
    }
    $g.Dispose()
    if ($ss -eq 1) { return $big }
    $bmp = New-Object System.Drawing.Bitmap $size, $size
    $g = [System.Drawing.Graphics]::FromImage($bmp); $g.InterpolationMode = 'HighQualityBicubic'; $g.PixelOffsetMode = 'HighQuality'; $g.CompositingMode = 'SourceCopy'
    $g.DrawImage($big, 0, 0, $size, $size); $g.Dispose()
    if ($size -eq 32 -or $size -eq 24) {   # the K pixel by pixel, five by five in the middle of the ribbon
        $x = [Math]::Floor(($x0 + $x1) / $script:unit / 2 - 2); $y = [Math]::Floor(92 / $script:unit + 0.5); $w = [System.Drawing.Color]::White
        for ($i = 0; $i -lt 5; $i++) { $bmp.SetPixel($x, $y + $i, $w) }
        foreach ($p in @(4, 0), @(3, 1), @(1, 2), @(2, 2), @(3, 3), @(4, 4)) { $bmp.SetPixel($x + $p[0], $y + $p[1], $w) }
    }
    return $bmp
}
function Dib($bmp) {   # a 32-bit bitmap as an icon file holds it: header, rows bottom-up, then the 1-bit mask
    $w = $bmp.Width; $h = $bmp.Height; $maskRow = [int]([Math]::Ceiling($w / 32.0) * 4)
    $ms = New-Object IO.MemoryStream; $bw = New-Object IO.BinaryWriter $ms
    foreach ($v in @([uint32]40, [int32]$w, [int32]($h * 2), [uint16]1, [uint16]32, [uint32]0, [uint32]($w * $h * 4 + $maskRow * $h), [int32]0, [int32]0, [uint32]0, [uint32]0)) { $bw.Write($v) }
    for ($y = $h - 1; $y -ge 0; $y--) { for ($x = 0; $x -lt $w; $x++) { $c = $bmp.GetPixel($x, $y); $bw.Write([byte]$c.B); $bw.Write([byte]$c.G); $bw.Write([byte]$c.R); $bw.Write([byte]$c.A) } }
    for ($y = $h - 1; $y -ge 0; $y--) {
        $row = New-Object byte[] $maskRow
        for ($x = 0; $x -lt $w; $x++) { if ($bmp.GetPixel($x, $y).A -eq 0) { $i = [int][Math]::Floor($x / 8); $row[$i] = $row[$i] -bor (0x80 -shr ($x % 8)) } }
        $bw.Write($row)
    }
    $bw.Flush()
    return ,$ms.ToArray()
}
function Png($bmp) { $ms = New-Object IO.MemoryStream; $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png); return ,$ms.ToArray() }

$images = New-Object System.Collections.ArrayList
foreach ($size in 16, 20, 24, 32) { [void]$images.Add(@{ size = $size; bytes = [byte[]](Dib (Draw $size)) }) }
foreach ($size in 40, 48, 64, 256) { [void]$images.Add(@{ size = $size; bytes = [byte[]](Png (Draw $size)) }) }
$ms = New-Object IO.MemoryStream; $bw = New-Object IO.BinaryWriter $ms
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$images.Count)   # an icon file with this many pictures
$offset = 6 + 16 * $images.Count
foreach ($img in $images) {
    $dim = [byte]$(if ($img.size -eq 256) { 0 } else { $img.size })   # 0 means 256
    $bw.Write($dim); $bw.Write($dim); $bw.Write([byte]0); $bw.Write([byte]0); $bw.Write([uint16]1); $bw.Write([uint16]32)
    $bw.Write([uint32]$img.bytes.Length); $bw.Write([uint32]$offset)
    $offset += $img.bytes.Length
}
foreach ($img in $images) { $bw.Write([byte[]]$img.bytes) }
$bw.Flush()
$path = Join-Path (Split-Path $PSScriptRoot) 'res\kokodir.ico'
[IO.File]::WriteAllBytes($path, $ms.ToArray())
"wrote $path, $((Get-Item $path).Length) bytes"
