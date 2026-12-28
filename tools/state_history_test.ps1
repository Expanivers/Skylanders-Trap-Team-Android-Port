# Loading after a new start: a state in -Level (over another level, so that everything lies elsewhere), then a new
# start that loads it during the legal text, and one that loads it from the title screen with the "resume" button
# (WWHD_TEST_FINGERS) and once more in the level. -NoSave: only the second part.
param([switch]$KeepExe, [switch]$NoSave, [string]$Over = 'Level_314_Tutorial2',
      [string]$Level = 'Level_302_ChompyWurm')
$look = 'get level progression data.current level load request'
if (-not $NoSave) {
    & C:\TrapPort\tools\state_run.ps1 -Name hist -Seconds 330 -Exit 4400 -KeepExe:$KeepExe -Level $Over -Probe "2600:ref Change Level=$Level;4200:$look" `
        -Keys '4000-4080:W' -Env 'WWHD_STATE_SAVE_AT=4200:1' -Frames '2500,3800,4202,4390' -Tail 12
    Copy-Item C:\TrapPort\run\st_hist\frame_4202.png C:\TrapPort\run\st_hist\saved.png
    Copy-Item C:\TrapPort\run\st_hist\sheet.png C:\TrapPort\run\st_hist\sheet_save.png
}
"== loaded during the legal text"
& C:\TrapPort\tools\state_run.ps1 -Name hist -Resume -Seconds 250 -Exit 3600 -KeepExe -Env 'WWHD_STATE_LOAD_AT=500:1;WWHD_QUICK_START=0' -Keys '3000-3100:D' `
    -Frames '700,1200,1500,1800,2100,2400,2700,3000,3300,3590' -Tail 25
Copy-Item C:\TrapPort\run\st_hist\sheet.png C:\TrapPort\run\st_hist\sheet_legal.png
"== the start as a player has it, the resume button in the title screen, once more in the level"
$tap = (0..9 | ForEach-Object { $f = 600 + $_ * 100; "$f-$($f + 3):0.5:0.17" }) -join ','
& C:\TrapPort\tools\state_run.ps1 -Name hist -Resume -NoPress -Seconds 250 -Exit 4000 -KeepExe -Env "WWHD_TEST_FINGERS=$tap;WWHD_STATE_LOAD_AT=3000:1" -Keys '3300-3400:D' `
    -Frames '690,990,1400,1800,2200,2600,2990,3010,3400,3990' -Tail 25
