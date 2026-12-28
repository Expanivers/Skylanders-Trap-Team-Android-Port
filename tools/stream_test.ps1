# Builds the PC version and jumps about in a level, so that new parts are loaded; reports the hitches of two
# games run one after the other with different switches (-A, -B; the first is the default way).
param([string]$A = 'X=1', [string]$B = 'WWHD_SLOW_UNTILE=1', [string]$Map = 'wildwoods/ww1/ww1', [int]$To = 2420, [switch]$NoBuild, [switch]$Together, [string]$Frames = '1700,2240',
      [string]$Warp = '1900:-1162,-3263,450%1980:-587,3233,4460%2060:2881,-5687,-60%2140:-1162,-3263,450%2220:-428,2904,4450%2300:2881,-5687,-60')
. C:\TrapPort\tools\env.ps1 *> $null
if (-not $NoBuild) {
    cmake --build C:/TrapPort/build/win --target wwhd -j 7 2>$null | Select-String 'error|FAILED|undefined' | Select-Object -First 24 | ForEach-Object { $_.Line }
    if ($LASTEXITCODE) { 'build failed'; exit 1 }
}
Get-ChildItem env:WWHD_* | ForEach-Object { Remove-Item "env:$($_.Name)" }
$env:WWHD_PRESS = '300-304:0100,320-324:0100,340-344:0100,380-384:8000,520-524:8000,580-584:8000,' + ((900..1600 | Where-Object { $_ % 60 -eq 0 } | ForEach-Object { "$_-$($_+4):2000,$($_+20)-$($_+24):8000" }) -join ',')
$env:WWHD_TEST_LEVELS = $Map; $env:WWHD_TEST_LEVEL_FRAMES = '3000'; $env:WWHD_TEST_WARP = $Warp; $env:WWHD_HITCH_LOG = '1'; $env:WWHD_DUMP_FRAMES = $Frames; $env:WWHD_EXIT_AT_FRAME = "$To"
$run = foreach ($n in 'a', 'b') {
    $e = if ($n -eq 'a') { $A } else { $B }
    if (-not $e) { continue }
    $d = "C:\TrapPort\run\stream_$n"; $s = "C:\TrapPort\savetest\stream_$n"
    New-Item -ItemType Directory -Force $d, $s | Out-Null
    $env:WWHD_SETTINGS = "$d\settings.ini"; $env:WWHD_STATE_DIR = "$s\st"
    $names = foreach ($kv in $e -split ';') { $k, $v = $kv -split '=', 2; Set-Item "env:$k" $v; $k }
    $p = Start-Process C:\TrapPort\build\win\wwhd.exe -ArgumentList "--game C:\TrapPort\game --save $s" -WorkingDirectory $d -PassThru -RedirectStandardError "$d\err.txt" -RedirectStandardOutput "$d\out.txt"
    $null = $p.Handle
    $names | ForEach-Object { Remove-Item "env:$_" }
    if (-not $Together) { if (-not $p.WaitForExit(120000)) { $p.Kill() } }
    @{ n = $n; e = $e; d = $d; p = $p }
}
foreach ($r in $run) {
    if (-not $r.p.WaitForExit(130000)) { $r.p.Kill(); 'stopped' }
    "== $($r.n): $($r.e) (exit $($r.p.ExitCode))"
    $l = Get-Content "$($r.d)\err.txt"
    $l | Where-Object { $_ -match '\[untile\]|CRASH|fatal' } | Select-Object -Last 5
    $h = $l | Where-Object { $_ -match '\[hitch\] frame (\d+)' -and [int]$matches[1] -ge 1890 }
    "hitches after frame 1890: $(@($h).Count)"
    $h | Sort-Object { [double]([regex]::Match($_, ': ([\d.]+) ms').Groups[1].Value) } -Descending | Select-Object -First 14
}

