# A level with the cheats' test switches: life_test.ps1 -Env 'K=V|K=V' [-To frame] [-Frames ...] [-Match regex] [-NoBuild]
param([string]$Env = '', [int]$To = 1900, [string]$Frames = '1500,1700,1890', [string]$Match = '\[life\]|\[state\]', [int]$Lines = 30, [switch]$NoBuild, [string]$Map = 'wildwoods/ww1/ww1', [string]$Name = 'life')
. C:\TrapPort\tools\env.ps1 *> $null
if (-not $NoBuild) {
    cmake --build C:/TrapPort/build/win --target wwhd -j 7 2>$null | Select-String 'error:|undefined|FAILED' | Select-Object -First 12 | % Line
    if ($LASTEXITCODE) { 'build failed'; exit 1 }
}
Get-ChildItem env:WWHD_* | % { Remove-Item "env:$($_.Name)" }
$d = "C:\TrapPort\run\$Name"; $s = "C:\TrapPort\savetest\$Name"; New-Item -ItemType Directory -Force $d, "$s\st" | Out-Null
$env:WWHD_SETTINGS = "$d\s.ini"; $env:WWHD_STATE_DIR = "$s\st"; $env:WWHD_AUDIO_VOLUME = '0'; $env:WWHD_TEST_LEVELS = $Map; $env:WWHD_TEST_LEVEL_FRAMES = '9000'; $env:WWHD_EXIT_AT_FRAME = "$To"; $env:WWHD_DUMP_FRAMES = $Frames
$env:WWHD_PRESS = '520-524:8000,580-584:8000,720-724:8000,750-754:2000,780-784:8000,' + ((900..1600 | ? { $_ % 60 -eq 0 } | % { "$_-$($_+4):2000,$($_+20)-$($_+24):8000" }) -join ',')
foreach ($kv in $Env -split '\|') { if ($kv) { $k, $v = $kv -split '=', 2; Set-Item "env:$k" $v } }
$p = Start-Process C:\TrapPort\build\win\wwhd.exe -ArgumentList "--game C:\TrapPort\game --save $s" -WorkingDirectory $d -PassThru -RedirectStandardError "$d\err.txt" -RedirectStandardOutput "$d\out.txt"; $null = $p.Handle
if (-not $p.WaitForExit(100000)) { $p.Kill(); 'stopped' }; "exit $($p.ExitCode)"
Get-Content "$d\err.txt" | ? { $_ -match "$Match|CRASH|fatal" } | Select-Object -Last $Lines | % { $_.Substring(0, [Math]::Min(230, $_.Length)) }
