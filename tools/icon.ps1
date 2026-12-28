# Makes the app icon from the game's own art (icon_parts.py first). -Preview: only run\icon_preview.png
param([switch]$Preview, [ValidateSet('rays', 'faces')][string]$Style = 'rays')
Add-Type -AssemblyName System.Drawing
$run = 'C:\TrapPort\run'
function New-Canvas($n) {
    $b = New-Object Drawing.Bitmap $n, $n
    $g = [Drawing.Graphics]::FromImage($b)
    $g.SmoothingMode = 'AntiAlias'; $g.InterpolationMode = 'HighQualityBicubic'; $g.PixelOffsetMode = 'HighQuality'
    $b, $g
}
function Draw-Icon([string]$style) {  # 432 px = the 108 dp of an adaptive icon; the launcher shows the inner 288 px or less
    $b, $g = New-Canvas 432
    $all = New-Object Drawing.Rectangle 0, 0, 432, 432
    $path = New-Object Drawing.Drawing2D.GraphicsPath; $path.AddEllipse(-140, -140, 712, 712)
    $pg = New-Object Drawing.Drawing2D.PathGradientBrush $path
    $pg.CenterColor = [Drawing.Color]::FromArgb(255, 120, 222, 255); $pg.SurroundColors = @([Drawing.Color]::FromArgb(255, 10, 74, 190))
    $g.FillRectangle($pg, $all)
    for ($i = 0; $i -lt 16; $i++) {  # rays
        $a = $i * [Math]::PI / 8 + 0.1; $w = 0.095
        $pts = @((New-Object Drawing.PointF 216, 216), (New-Object Drawing.PointF (216 + 400 * [Math]::Cos($a - $w)), (216 + 400 * [Math]::Sin($a - $w))),
            (New-Object Drawing.PointF (216 + 400 * [Math]::Cos($a + $w)), (216 + 400 * [Math]::Sin($a + $w))))
        $g.FillPolygon((New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(46, 255, 255, 255))), [Drawing.PointF[]]$pts)
    }
    $logo = [Drawing.Image]::FromFile("$run\logo.png")
    if ($style -eq 'faces') {
        # two faces, one above and one below a slanted gold line; the picture's frame is cut off
        $src = New-Object Drawing.Rectangle 15, 15, 98, 98
        $f = @('snapshot', 'wildfire') | ForEach-Object { [Drawing.Image]::FromFile("$run\face_$_.png") }
        $up = [Drawing.PointF[]]@((New-Object Drawing.PointF 0, 0), (New-Object Drawing.PointF 432, 0), (New-Object Drawing.PointF 432, 150), (New-Object Drawing.PointF 0, 282))
        $dn = [Drawing.PointF[]]@((New-Object Drawing.PointF 0, 282), (New-Object Drawing.PointF 432, 150), (New-Object Drawing.PointF 432, 432), (New-Object Drawing.PointF 0, 432))
        $c = New-Object Drawing.Drawing2D.GraphicsPath; $c.AddPolygon($up); $g.SetClip($c)
        $g.DrawImage($f[0], (New-Object Drawing.Rectangle 30, -62, 372, 372), $src, 'Pixel')
        $c = New-Object Drawing.Drawing2D.GraphicsPath; $c.AddPolygon($dn); $g.SetClip($c)
        $g.DrawImage($f[1], (New-Object Drawing.Rectangle 30, 118, 372, 372), $src, 'Pixel')
        $g.ResetClip()
        $g.DrawLine((New-Object Drawing.Pen ([Drawing.Color]::FromArgb(255, 18, 40, 86)), 13), 0, 282, 432, 150)
        $g.DrawLine((New-Object Drawing.Pen ([Drawing.Color]::FromArgb(255, 255, 206, 84)), 6), 0, 282, 432, 150)
        $f | ForEach-Object { $_.Dispose() }
        $lw = 270; $ly = 148
        $g.TranslateTransform(216, 216); $g.RotateTransform(-9); $g.TranslateTransform(-216, -216)
    } else { $lw = 270; $ly = 148 }
    $lh = [int]($lw * $logo.Height / $logo.Width)
    $g.DrawImage($logo, (New-Object Drawing.Rectangle ([int](216 - $lw / 2)), $ly, $lw, $lh)); $logo.Dispose(); $g.Dispose()
    $b
}
function Get-Shape($big, [int]$size, [bool]$round) {  # as a launcher crops it
    $b, $g = New-Canvas $size
    $p = New-Object Drawing.Drawing2D.GraphicsPath
    if ($round) { $p.AddEllipse(0, 0, $size, $size) } else {
        $r = [int]($size * 0.46); $p.AddArc(0, 0, $r, $r, 180, 90); $p.AddArc($size - $r, 0, $r, $r, 270, 90); $p.AddArc($size - $r, $size - $r, $r, $r, 0, 90); $p.AddArc(0, $size - $r, $r, $r, 90, 90); $p.CloseFigure() }
    $t = New-Object Drawing.TextureBrush ((New-Object Drawing.Bitmap $big.Clone((New-Object Drawing.Rectangle 72, 72, 288, 288), $big.PixelFormat), $size, $size))
    $g.FillPath($t, $p); $g.Dispose(); $b
}
if ($Preview) {
    $b = New-Object Drawing.Bitmap 1240, 640; $g = [Drawing.Graphics]::FromImage($b); $g.Clear([Drawing.Color]::FromArgb(255, 40, 44, 60)); $y = 10
    foreach ($s in 'rays', 'faces') {
        $i = Draw-Icon $s; $g.DrawImage($i, 10, $y, 300, 300); $g.DrawImage((Get-Shape $i 288 $false), 340, $y, 288, 288); $g.DrawImage((Get-Shape $i 288 $true), 650, $y, 288, 288)
        $g.DrawImage((Get-Shape $i 144 $false), 960, $y, 144, 144); $g.DrawImage((Get-Shape $i 72 $false), 1130, $y, 72, 72); $y += 315
    }
    $b.Save("$run\icon_preview.png"); return
}
$out = 'C:\TrapPort\swap\android\app\local-res'
New-Item -ItemType Directory -Force "$out\drawable-nodpi", "$out\mipmap-anydpi-v26" | Out-Null
$i = Draw-Icon $Style; $i.Save("$out\drawable-nodpi\ic_game_art.png")
[IO.File]::WriteAllText("$out\mipmap-anydpi-v26\ic_game.xml", '<?xml version="1.0" encoding="utf-8"?>' + "`n" + '<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">' + "`n" + '    <background android:drawable="@drawable/ic_game_art" />' + "`n" + '    <foreground android:drawable="@android:color/transparent" />' + "`n" + '</adaptive-icon>' + "`n")
foreach ($k in @{n = 'mdpi'; s = 48 }, @{n = 'hdpi'; s = 72 }, @{n = 'xhdpi'; s = 96 }, @{n = 'xxhdpi'; s = 144 }, @{n = 'xxxhdpi'; s = 192 }) {
    New-Item -ItemType Directory -Force "$out\mipmap-$($k.n)" | Out-Null; (Get-Shape $i $k.s $false).Save("$out\mipmap-$($k.n)\ic_game.png")
}
"icon written ($Style)"
