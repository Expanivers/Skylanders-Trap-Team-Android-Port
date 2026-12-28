# Starts the PC build for a limited time, prints the filtered end of its log and makes a contact sheet
# (run\sheet.png) of the dumped frames.
param([int]$Seconds = 45, [string]$Env = '', [string]$Frames = '', [string]$Press = '', [string]$Save = 'C:\TrapPort\save',
      [int]$Threads = 0, [switch]$Trace, [int]$Tail = 40, [string]$Run = 'C:\TrapPort\run', [switch]$KeepExe)
# Several tests at a time: each with its own -Run folder and -Save. The program is copied there first, so that a build
# can go on beside it (-KeepExe: use the copy that is there already).
$run = $Run
New-Item -ItemType Directory -Force $run | Out-Null
Set-Location $run
Remove-Item "$run\frame_*.png", "$run\sheet.png", "$run\err.txt" -ErrorAction SilentlyContinue
$env:WWHD_SETTINGS = "$run\settings.ini"
if ($Threads -gt 0) { $env:WWHD_THREAD_DUMP = "$Threads" } else { Remove-Item env:WWHD_THREAD_DUMP -ErrorAction SilentlyContinue }
if ($Frames) { $env:WWHD_DUMP_FRAMES = $Frames }
if ($Press) { $env:WWHD_PRESS = $Press }
foreach ($kv in ($Env -split ';')) { if ($kv -match '^([^=]+)=(.*)$') { Set-Item "env:$($matches[1])" $matches[2] } }
New-Item -ItemType Directory -Force "$run\bin" | Out-Null
if (-not $KeepExe) { Copy-Item C:\TrapPort\build\win\wwhd.exe, C:\TrapPort\build\win\SDL3.dll "$run\bin" -Force }
$a = "--game C:\TrapPort\game --save $Save"
if ($Trace) { $a += ' --trace' }
$p = Start-Process "$run\bin\wwhd.exe" -ArgumentList $a -PassThru -RedirectStandardError "$run\err.txt" -RedirectStandardOutput "$run\out.txt"
$null = $p.Handle
if ($p.WaitForExit($Seconds * 1000)) { "exited with code $($p.ExitCode)" } else { "still running after $Seconds s, stopped"; $p.Kill(); $p.WaitForExit() }
"log size: $([math]::Round((Get-Item err.txt).Length / 1KB)) KB"
$lines = Get-Content err.txt -Tail 4000 | Where-Object { $_ -notmatch '\[mods\]|wrote frame|\[thread\] start' }
$lines | Select-Object -Last $Tail | ForEach-Object { $_.Substring(0, [Math]::Min(300, $_.Length)) }
$n = @($Frames -split ',' | Where-Object { $_ -and (Test-Path "$run\frame_$_.png") })
if ($n.Count) {
    Add-Type -AssemblyName System.Drawing
    $cols = [Math]::Min(3, $n.Count); $rows = [Math]::Ceiling($n.Count / $cols)
    $b = New-Object Drawing.Bitmap ($cols * 520), ($rows * 315)
    $g = [Drawing.Graphics]::FromImage($b); $font = New-Object Drawing.Font 'Arial', 13
    for ($i = 0; $i -lt $n.Count; $i++) {
        $x = ($i % $cols) * 520; $y = [Math]::Floor($i / $cols) * 315
        $im = [Drawing.Image]::FromFile("$run\frame_$($n[$i]).png")
        $g.DrawImage($im, $x, $y, 512, 288); $im.Dispose()
        $g.DrawString($n[$i], $font, [Drawing.Brushes]::Yellow, $x, $y + 290)
    }
    $b.Save("$run\sheet.png"); $g.Dispose(); $b.Dispose()
    "sheet: frames $($n -join ' ')"
}
