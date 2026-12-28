# Plays with build\prof\wwhd.exe (tools\profile_build.ps1) in several levels and makes gen\game.profdata: how often each part of the game code runs.
# The counters of the PC's compiler are handed to the NDK's (older) one as text.
param([string[]]$Levels = @('999_Level_Village', 'Level_313_Tutorial', 'Level_302_ChompyWurm', 'Level_304_WaterWave', 'Level_308_NiteLite'), [int]$Exit = 3600, [int]$Seconds = 230, [string]$Name = 'prof',
      [switch]$NoMerge)  # several at a time: each its -Name with -NoMerge, then once with -Levels @()
$raw = 'C:\TrapPort\build\prof\raw'; New-Item -ItemType Directory -Force $raw | Out-Null
$walk = (2000..$Exit | Where-Object { $_ % 60 -eq 0 } | ForEach-Object { "$_-$($_ + 4):8000,$($_ + 20)-$($_ + 24):4000,$($_ + 40)-$($_ + 44):2000" }) -join ','
foreach ($l in $Levels) {
    New-Item -ItemType Directory -Force C:\TrapPort\run\st_$Name\bin | Out-Null
    Copy-Item C:\TrapPort\build\prof\wwhd.exe, C:\TrapPort\build\prof\SDL3.dll C:\TrapPort\run\st_$Name\bin -Force
    $env:LLVM_PROFILE_FILE = "$raw\$l.profraw"
    & C:\TrapPort\tools\state_run.ps1 -Name $Name -Level $l -KeepExe -Seconds $Seconds -Exit $Exit -Tail 0 -Extra $walk -Keys '2200-2500:W,2600-2800:D,2900-3200:W' -Frames "$($Exit - 60)" | Out-Null
    "$l $((Get-Item "$raw\$l.profraw" -ErrorAction SilentlyContinue).Length) bytes"
}
$env:LLVM_PROFILE_FILE = $null
if ($NoMerge) { return }
$files = Get-ChildItem $raw -Filter *.profraw | Where-Object Length -gt 1000 | ForEach-Object FullName
& 'C:\Program Files\LLVM\bin\llvm-profdata.exe' merge -text -o C:\TrapPort\build\prof\pc.proftext $files
python C:\TrapPort\tools\profile_hashes.py C:\TrapPort\build\prof\pc.proftext C:\TrapPort\build\prof\game.proftext
$ndk = 'C:\Android\Sdk\ndk\30.0.16248370\toolchains\llvm\prebuilt\windows-x86_64\bin\llvm-profdata.exe'
& $ndk merge -o C:\TrapPort\gen\game.profdata C:\TrapPort\build\prof\game.proftext
& $ndk show C:\TrapPort\gen\game.profdata | Select-Object -Last 6
