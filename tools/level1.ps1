# Plays into the first level with a fresh save; the character stands on the deck from about frame 2650.
param([string]$Env = '', [string]$Frames = '2650,2720,2800', [int]$Seconds = 110, [int]$Tail = 5)
$press = '300-304:0100,320-324:0100,340-344:0100,380-384:8000'
for ($f = 600; $f -lt 2000; $f += 60) { $press += ",$f-$($f+4):8000" }
for ($f = 2060; $f -lt 2700; $f += 80) { $press += ",$f-$($f+4):2000,$($f+40)-$($f+44):8000" }
$s = "C:\TrapPort\savetest\$(Get-Date -Format HHmmss)"
New-Item -ItemType Directory -Force $s | Out-Null
$last = ($Frames -split ',' | ForEach-Object { [int]$_ } | Measure-Object -Maximum).Maximum + 5
& C:\TrapPort\tools\run_pc.ps1 -Seconds $Seconds -Save $s -Frames $Frames -Press $press -Tail $Tail -Env "WWHD_EXIT_AT_FRAME=$last;$Env"
