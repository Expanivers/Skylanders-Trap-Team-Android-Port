# One run for the save state tests, faster than real time: A until the game mode menu, then the level -Level by the
# probe's "Change Level" at frame -At. Own folders run\st_<Name> and savetest\st_<Name>. Shows the [state] lines.
# -Same: '2401,2503,2603': how far each picture is from the first (mean difference of 2304 points, 0 to 255).
# -Save: the save folder of another test.  -Resume: only as far as the title screen's menu, no level; -NoPress: no buttons at all, the start as a player sees it (quick start). -Env: more variables, "A=1;B=2" (values may contain ; no).
param([string]$Name = 'a', [int]$Seconds = 55, [string]$Env = '', [string]$Frames = '', [string]$Level = 'Level_302_ChompyWurm', [int]$At = 1060,
      [string]$Probe = '', [string]$Keys = '', [string]$Extra = '', [switch]$Resume, [switch]$NoPress, [switch]$KeepExe, [switch]$Capped, [int]$Tail = 40, [string]$Exit = '',
      [string]$Same = '', [string]$Save = '')
Get-ChildItem env:WWHD_* | ForEach-Object { Remove-Item "env:$($_.Name)" }
if (-not $Capped) { $env:WWHD_UNCAPPED = '1' }
$env:WWHD_AUDIO_VOLUME = '0'; $env:WWHD_AUTO_SKIP = '1'
$run = "C:\TrapPort\run\st_$Name"; $save = if ($Save) { "C:\TrapPort\savetest\st_$Save" } else { "C:\TrapPort\savetest\st_$Name" }
New-Item -ItemType Directory -Force $run, "$save\st" | Out-Null
$env:WWHD_STATE_DIR = "$save\st"
$p = @('90-94:0400', '110-114:0400', '130-134:0400', '170-174:8000')
$to = if ($Resume) { 0 } else { $At + 40 }
if (-not $NoPress) { for ($f = 300; $f -lt $to; $f += 60) { $p += "$f-$($f + 4):8000" } }
if (-not $Resume -and $Level) { $Probe = "$($At):ref Change Level=$Level;$Probe" }
if ($Probe) { $env:WWHD_PROBE = $Probe.Trim(';') }
if ($Keys) { $env:WWHD_KEYS = $Keys }
if ($Exit) { $env:WWHD_EXIT_AT_FRAME = $Exit }
if ($Extra) { $p += $Extra }
$a = @{ Seconds = $Seconds; Frames = $Frames; Press = $(if ($NoPress) { '' } else { $p -join ',' }); Save = $save; Run = $run; Env = $Env; Tail = 0 }
if ($KeepExe) { $a.KeepExe = $true }
& C:\TrapPort\tools\run_pc.ps1 @a
Select-String "$run\err.txt" -Pattern '\[state\]|\[probe\]|fatal|crash|unimplemented|exception' | Select-Object -Last $Tail | ForEach-Object { $_.Line.Substring(0, [Math]::Min(330, $_.Line.Length)) }
if ($Same) {
    Add-Type -AssemblyName System.Drawing
    function Read-Points([string]$f) {
        $b = [Drawing.Bitmap]::FromFile("$run\frame_$f.png")
        $v = for ($y = 0; $y -lt 36; $y++) { for ($x = 0; $x -lt 64; $x++) { $c = $b.GetPixel(($x + 0.5) * $b.Width / 64, ($y + 0.5) * $b.Height / 36); $c.R; $c.G; $c.B } }
        $b.Dispose(); $v
    }
    $n = $Same -split ','; $ref = Read-Points $n[0]
    foreach ($f in $n[1..99]) { $q = Read-Points $f; $d = 0; for ($i = 0; $i -lt $ref.Count; $i++) { $d += [Math]::Abs($ref[$i] - $q[$i]) }; "picture $f against $($n[0]): $([Math]::Round($d / $ref.Count, 2))" }
}
