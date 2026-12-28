# Compares settings by the phone's own current meter, in the place of save state 1: power_test.ps1 -Tests 'name|ENV=1;ENV2=2','name2|...'
# Each takes about 100 s. The game must be installed, the phone unlocked and off the charger. The state files are not changed (runs end before the
# automatic save after 5 minutes); env.txt is removed at the end.
param([string[]]$Tests = @('base|'), [string]$Serial = 'PHONE-IP:5555', [int]$Seconds = 46, [string]$Out = 'C:\TrapPort\run\power')
$adb = 'C:\Android\Sdk\platform-tools\adb.exe'; $f = '/sdcard/Android/data/org.trapport.trapteam/files'
New-Item -ItemType Directory -Force $Out | Out-Null
& $adb -s $Serial push C:\TrapPort\tools\power.sh /data/local/tmp/power.sh 2>$null | Out-Null
foreach ($t in $Tests) {
    $name, $e = $t -split '\|', 2
    [IO.File]::WriteAllText('C:\TrapPort\run\env.txt', (($e -split ';') -join "`n") + "`n")
    & $adb -s $Serial shell am force-stop org.trapport.trapteam
    & $adb -s $Serial push C:\TrapPort\run\env.txt "$f/env.txt" 2>$null | Out-Null
    & $adb -s $Serial shell am start -n org.trapport.trapteam/org.wwhdrecomp.wwhd.StartActivity | Out-Null
    Start-Sleep 14
    $id = "$(& $adb -s $Serial shell pidof org.trapport.trapteam)".Trim(); $loaded = $false
    foreach ($try in 1..3) {  # a run that stayed at the title screen looks very thrifty
        & C:\TrapPort\tools\play.ps1 -Serial $Serial -Tail 0 -Do 'STICK;wait 1;at 888,138;wait 11' 2>$null | Where-Object { $_ -match 'stopped' }
        $loaded = [bool](& $adb -s $Serial logcat -d --pid=$id -s wwhd | Select-String 'Platz 1 geladen' -Quiet); if ($loaded) { break }
    }
    if (-not $loaded) { "$name  state 1 did not load, not measured"; continue }
    Start-Sleep 8
    & $adb -s $Serial shell sh /data/local/tmp/power.sh $Seconds > "$Out\$name.txt"
    & $adb -s $Serial logcat -d --pid=$id -s wwhd > "$Out\$name.log"
    $r = Get-Content "$Out\$name.txt"; $s = $r | Where-Object { $_ -match '^S ' } | ForEach-Object { , ($_ -split ' ') }
    $ms = [double](($r | Where-Object { $_ -match '^T ' }) -split ' ')[1]
    $cur = $s | ForEach-Object { [double]$_[1] / 1000 }; $late = $cur
    $cpu = ($r | Where-Object { $_ -match '^C ' } | ForEach-Object { [double]($_ -split ' ')[1] } | Measure-Object -Sum).Sum
    $swaps = (Select-String "$Out\$name.log" -Pattern 'frame \d+, ([\d.]+) swaps' | Select-Object -Last 3 | ForEach-Object { $_.Matches[0].Groups[1].Value }) -join '/'
    '{0,-12} {1,6:n0} mA  GPU {2:n0}% at {3:n0} MHz  CPU {4:n0}% of a core, clock {5:n2} GHz (big {6:n2})  {7} fps  {8}' -f $name, ($late | Measure-Object -Average).Average,
        ($s | ForEach-Object { [double]$_[2] } | Measure-Object -Average).Average, ($s | ForEach-Object { [double]$_[3] } | Measure-Object -Average).Average,
        ($cpu * 1000 / $ms), (($s | ForEach-Object { [double]$_[4] } | Measure-Object -Average).Average / 1e6), (($s | ForEach-Object { [double]$_[5] } | Measure-Object -Average).Average / 1e6), $swaps, ($r | Select-Object -Last 1).Trim()
}
& $adb -s $Serial shell "am force-stop org.trapport.trapteam; rm -f $f/env.txt"
