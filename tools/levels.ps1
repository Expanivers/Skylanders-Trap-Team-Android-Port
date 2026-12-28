# Loads the given maps one after the other, walks and fights in each, and makes a contact sheet.
param([string]$Maps, [int]$Stay = 450, [int]$Seconds = 170, [int]$Every = 150, [int]$To = 4200, [string]$Env = '', [int]$Tail = 30)
$press = '300-304:0100,320-324:0100,340-344:0100,380-384:8000'
for ($f = 520; $f -lt 640; $f += 60) { $press += ",$f-$($f+4):8000" }
for ($f = 900; $f -lt $To; $f += 60) { $press += ",$f-$($f+4):2000,$($f+20)-$($f+24):8000,$($f+40)-$($f+44):1000" }
$frames = @(); for ($f = 1200; $f -lt $To; $f += $Every) { $frames += $f }
$s = "C:\TrapPort\savetest\$(Get-Date -Format HHmmss)"
New-Item -ItemType Directory -Force $s | Out-Null
& C:\TrapPort\tools\run_pc.ps1 -Seconds $Seconds -Save $s -Frames ($frames -join ',') -Press $press -Tail $Tail -Env "WWHD_TEST_LEVELS=$Maps;WWHD_TEST_LEVEL_FRAMES=$Stay;WWHD_STICK=1000-90000:0.3:1;WWHD_EXIT_AT_FRAME=$To;$Env"
Get-ChildItem C:\TrapPort\run\captures -Filter 'crash-*.log' -ErrorAction SilentlyContinue | Where-Object LastWriteTime -gt (Get-Date).AddSeconds(-$Seconds - 20) | ForEach-Object { "CRASH LOG: $($_.FullName)" }
