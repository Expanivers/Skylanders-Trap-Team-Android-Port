# Builds the PC version and takes a picture of the figure menu (run\menu.png), as on a phone's wide screen.
param([string]$Portal = 'Blast Zone/Magna Charge', [string]$Env = '', [switch]$NoBuild)
if (-not $NoBuild) {
    . C:\TrapPort\tools\env.ps1 *> $null
    cmake --build C:/TrapPort/build/win --target wwhd -j 7 2>$null | Select-String 'error|FAILED|undefined' | Select-Object -First 20 | ForEach-Object { $_.Line }
    if ($LASTEXITCODE) { "build failed"; exit 1 }
}
$s = 'C:\TrapPort\savetest\figmenu'; New-Item -ItemType Directory -Force $s | Out-Null
Remove-Item C:\TrapPort\run\menu*.png -ErrorAction SilentlyContinue
powershell -NoProfile -ExecutionPolicy Bypass -File C:\TrapPort\tools\run_pc.ps1 -Seconds 60 -Save $s -Frames '505,620' -Press '300-304:0100,320-324:0100,340-344:0100,380-384:8000' -Tail 60 -Env "WWHD_DUMP_PRESENT=1;WWHD_TOUCH_PAD=1;WWHD_TEST_OVERLAY=open@530;WWHD_TEST_PORTAL=510:$Portal;WWHD_EXIT_AT_FRAME=640;$Env" | Where-Object { $_ -match 'exited|still|overlay|portal|CRASH' }
Get-ChildItem C:\TrapPort\run\*.png | Where-Object { $_.LastWriteTime -gt (Get-Date).AddSeconds(-70) } | Select-Object Name, Length | Format-Table
