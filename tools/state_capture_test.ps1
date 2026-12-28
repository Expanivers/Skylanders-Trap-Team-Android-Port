# States during a capture: Sheep Creep of Level_313 is defeated with the wrong trap on the portal, the
# game waits for one (state 6). Slot 1 is saved there, slot 2 while the right trap (Oak Eagle) takes him in.
# Both are loaded again; each time the capture must go on to its end, with villain 20 in the trap (game) = 1020 (tag).
param([switch]$KeepExe)
Remove-Item C:\TrapPort\savetest\st_capture\portal -Recurse -Force -ErrorAction SilentlyContinue
$s = 'capture sequence controls.capture sequence data.state'; $m = 'trap object controls.active monster def.storage id'
$probe = "+10:warp Sheep_Villain/6,0,3;+12:set Sheep_Creep_Active=1;+14:wake Setup_Sheep_Controller;+14:wake Sheep_Villain;+110:hpof Sheep_Villain=0;" +
    "+10:watch trapping data.defeat data.in defeat sequence;+300:watch $s;+300:watch trap object controls.trap toy data.toy id;+300:watch $m"
$a = (5900..6600 | Where-Object { $_ % 60 -eq 0 } | ForEach-Object { "$_-$($_ + 4):8000" }) -join ','
& C:\TrapPort\tools\state_run.ps1 -Name capture -Extra $a -Level Level_313_Tutorial -Seconds 500 -Exit 7200 -KeepExe:$KeepExe -Probe $probe -Tail 90 `
    -Env 'WWHD_TEST_PORTAL=3400:Oak Eagle%4200:Oak Eagle;WWHD_STATE_SAVE_AT=3000:1,3440:2;WWHD_STATE_LOAD_AT=3200:1,4000:1,4800:2' `
    -Frames '3002,3300,3442,3900,4100,4700,4900,5690,6690,7190'
"== a new start with this trap"
& C:\TrapPort\tools\state_run.ps1 -Name look -Save capture -Seconds 200 -Exit 4500 -Probe "+300:get $m;+300:get trap object controls.trap toy data.toy id" -Tail 12
