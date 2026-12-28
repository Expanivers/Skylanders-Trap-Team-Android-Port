# Plays on the phone by touch: play.ps1 'A;wait 3;shot;up 2000;X;...'
# Buttons by name (tap), "NAME ms" holds, "up/down/left/right ms" pushes the left stick, "wait s", "shot".
# Every touch and picture first checks that the game is in front; otherwise it stops.
param([string]$Do, [string]$Serial = 'PHONE-IP:5555', [int]$Tail = 6, [string]$Out = 'C:\TrapPort\run\play.png')
$adb = 'C:\Android\Sdk\platform-tools\adb.exe'; $run = 'C:\TrapPort\run'
$files = '/sdcard/Android/data/org.trapport.trapteam/files'
$W = 2340; $H = 1080
# touch_pad.cpp: x in heights from the left, negative from the right edge
$pad = @{ A = @(-0.13, 0.62); B = @(-0.29, 0.78); X = @(-0.29, 0.46); Y = @(-0.45, 0.62); L = @(0.13, 0.27); ZL = @(0.30, 0.27)
    R = @(-0.13, 0.25); ZR = @(-0.30, 0.25); MINUS = @(0.72, 0.07); PLUS = @(-0.72, 0.07); DUP = @(0.66, 0.66); DDOWN = @(0.66, 0.82)
    DLEFT = @(0.58, 0.74); DRIGHT = @(0.74, 0.74); MENU = @(0.24, 0.07); VIEW = @(0.06, 0.06); STICK = @(0.30, 0.70); FIG = @(0.44, 0.095) }
function Get-Point($n) { $q = $pad[$n]; $x = $q[0] * $H; if ($x -lt 0) { $x += $W }; @([int]$x, [int]($q[1] * $H)) }
function Test-Front { "$(& $adb -s $Serial shell dumpsys activity activities | Select-String 'ResumedActivity' | Select-Object -First 1)" -match 'org.trapport.trapteam' }
$since = (& $adb -s $Serial shell "date '+%m-%d %H:%M:%S.000'").Trim(); $n = 0
foreach ($step in ($Do -split ';' | ForEach-Object { $_.Trim() } | Where-Object { $_ })) {
    $name, $arg = $step -split '\s+', 2
    if ($name -eq 'wait') { Start-Sleep -Milliseconds ([int](1000 * [double]::Parse($arg, [Globalization.CultureInfo]::InvariantCulture))); continue }
    if (-not (Test-Front)) { "stopped before '$step': the game is not in front"; break }
    if ($name -eq 'shot') {
        $n++
        & $adb -s $Serial shell screencap -p "$files/shot.png"
        & $adb -s $Serial pull "$files/shot.png" "$run\p$n.png" 2>$null | Out-Null
        & $adb -s $Serial shell rm -f "$files/shot.png"
    } elseif ($name -eq 'at') {  # at x,y - overlay units (the screen is 820 high)
        $x, $y = $arg -split ',' | ForEach-Object { [int]([double]$_ * $H / 820) }
        & $adb -s $Serial shell input swipe $x $y $x $y 90
    } elseif ($name -eq 'drag') {  # drag x1,y1,x2,y2,ms
        $v = $arg -split ','; $c = 0..3 | ForEach-Object { [int]([double]$v[$_] * $H / 820) }
        & $adb -s $Serial shell input swipe $c[0] $c[1] $c[2] $c[3] $v[4]
    } elseif ($name -in 'up', 'down', 'left', 'right') {
        $q = Get-Point 'STICK'; $d = 170
        $to = switch ($name) { up { @($q[0], ($q[1] - $d)) } down { @($q[0], ($q[1] + $d)) } left { @(($q[0] - $d), $q[1]) } right { @(($q[0] + $d), $q[1]) } }
        $ms = if ($arg) { $arg } else { 800 }
        # down, move, hold, up: the stick stays pushed for the whole time
        & $adb -s $Serial shell "input motionevent DOWN $($q[0]) $($q[1]); input motionevent MOVE $($to[0]) $($to[1]); sleep $([math]::Round([int]$ms / 1000, 2).ToString([Globalization.CultureInfo]::InvariantCulture)); input motionevent UP $($to[0]) $($to[1])"
    } else {
        $q = Get-Point $name.ToUpper(); $ms = if ($arg) { $arg } else { 120 }
        & $adb -s $Serial shell input swipe $q[0] $q[1] $q[0] $q[1] $ms
    }
}
if ($n) {
    Add-Type -AssemblyName System.Drawing
    $b = New-Object Drawing.Bitmap 1600, ([int][Math]::Ceiling($n / 2) * 372); $g = [Drawing.Graphics]::FromImage($b)
    for ($i = 1; $i -le $n; $i++) { $im = [Drawing.Image]::FromFile("$run\p$i.png"); $g.DrawImage($im, (($i - 1) % 2) * 802, [Math]::Floor(($i - 1) / 2) * 372, 798, 368); $im.Dispose() }
    $b.Save($Out); $g.Dispose(); $b.Dispose()
}
"running: $(& $adb -s $Serial shell pidof org.trapport.trapteam)"
& $adb -s $Serial logcat -d -T $since -s wwhd:* AndroidRuntime:E DEBUG:F libc:F 2>$null | Where-Object { $_ -match 'swaps|FATAL|CRASH|Fatal|perf|interp|portal|SAVE|audio' } | Select-Object -Last $Tail | ForEach-Object { $_.Substring(6, [Math]::Min(180, $_.Length - 6)) }
