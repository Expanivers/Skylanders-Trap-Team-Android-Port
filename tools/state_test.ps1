# Save states in one run: saved in Level_302 while standing still, then ten loads in a row with walking in between, then
# more than 1000 frames of play. Look at run\st_test\sheet.png: 2401 and the pictures after each load must be the same.
param([switch]$KeepExe, [switch]$Capped)
$loads = 0..9 | ForEach-Object { 2500 + $_ * 100 }
$keys = (@($loads | ForEach-Object { "$($_ - 45)-$($_ - 5):W" }) + '3460-3600:W', '3700-3760:D') -join ','
$env = "WWHD_STATE_SAVE_AT=2400:1;WWHD_STATE_LOAD_AT=$(($loads | ForEach-Object { "$($_):1" }) -join ',')"
& C:\TrapPort\tools\state_run.ps1 -Name test -Seconds 260 -Exit 4600 -Env $env -Keys $keys -KeepExe:$KeepExe -Capped:$Capped `
    -Same '2401,2399,2499,2545,2745,2999,3045,3399,3445,4000' -Frames '2399,2401,2499,2545,2745,2999,3045,3399,3445,3600,4000,4590'
