# Moments that are no good: saving in the title screen (refused), saving and loading while another level is being loaded.
# The load asked for in between waits until that level is there, goes back to Level_302 and then loads the state.
param([switch]$KeepExe)
& C:\TrapPort\tools\state_run.ps1 -Name refuse -Seconds 330 -Exit 4600 -KeepExe:$KeepExe -Probe '2500:ref Change Level=Level_314_Tutorial2' `
    -Env 'WWHD_STATE_SAVE_AT=420:2,2400:1,2560:3;WWHD_STATE_LOAD_AT=2561:1' -Frames '420,2402,2560,2900,3300,3700,4000,4590' -Tail 40
