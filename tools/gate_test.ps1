# Builds the PC version and warps in front of elemental gates, with and without the cheat, two games at once.
param([string]$Map = 'wildwoods/ww1/ww1', [string]$Warp = '1650:-587,3233,4460', [int]$To = 2350, [string]$Frames = '1640,1700,1850,2000,2150,2330', [switch]$NoBuild)
. C:\TrapPort\tools\env.ps1 *> $null
if (-not $NoBuild) {
    cmake --build C:/TrapPort/build/win --target wwhd -j 7 2>$null | Select-String 'error|FAILED|undefined' | Select-Object -First 24 | ForEach-Object { $_.Line }
    if ($LASTEXITCODE) { 'build failed'; exit 1 }
}
Get-ChildItem env:WWHD_* | ForEach-Object { Remove-Item "env:$($_.Name)" }
$env:WWHD_PRESS = '300-304:0100,320-324:0100,340-344:0100,380-384:8000,520-524:8000,580-584:8000,' + ((900..1600 | Where-Object { $_ % 60 -eq 0 } | ForEach-Object { "$_-$($_+4):2000,$($_+20)-$($_+24):8000" }) -join ',')
$env:WWHD_TEST_LEVELS = $Map; $env:WWHD_TEST_LEVEL_FRAMES = '3000'; $env:WWHD_TEST_POS = '100'; $env:WWHD_TEST_WARP = $Warp
$env:WWHD_EXIT_AT_FRAME = "$To"; $env:WWHD_DUMP_FRAMES = $Frames
$ps = foreach ($c in 1, 0) {
    $d = "C:\TrapPort\run\gate_$c"; $s = "C:\TrapPort\savetest\gate_$c"
    New-Item -ItemType Directory -Force $d, $s | Out-Null
    Remove-Item "$d\frame_*.png" -ErrorAction SilentlyContinue
    $env:WWHD_CHEAT_GATES = "$c"; $env:WWHD_SETTINGS = "$d\settings.ini"; $env:WWHD_STATE_DIR = "$s\st"
    $p = Start-Process C:\TrapPort\build\win\wwhd.exe -ArgumentList "--game C:\TrapPort\game --save $s" -WorkingDirectory $d -PassThru -RedirectStandardError "$d\err.txt" -RedirectStandardOutput "$d\out.txt"
    $null = $p.Handle; $p
}
$end = (Get-Date).AddSeconds(160)
Add-Type -AssemblyName System.Drawing
$n = $Frames -split ','
$b = New-Object Drawing.Bitmap ($n.Count * 420), 480; $g = [Drawing.Graphics]::FromImage($b)
foreach ($i in 0, 1) {
    $c = 1 - $i; $d = "C:\TrapPort\run\gate_$c"
    $r = if ($ps[$i].WaitForExit([int][Math]::Max(1, ($end - (Get-Date)).TotalMilliseconds))) { "exit $($ps[$i].ExitCode)" } else { $ps[$i].Kill(); 'stopped' }
    "== cheat $c : $r"
    Get-Content "$d\err.txt" | Where-Object { $_ -match '\[gate\]|levels\].*loaded|CRASH|fatal' } | Group-Object { $_ -replace 'frame \d+','' } | ForEach-Object { "$($_.Count)x $($_.Group[0])" } | Select-Object -Last 28 | ForEach-Object { $_.Substring(0, [Math]::Min(200, $_.Length)) }
    for ($k = 0; $k -lt $n.Count; $k++) { $f = "$d\frame_$($n[$k]).png"; if (Test-Path $f) { $im = [Drawing.Image]::FromFile($f); $g.DrawImage($im, $k * 420, $i * 240, 416, 234); $im.Dispose() } }
}
$b.Save('C:\TrapPort\run\gate_sheet.png'); $g.Dispose(); $b.Dispose()
