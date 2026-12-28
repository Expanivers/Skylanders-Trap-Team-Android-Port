# Configures (first time) and builds the PC version: build\win\wwhd.exe. Log: build\win.log
param([int]$Jobs = 7)
. C:\TrapPort\tools\env.ps1 *> $null
$b = 'C:\TrapPort\build\win'; $log = 'C:\TrapPort\build\win.log'
New-Item -ItemType Directory -Force $b | Out-Null
if (-not (Test-Path "$b\build.ninja")) {
    cmake -S C:/TrapPort/swap -B C:/TrapPort/build/win -G Ninja -DCMAKE_BUILD_TYPE=Release `
        '-DCMAKE_C_COMPILER=C:/Program Files/LLVM/bin/clang.exe' '-DCMAKE_CXX_COMPILER=C:/Program Files/LLVM/bin/clang++.exe' `
        -DWWHD_BUNDLED_DEPS=ON -DGEN_DIR=C:/TrapPort/gen -DVulkan_INCLUDE_DIR=C:/TrapPort/vulkan/include `
        -DVulkan_LIBRARY=C:/TrapPort/vulkan/vulkan-1.lib `
        '-DCMAKE_EXE_LINKER_FLAGS=-Wl,/errorlimit:0 -Wl,/MAP:C:/TrapPort/build/win/wwhd.map' *> C:\TrapPort\build\configure.log
    if ($LASTEXITCODE) { "configure failed"; Get-Content C:\TrapPort\build\configure.log -Tail 30; exit 1 }
}
# one build at a time: several people work in this folder
$mutex = New-Object Threading.Mutex $false, 'TrapPortBuild'
try { [void]$mutex.WaitOne() } catch [Threading.AbandonedMutexException] {}
$t = [Diagnostics.Stopwatch]::StartNew()
cmake --build $b --target wwhd -j $Jobs *> $log
$code = $LASTEXITCODE
$mutex.ReleaseMutex()
"build exit $code after $([int]$t.Elapsed.TotalSeconds) s"
if ($code) { Select-String $log -Pattern 'error|undefined symbol' | Select-Object -First 40 | ForEach-Object { $_.Line.Substring(0, [Math]::Min(260, $_.Line.Length)) }; exit 1 }
