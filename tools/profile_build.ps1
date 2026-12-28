# The PC version with counters in the game code (build\prof\wwhd.exe), for profile-guided optimization of the phone version.
# tools\profile_run.ps1 plays with it and makes gen\game.profdata, which swap\CMakeLists.txt uses for the game code.
param([int]$Jobs = 4)
(Get-Process -Id $PID).PriorityClass = 'Idle'
. C:\TrapPort\tools\env.ps1 *> $null
$b = 'C:\TrapPort\build\prof'; New-Item -ItemType Directory -Force $b | Out-Null
if (-not (Test-Path "$b\build.ninja")) {
    cmake -S C:/TrapPort/swap -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release `
        '-DCMAKE_C_COMPILER=C:/Program Files/LLVM/bin/clang.exe' '-DCMAKE_CXX_COMPILER=C:/Program Files/LLVM/bin/clang++.exe' `
        -DWWHD_BUNDLED_DEPS=ON -DGEN_DIR=C:/TrapPort/gen -DVulkan_INCLUDE_DIR=C:/TrapPort/vulkan/include -DVulkan_LIBRARY=C:/TrapPort/vulkan/vulkan-1.lib `
        '-DSWAP_GAME_OPT=-O1;-fprofile-instr-generate' '-DCMAKE_EXE_LINKER_FLAGS=-fprofile-instr-generate -Wl,/errorlimit:0' *> C:\TrapPort\build\prof_configure.log
    if ($LASTEXITCODE) { 'configure failed'; Get-Content C:\TrapPort\build\prof_configure.log -Tail 20; exit 1 }
}
$t = [Diagnostics.Stopwatch]::StartNew()
cmake --build $b --target wwhd -j $Jobs *> C:\TrapPort\build\prof.log
"profile build exit $LASTEXITCODE after $([int]$t.Elapsed.TotalSeconds) s"
