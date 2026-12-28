# Syntax-checks the changed runtime files in parallel and times one game code file.
$clang = 'C:\Program Files\LLVM\bin\clang.exe'
$s = 'C:\TrapPort\swap\runtime'
$log = 'C:\TrapPort\checklog'
New-Item -ItemType Directory -Force $log | Out-Null
$cemu = "$s\third_party\cemu"
$base = "-std=c++20 -fsyntax-only -w -ferror-limit=12 -DNOMINMAX -D_CRT_SECURE_NO_WARNINGS -D_USE_MATH_DEFINES -DWWHD_HAS_VULKAN=1 -DWWHD_SDL_HOST=1 -DENABLE_VULKAN=1 -DVK_NO_PROTOTYPES -I$s\include -I$s\src -I$s\src\gx2 -I$cemu -I$cemu\Cafe -I$s\third_party\fmt\include -I$s\third_party\metal-cpp -IC:\TrapPort\vulkan\include -IC:\TrapPort\build\win\_deps\sdl3-src\include -I$s\third_party\imgui -IC:\TrapPort\build\win\_deps\glslang-src -IC:\TrapPort\build\win\glslang-include -IC:\TrapPort\build\win\_deps\zlib-src -IC:\TrapPort\build\win\_deps\zlib-build -IC:\TrapPort\build\win\_deps\lz4-src\lib"
$files = 'hle\swap_misc.cpp','hle\portal.cpp','hle\fs.cpp','hle\coreinit_mem.cpp','hle\ax.cpp','threads.cpp','overlay\touch_pad.cpp','overlay\overlay.cpp','platform\input_sdl.cpp','main.cpp','interp.cpp','aspect.cpp','core.cpp','gfx\vulkan\backend.cpp','gx2\gx2_core.cpp','gx2\gx2_state.cpp','gx2\gx2_resources.cpp'
$procs = foreach ($f in $files) {
    $inc = if ($f -match '^g[xf]') { "-include $cemu\cemu_shim.h" } else { '' }
    $n = $f -replace '\\', '_'
    Start-Process $clang -ArgumentList "$base $inc $s\src\$f" -NoNewWindow -PassThru -RedirectStandardError "$log\$n.txt"
}
$sw = [Diagnostics.Stopwatch]::StartNew()
$g = Start-Process $clang -ArgumentList "-std=c11 -c -O2 -ffp-contract=off -fno-strict-aliasing -w -I$s\include -IC:\TrapPort\gen C:\TrapPort\gen\code_050.c -o $log\code_050.obj" -NoNewWindow -PassThru -RedirectStandardError "$log\game.txt"
$g.WaitForExit(); "game file: $([int]$sw.Elapsed.TotalSeconds) s"
$procs | ForEach-Object { $_.WaitForExit() }
Get-ChildItem $log -Filter *.txt | ForEach-Object { $t = Get-Content $_.FullName; if ($t) { "=== $($_.Name)"; $t | Select-String 'error' | Select-Object -First 8 | ForEach-Object { $_.Line } } }
