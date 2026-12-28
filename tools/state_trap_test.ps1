# A state with a trap: Threatpack in the trap on the portal, state, then Chill Bill into the same trap,
# load: game, portal and tag file must have Threatpack (1044) again. Afterwards two new starts without loading: the
# save folder's trap must hold 1044, the newest backup's 1019. The villain is out of the
# trap and being played all the time (the game calls it when a trap is put down). -Other: another trap (with another figure beside it) stands on the portal when the state is loaded.
param([switch]$KeepExe, [switch]$Other, [switch]$OnlyLook)
$name = if ($Other) { 'other' } else { 'trap' }
$save = "C:\TrapPort\savetest\st_$name"
$portal = if ($Other) { '2150:=Threatpack%2650:Food Fight%2700:Flood Flask%2850:=Chill Bill' } else { '2150:=Threatpack%2700:=Chill Bill' }
$m = 'trap object controls.active monster def.storage id'
$look = "$m;trap object controls.trap toy data.toy subtype;trap object controls.timer control.timer depleting;portal player interface.players playing.0.minion data.creature info.hp"
$probe = (@(2550, 2650, 3190, 3300, 3700, 4200) | ForEach-Object { $f = $_; $look -split ';' | ForEach-Object { "$($f):get $_" } }) -join ';'
if (-not $OnlyLook) {
Remove-Item "$save\portal", "$save\st\swap\backup" -Recurse -Force -ErrorAction SilentlyContinue
& C:\TrapPort\tools\state_run.ps1 -Name $name -Seconds 260 -Exit 4300 -KeepExe:$KeepExe -Probe $probe -Keys '3400-3500:W' -Tail 60 `
    -Env "WWHD_TEST_PORTAL=$portal;WWHD_STATE_SAVE_AT=2600:1;WWHD_STATE_LOAD_AT=3200:1" -Same '2602,3190,3203' -Frames '2602,3190,3203,3300,3700,4290'
}
$back = Get-ChildItem "$save\st\swap\backup" | Sort-Object Name | Select-Object -Last 1
if (-not $back) { 'no backup was made'; exit 1 }
$old = 'C:\TrapPort\savetest\st_backup'
Remove-Item "$old\portal" -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $old | Out-Null
Copy-Item "$($back.FullName)\portal" $old -Recurse
foreach ($s in $name, 'backup') {
    "== a new start with the figures of: $s"
    & C:\TrapPort\tools\state_run.ps1 -Name "look" -Save $s -Seconds 200 -Exit 4500 -Probe "+300:get $m;+300:get trap object controls.trap toy data.toy subtype" -Tail 12
}
