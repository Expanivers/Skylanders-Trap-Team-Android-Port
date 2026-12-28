# Two PC games at once with their own switches ("K=V;K=V"); prints matching log lines and makes run\pair_sheet.png.
param([Parameter(Mandatory)][string]$A, [Parameter(Mandatory)][string]$B, [string]$Map = 'tutorial/tutorial_b/tutorial_b', [int]$To = 2400, [string]$Frames = '1900,2100,2300',
      [string]$Match = '\[skip\]|\[edit\]', [switch]$NoBuild, [switch]$NoLevel, [int]$PressTo = 1600, [int]$Lines = 30, [string]$Stick = '', [string]$More = '', [string]$SaveA = 'pair_a', [string]$SaveB = 'pair_b')
. C:\TrapPort\tools\env.ps1 *> $null
if (-not $NoBuild) {
    cmake --build C:/TrapPort/build/win --target wwhd -j 7 2>$null | Select-String 'error|FAILED|undefined' | Select-Object -First 24 | ForEach-Object { $_.Line }
    if ($LASTEXITCODE) { 'build failed'; exit 1 }
}
Get-ChildItem env:WWHD_* | ForEach-Object { Remove-Item "env:$($_.Name)" }
$env:WWHD_PRESS = '520-524:8000,580-584:8000,720-724:8000,750-754:2000,780-784:8000,' + ((900..$PressTo | Where-Object { $_ % 60 -eq 0 } | ForEach-Object { "$_-$($_+4):2000,$($_+20)-$($_+24):8000" }) -join ',') + $(if ($More) { ",$More" })
$env:WWHD_TEST_LEVELS = $Map; $env:WWHD_TEST_LEVEL_FRAMES = '9000'; if ($NoLevel) { Remove-Item env:WWHD_TEST_LEVELS }; $env:WWHD_EXIT_AT_FRAME = "$To"; $env:WWHD_DUMP_PRESENT = '1'; $env:WWHD_TOUCH_PAD = '1'
if ($Stick) { $env:WWHD_STICK = $Stick }
$run = foreach ($n in 'a', 'b') {
    $e = if ($n -eq 'a') { $A } else { $B }; $sv = if ($n -eq 'a') { $SaveA } else { $SaveB }
    $d = "C:\TrapPort\run\pair_$n"; $s = "C:\TrapPort\savetest\$sv"
    New-Item -ItemType Directory -Force $d, $s | Out-Null
    Remove-Item "$d\frame_*.png" -ErrorAction SilentlyContinue
    $env:WWHD_SETTINGS = "$d\settings.ini"; $env:WWHD_STATE_DIR = "$s\st"; $env:WWHD_DUMP_FRAMES = $Frames
    $keep = @{}; Get-ChildItem env:WWHD_* | ForEach-Object { $keep[$_.Name] = $_.Value }
    $names = foreach ($kv in $e -split '\|') { $k, $v = $kv -split '=', 2; Set-Item "env:$k" $v; $k }
    $p = Start-Process C:\TrapPort\build\win\wwhd.exe -ArgumentList "--game C:\TrapPort\game --save $s" -WorkingDirectory $d -PassThru -RedirectStandardError "$d\err.txt" -RedirectStandardOutput "$d\out.txt"
    $null = $p.Handle
    $names | ForEach-Object { if ($keep.ContainsKey($_)) { Set-Item "env:$_" $keep[$_] } else { Remove-Item "env:$_" -ErrorAction SilentlyContinue } }
    @{ n = $n; e = $e; d = $d; p = $p }
}
$end = (Get-Date).AddSeconds(170)
Add-Type -AssemblyName System.Drawing
$f = $Frames -split ','; $sheet = New-Object Drawing.Bitmap ($f.Count * 640), 720; $g = [Drawing.Graphics]::FromImage($sheet)
$row = 0
foreach ($r in $run) {
    $x = if ($r.p.WaitForExit([int][Math]::Max(1, ($end - (Get-Date)).TotalMilliseconds))) { "exit $($r.p.ExitCode)" } else { $r.p.Kill(); 'stopped' }
    "== $($r.n): $($r.e) ($x)"
    Get-Content "$($r.d)\err.txt" -Encoding UTF8 | Where-Object { $_ -match "$Match|CRASH|fatal" } | Select-Object -Last $Lines | ForEach-Object { $_.Substring(0, [Math]::Min(190, $_.Length)) }
    for ($k = 0; $k -lt $f.Count; $k++) { foreach ($w in "$($r.d)\frame_$($f[$k])_present.png", "$($r.d)\frame_$($f[$k]).png") { if (Test-Path $w) { $im = [Drawing.Image]::FromFile($w); $g.DrawImage($im, $k * 640, $row * 360, 636, 357); $im.Dispose(); break } } }
    $row++
}
$sheet.Save('C:\TrapPort\run\pair_sheet.png'); $g.Dispose(); $sheet.Dispose()


