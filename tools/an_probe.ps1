# A run with the variable probe (hle/probe.cpp) in folders of its own. -Probe: commands, see there. -From/-To: A every 60 frames.
param([string]$Probe = '', [int]$Seconds = 60, [string]$Frames = '', [int]$To = 6000, [string]$Extra = '', [string]$Env = '', [int]$Tail = 60,
      [string]$Save = 'C:\TrapPort\build\probe\save', [switch]$Start, [switch]$KeepExe, [switch]$Capped)
$env:WWHD_PROBE = $Probe
if ($Capped) { Remove-Item env:WWHD_UNCAPPED -ErrorAction SilentlyContinue } else { $env:WWHD_UNCAPPED = '1' }
$p = @('90-94:0400', '110-114:0400', '130-134:0400', '170-174:8000')
if (-not $Start) { for ($f = 300; $f -lt $To; $f += 60) { $p += "$f-$($f + 4):8000" } }
if ($Extra) { $p += $Extra }
$run = 'C:\TrapPort\build\probe\run'
$a = @{ Seconds = $Seconds; Frames = $Frames; Press = ($p -join ','); Save = $Save; Run = $run; Env = $Env; Tail = 0 }
if ($KeepExe) { $a.KeepExe = $true }
& C:\TrapPort\tools\run_pc.ps1 @a
Select-String "$run\err.txt" -Pattern '\[probe\]|\[life\]|\[gate\]|\[villain\]|\[skip\]|\[start\]|\[levels\]|\[portal\]|fatal|crash|unimplemented|exception' | Select-Object -Last $Tail | ForEach-Object { $_.Line.Substring(0, [Math]::Min(400, $_.Line.Length)) }
