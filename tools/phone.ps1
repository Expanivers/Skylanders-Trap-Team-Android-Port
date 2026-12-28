# Starts the app on the phone, takes pictures at the given seconds (run\phone_sheet.png) and shows its log.
# Only starts and stops this app. -Env writes the app's env.txt (NAME=value separated by ;), empty removes it.
param([string]$Env = '', [string]$At = '15,30,45', [int]$Tail = 25, [string]$Serial = 'PHONE-IP:5555', [switch]$KeepRunning)
$adb = 'C:\Android\Sdk\platform-tools\adb.exe'
$files = '/sdcard/Android/data/org.trapport.trapteam/files'
$run = 'C:\TrapPort\run'
if (-not $KeepRunning) {
    & $adb -s $Serial shell am force-stop org.trapport.trapteam
    if ($Env) {
        [IO.File]::WriteAllText("$run\env.txt", (($Env -split ';' | Where-Object { $_ }) -join "`n") + "`n")
        & $adb -s $Serial push "$run\env.txt" "$files/env.txt" | Out-Null
    } else { & $adb -s $Serial shell rm -f "$files/env.txt" }
}
$since = (& $adb -s $Serial shell "date '+%m-%d %H:%M:%S.000'").Trim()
$t = [Diagnostics.Stopwatch]::StartNew()
if (-not $KeepRunning) { & $adb -s $Serial shell am start -n org.trapport.trapteam/org.wwhdrecomp.wwhd.StartActivity | Out-Null }
$n = 0
foreach ($s in ($At -split ',')) {
    $w = [int]$s * 1000 - $t.ElapsedMilliseconds
    if ($w -gt 0) { Start-Sleep -Milliseconds $w }
    # only while this app is in front: nothing else of the phone is photographed
    $front = "$(& $adb -s $Serial shell dumpsys activity activities | Select-String 'ResumedActivity' | Select-Object -First 1)"
    if ($front -notmatch 'org.trapport.trapteam') { "second ${s}: the app is not in front"; continue }
    $n++
    & $adb -s $Serial shell screencap -p "$files/shot.png"
    & $adb -s $Serial pull "$files/shot.png" "$run\p$n.png" | Out-Null
    & $adb -s $Serial shell rm -f "$files/shot.png"
}
if ($n) {
    Add-Type -AssemblyName System.Drawing
    $b = New-Object Drawing.Bitmap 1600, ([int][Math]::Ceiling($n / 2) * 372); $g = [Drawing.Graphics]::FromImage($b)
    for ($i = 1; $i -le $n; $i++) {
        $im = [Drawing.Image]::FromFile("$run\p$i.png"); $h = [int](798 * $im.Height / $im.Width); $wd = 798
        if ($h -gt 368) { $wd = [int](368 * $im.Width / $im.Height); $h = 368 }
        $g.DrawImage($im, (($i - 1) % 2) * 802, [Math]::Floor(($i - 1) / 2) * 372, $wd, $h); $im.Dispose()
    }
    $b.Save("$run\phone_sheet.png"); $g.Dispose(); $b.Dispose()
}
$procId = "$(& $adb -s $Serial shell pidof org.trapport.trapteam)".Trim()
"running: $procId"
& $adb -s $Serial logcat -d -T $since -s wwhd:* AndroidRuntime:E DEBUG:F libc:F > "$run\phone_log.txt"
Get-Content "$run\phone_log.txt" | Where-Object { $_ -notmatch '\[mods\]|\[thread\] start|unimplemented|beginning of' } | Select-Object -Last $Tail | ForEach-Object { $_.Substring(6, [Math]::Min(210, [Math]::Max(0, $_.Length - 6))) }
