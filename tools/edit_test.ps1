# Builds the PC version, plays into tutorial_b and tests the editor (run\frame_*_present.png).
param([string]$Edit = '1950:money=5000;level=5;unlock', [string]$Save = 'edit1', [string]$Env = 'WWHD_TEST_EDITOR=1', [string]$Overlay = 'open@2300', [int]$To = 2400)
. C:\TrapPort\tools\env.ps1 *> $null
cmake --build C:/TrapPort/build/win --target wwhd -j 7 2>$null | Select-String 'error|FAILED|undefined' | Select-Object -First 24 | ForEach-Object { $_.Line }
if ($LASTEXITCODE) { 'build failed'; exit 1 }
$s = "C:\TrapPort\savetest\$Save"; New-Item -ItemType Directory -Force $s | Out-Null
$env:WWHD_TEST_EDIT = $Edit
$press = '300-304:0100,320-324:0100,340-344:0100,380-384:8000,520-524:8000,580-584:8000,' + ((900..1900 | Where-Object { $_ % 60 -eq 0 } | ForEach-Object { "$_-$($_+4):2000,$($_+30)-$($_+34):8000" }) -join ',')
powershell -NoProfile -ExecutionPolicy Bypass -File C:\TrapPort\tools\run_pc.ps1 -Seconds 130 -Save $s -Frames "1900,2150,$($To - 20)" -Press $press -Tail 300 -Env "WWHD_DUMP_PRESENT=1;WWHD_TOUCH_PAD=1;WWHD_TEST_LEVELS=tutorial/tutorial_b/tutorial_b;WWHD_TEST_OVERLAY=$Overlay;WWHD_EXIT_AT_FRAME=$To;$Env" |
    Where-Object { $_ -match '\[edit\]|\[gate\]|CRASH|exited|still|levels\].*loaded' } | Select-Object -Last 70
