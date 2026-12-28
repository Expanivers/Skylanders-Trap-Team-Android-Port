# One row per level visited in the last levels.ps1 run: the frames dumped after it had loaded.
param([int]$First = 0, [int]$Rows = 6, [string]$Out = 'C:\TrapPort\run\levels.png')
Set-Location C:\TrapPort\run
Add-Type -AssemblyName System.Drawing
$ev = Select-String -Path err.txt -Pattern '\[levels\] frame (\d+): (\S+) loaded' | ForEach-Object { [pscustomobject]@{ F = [int]$_.Matches[0].Groups[1].Value; N = $_.Matches[0].Groups[2].Value.Split('/')[-1] } }
$go = Select-String -Path err.txt -Pattern '\[levels\] (?:frame (\d+): going|done at frame (\d+))' | ForEach-Object { [int]($_.Matches[0].Groups[1].Value + $_.Matches[0].Groups[2].Value) }
$pics = Get-ChildItem frame_*.png | Where-Object { $_.Name -match '^frame_(\d+)\.png$' } | ForEach-Object { [int]$matches[1] } | Sort-Object
$ev = @($ev | Where-Object N -ne 'mainmenubackground' | Select-Object -Skip $First -First $Rows)
if (-not $ev.Count) { "no levels in this range"; exit }
$b = New-Object Drawing.Bitmap 1600, ($ev.Count * 246); $g = [Drawing.Graphics]::FromImage($b); $font = New-Object Drawing.Font 'Arial', 12
$r = 0
foreach ($e in $ev) {
    $end = ($go | Where-Object { $_ -gt $e.F } | Select-Object -First 1); if (-not $end) { $end = 999999 }
    $p = @($pics | Where-Object { $_ -gt $e.F -and $_ -le $end + 20 } | Select-Object -Last 4)
    $g.DrawString("$($e.N)  loaded $($e.F), pictures $($p -join ' ')", $font, [Drawing.Brushes]::Yellow, 2, $r * 246 + 226)
    for ($i = 0; $i -lt $p.Count; $i++) { $im = [Drawing.Image]::FromFile("C:\TrapPort\run\frame_$($p[$i]).png"); $g.DrawImage($im, $i * 400, $r * 246, 396, 223); $im.Dispose() }
    $r++
}
$b.Save($Out); $g.Dispose(); $b.Dispose()
"$($ev.Count) levels: $(($ev | ForEach-Object { $_.N }) -join ' ')"
