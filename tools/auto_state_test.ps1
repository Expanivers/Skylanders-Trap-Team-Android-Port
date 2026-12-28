# Automatic states while walking (every 6 s of play instead of minutes), then a new start that loads the last one.
# Look for: blocks prepared, "game stopped for", and the pictures before the end and after the load.
param([switch]$KeepExe)
$w = (0..11 | ForEach-Object { $f = 2300 + $_ * 100; "$f-$($f + 60):$(('W', 'D', 'S', 'A')[$_ % 4])" }) -join ','
& C:\TrapPort\tools\state_run.ps1 -Name auto -Seconds 260 -Exit 3500 -KeepExe:$KeepExe -Env 'WWHD_AUTO_STATE_SECONDS=6' -Keys $w -Frames '2300,3000,3490' -Tail 40
"== new start"
& C:\TrapPort\tools\state_run.ps1 -Name auto -Resume -Seconds 200 -Exit 2600 -KeepExe -Env 'WWHD_STATE_LOAD_AT=500:5' -Frames '1500,1700,1900,2100,2300,2590' -Tail 14
