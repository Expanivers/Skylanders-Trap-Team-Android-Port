# Links once with every undefined symbol listed, adds stubs for absent Zelda functions, links again.
. C:\TrapPort\tools\env.ps1 *> $null
$log = 'C:\TrapPort\build\link.log'
Set-Location C:\TrapPort\build\win
cmake '-DCMAKE_EXE_LINKER_FLAGS=-Wl,/errorlimit:0' . *> $null
cmake --build . --target wwhd -j 7 > $log
$u = Select-String -Path $log -Pattern 'undefined symbol: (.+)$' | ForEach-Object { $_.Matches[0].Groups[1].Value.Trim() } | Sort-Object -Unique
$z = @($u | Where-Object { $_ -match '^f_[0-9A-F]{8}(_orig)?$' })
"undefined: $(@($u).Count), absent game functions: $($z.Count)"
"other:"; $u | Where-Object { $_ -notmatch '^f_[0-9A-F]{8}(_orig)?$' } | Select-Object -First 40
if ($z.Count) {
    $extra = 'C:\TrapPort\tools\absent_extra.txt'
    $have = if (Test-Path $extra) { Get-Content $extra } else { @() }
    [IO.File]::WriteAllLines($extra, [string[]](@($have) + $z | Sort-Object -Unique))
    $c = $z | ForEach-Object { "void $_(Cpu* __restrict c) { ppc_unimplemented(c, 0x$($_.Substring(2,8))u, 0); }" }
    [IO.File]::AppendAllText('C:\TrapPort\gen\code_zz_absent.c', (($c -join "`n") + "`n"))
    cmake --build . --target wwhd -j 7 > $log
    Select-String -Path $log -Pattern 'error' | Select-Object -First 20 | ForEach-Object { $_.Line }
}
Get-ChildItem wwhd.exe -ErrorAction SilentlyContinue | Select-Object Length, LastWriteTime
