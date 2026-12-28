# Do the savings of gfx/vulkan (tile_passes) change the picture? Every other frame is drawn with them; neighbours (old against new) must differ
# no more than frames two apart (same way of drawing, twice the movement). Prints both for each group of pictures.
param([string]$Level = 'Level_313_Tutorial', [string]$Name = 'tile', [int[]]$At = @(1500, 2300, 2650), [int]$Seconds = 70, [string]$Extra = '', [string]$Env = '', [string]$Mode = '2', [string]$Res = '2')
$f = $At | ForEach-Object { $b = $_; 0..5 | ForEach-Object { $b + $_ * 2 } }   # the game draws every second TV frame
& C:\TrapPort\tools\state_run.ps1 -Name $Name -Level $Level -Seconds $Seconds -Exit ($f[-1] + 6) -Tail 0 -Extra $Extra -Frames ($f -join ',') -Env "WWHD_RES_SCALE=$Res;WWHD_VK_NARROW_BARRIERS=1;WWHD_VK_TILE_PASSES=$Mode;$Env" | Out-Null
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices;
public static class PicDiff {
  static byte[] L(string f, out int w, out int h) { using (var b = new Bitmap(f)) { w = b.Width; h = b.Height; var d = b.LockBits(new Rectangle(0,0,w,h), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb); var r = new byte[d.Stride*h]; Marshal.Copy(d.Scan0, r, 0, r.Length); b.UnlockBits(d); return r; } }
  public static double[] D(string a, string b) { int w,h,x,y; var p = L(a, out w, out h); var q = L(b, out x, out y); long s = 0, n = 0; for (int i = 0; i < p.Length; i++) { if (i%4 == 3) continue; int d = Math.Abs(p[i]-q[i]); s += d; if (d > 24) n++; } return new double[]{ s/(p.Length*0.75), n*100.0/(p.Length*0.75) }; } }
'@
$r = "C:\TrapPort\run\st_$Name"
foreach ($b in $At) {
    $p = 0..5 | ForEach-Object { "$r\frame_$($b + $_ * 2).png" } | Where-Object { Test-Path $_ }
    if ($p.Count -lt 6) { "$b missing pictures ($($p.Count))"; continue }
    $one = 0..4 | ForEach-Object { , [PicDiff]::D($p[$_], $p[$_ + 1]) }; $two = 0..3 | ForEach-Object { , [PicDiff]::D($p[$_], $p[$_ + 2]) }
    '{0} {1}: old/new mean {2}  over24 {3} %   |   same way mean {4}  over24 {5} %' -f $Level, $b, (($one | % { $_[0].ToString('0.00') }) -join ' '), (($one | % { $_[1].ToString('0.0') }) -join ' '), (($two | % { $_[0].ToString('0.00') }) -join ' '), (($two | % { $_[1].ToString('0.0') }) -join ' ')
}
Select-String "$r\err.txt" -Pattern 'fatal|crash|VK_ERROR|exception|unimplemented' | Select-Object -First 5 | ForEach-Object { $_.Line }

