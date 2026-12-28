# Runs the app in the emulator with settings from env.txt (NAME=value separated by ;), takes pictures at the
# given seconds and makes run\emu_sheet.png. Only ever talks to the emulator on port 5580, never to a phone.
param([string]$Env = '', [string]$At = '40,55,70', [string]$Out = 'C:\TrapPort\run\emu_sheet.png', [int]$Tail = 14, [switch]$Fresh)
$adb = 'C:\Android\Sdk\platform-tools\adb.exe'; $dev = 'emulator-5580'
$files = '/sdcard/Android/data/org.trapport.trapteam/files'
& $adb -s $dev shell am force-stop org.trapport.trapteam
if ($Fresh) { & $adb -s $dev shell "rm -rf $files/save/* $files/config/*/settings.ini" }
[IO.File]::WriteAllText('C:\TrapPort\run\env.txt', (($Env -split ';' | Where-Object { $_ }) -join "`n") + "`n")
& $adb -s $dev push C:\TrapPort\run\env.txt "$files/env.txt" | Out-Null
& $adb -s $dev logcat -c
$t = [Diagnostics.Stopwatch]::StartNew()
& $adb -s $dev shell am start -n org.trapport.trapteam/org.wwhdrecomp.wwhd.StartActivity | Out-Null
$n = 0
foreach ($s in ($At -split ',')) {
    $w = [int]$s * 1000 - $t.ElapsedMilliseconds
    if ($w -gt 0) { Start-Sleep -Milliseconds $w }
    $n++
    & $adb -s $dev shell screencap -p /data/local/tmp/s.png
    & $adb -s $dev pull /data/local/tmp/s.png "C:\TrapPort\run\e$n.png" | Out-Null
}
Add-Type -AssemblyName System.Drawing
$b = New-Object Drawing.Bitmap 1600, ([int][Math]::Ceiling($n / 2) * 364); $g = [Drawing.Graphics]::FromImage($b)
for ($i = 1; $i -le $n; $i++) { $im = [Drawing.Image]::FromFile("C:\TrapPort\run\e$i.png"); $g.DrawImage($im, (($i - 1) % 2) * 802, [Math]::Floor(($i - 1) / 2) * 364, 798, 360); $im.Dispose() }
$b.Save($Out); $g.Dispose(); $b.Dispose()
"running: $(& $adb -s $dev shell pidof org.trapport.trapteam)"
& $adb -s $dev logcat -d -s wwhd:* AndroidRuntime:E DEBUG:F libc:F > C:\TrapPort\run\emu_log.txt
Get-Content C:\TrapPort\run\emu_log.txt | Where-Object { $_ -match 'levels\]|FATAL|CRASH|Fatal|swaps|\[surfaces|BC|error|lost' } | Select-Object -Last $Tail | ForEach-Object { $_.Substring(6, [Math]::Min(190, $_.Length - 6)) }
