# Builds the native libraries of the Android app (arm64-v8a) with the NDK: Windows PowerShell 5.1
# port of build_native.sh. The game becomes libmain.so; it is stripped and copied with libSDL3.so,
# libc++_shared.so and the AdrenoTools hooks to app\libs\arm64-v8a for Gradle.
#
# usage: powershell -ExecutionPolicy Bypass -File build_native.ps1 [-Sdk DIR] [-GenDir DIR] [-Out DIR] [-Jobs N] [-Cpu NAME]
#   -Cpu generic (default) runs on any arm64 phone; another value is passed to clang as -mcpu=NAME
#   and gets its own build folder, so that switching never reuses the other one's flags.
# The libraries contain the recompiled game: keep them and the APK to yourself.
param(
    [string]$Sdk = 'C:\Android\Sdk',
    [string]$GenDir = 'C:\TrapPort\gen',
    [string]$Out = 'C:\TrapPort\build\android',
    [ValidateRange(1, 256)][int]$Jobs = 6,
    [string]$Cpu = 'generic',
    [ValidateSet('arm64-v8a', 'x86_64')][string]$Abi = 'arm64-v8a',
    [switch]$GameOnly  # only the translated game code (the long part), nothing is copied
    # Abi x86_64: emulator test build, to app\libs-test
)

$ndkVersion = '30.0.16248370'  # the same as ndkVersion in app\build.gradle
$api = 33                      # Android 13: bionic backtrace() (crash logs)
$envScript = 'C:\TrapPort\tools\env.ps1'

function ConvertTo-CMakePath([string]$path) { $path.Replace('\', '/') }

function Find-Library([string]$root, [string]$name) {
    $file = Get-ChildItem -LiteralPath $root -Recurse -File -Filter $name | Select-Object -First 1
    if (-not $file) { throw "missing $name below $root" }
    $file.FullName
}

# Runs a program with its standard output appended to the log; its error output goes to the console.
function Invoke-Logged([string]$what, [string]$exe, [string[]]$arguments, [string]$log) {
    $ErrorActionPreference = 'Continue'  # error output of a native program is not a failure by itself
    & $exe $arguments | Out-File -LiteralPath $log -Append -Encoding utf8
    if ($LASTEXITCODE -ne 0) {
        $code = $LASTEXITCODE
        Get-Content -LiteralPath $log -Tail 40 | Out-Host
        throw "$what failed (exit code $code), log: $log"
    }
}

$savedEnv = @{}
Get-ChildItem env: | ForEach-Object { $savedEnv[$_.Name] = $_.Value }
$exitCode = 0
try {
    $ErrorActionPreference = 'Stop'
    $root = Split-Path -Parent $PSScriptRoot
    $ndk = Join-Path $Sdk "ndk\$ndkVersion"
    $toolchain = Join-Path $ndk 'build\cmake\android.toolchain.cmake'
    $prebuilt = Join-Path $ndk 'toolchains\llvm\prebuilt\windows-x86_64'
    $strip = Join-Path $prebuilt 'bin\llvm-strip.exe'
    if (-not (Test-Path -LiteralPath $toolchain)) { throw "no NDK at $ndk (sdkmanager --install `"ndk;$ndkVersion`")" }
    if (-not (Test-Path -LiteralPath $strip)) { throw "missing $strip" }
    foreach ($f in 'table.c', 'imports.c', 'code_000.c') {
        if (-not (Test-Path -LiteralPath (Join-Path $GenDir $f))) { throw "no generated code in $GenDir ($f is missing)" }
    }
    if (-not (Test-Path -LiteralPath $envScript)) { throw "missing $envScript" }

    # CMake, Ninja, Git and Python on PATH. The compiler is the NDK's (toolchain file): drop what
    # vcvars or the caller set for other compilers.
    $ErrorActionPreference = 'Continue'
    . $envScript
    $ErrorActionPreference = 'Stop'
    foreach ($name in 'INCLUDE', 'LIB', 'LIBPATH', 'CL', '_CL_', 'CC', 'CXX', 'CFLAGS', 'CXXFLAGS', 'CPPFLAGS',
                      'LDFLAGS', 'CPATH', 'C_INCLUDE_PATH', 'CPLUS_INCLUDE_PATH', 'LIBRARY_PATH',
                      'CMAKE_GENERATOR', 'CMAKE_TOOLCHAIN_FILE') {
        if (Test-Path "env:$name") { Remove-Item "env:$name" }
    }
    $cmake = (Get-Command cmake.exe -CommandType Application | Select-Object -First 1).Source
    $ninja = (Get-Command ninja.exe -CommandType Application | Select-Object -First 1).Source

    $folder = 'game'
    $flags = @()
    if ($Cpu -ne 'generic') {
        $folder = "game-$Cpu"
        $flags = @("-DCMAKE_C_FLAGS=-mcpu=$Cpu", "-DCMAKE_CXX_FLAGS=-mcpu=$Cpu")
    }
    if ($Abi -ne 'arm64-v8a') { $folder = "game-$Abi" }
    New-Item -ItemType Directory -Force -Path $Out | Out-Null
    $Out = (Resolve-Path -LiteralPath $Out).ProviderPath
    $GenDir = (Resolve-Path -LiteralPath $GenDir).ProviderPath
    $build = Join-Path $Out $folder
    $log = "$build.log"
    New-Item -ItemType Directory -Force -Path $build | Out-Null
    if (Test-Path -LiteralPath $log) { Clear-Content -LiteralPath $log }

    Write-Host "== game (libmain.so), NDK $ndkVersion, CPU $Cpu, $Jobs jobs, log $log"
    $configure = @(
        '-S', (ConvertTo-CMakePath $root), '-B', (ConvertTo-CMakePath $build), '-G', 'Ninja',
        "-DCMAKE_MAKE_PROGRAM=$(ConvertTo-CMakePath $ninja)",
        "-DCMAKE_TOOLCHAIN_FILE=$(ConvertTo-CMakePath $toolchain)",
        "-DANDROID_ABI=$Abi", "-DANDROID_PLATFORM=android-$api", '-DANDROID_STL=c++_shared',
        '-DCMAKE_BUILD_TYPE=Release', '-DWWHD_BUNDLED_DEPS=ON', "-DGEN_DIR=$(ConvertTo-CMakePath $GenDir)"
    ) + $flags
    Invoke-Logged 'CMake configure' $cmake $configure $log
    if ($GameOnly) { Invoke-Logged 'game code' $cmake @('--build', (ConvertTo-CMakePath $build), '-j', "$Jobs", '--target', 'gamecode') $log; exit 0 }
    Invoke-Logged 'build' $cmake @('--build', (ConvertTo-CMakePath $build), '-j', "$Jobs", '--target', 'wwhd', 'wua') $log

    # find everything first, so that a missing file does not leave a mixed set in app\libs
    $deps = Join-Path $build '_deps'
    $main = Join-Path $build 'libmain.so'
    if (-not (Test-Path -LiteralPath $main)) { throw "missing $main" }
    $copies = @(
        (Join-Path $build 'libwua.so'),
        (Find-Library $deps 'libSDL3.so'),
        (Join-Path $prebuilt ('sysroot\usr\lib\' + $(if ($Abi -eq 'x86_64') { 'x86_64' } else { 'aarch64' }) + '-linux-android\libc++_shared.so'))
    )
    # libadrenotools loads these hooks by soname from ApplicationInfo.nativeLibraryDir
    if ($Abi -eq 'arm64-v8a') { foreach ($hook in 'main_hook', 'hook_impl', 'file_redirect_hook', 'gsl_alloc_hook') {
        $copies += Find-Library $deps "lib$hook.so"
    } }
    $libs = Join-Path $PSScriptRoot $(if ($Abi -eq 'arm64-v8a') { 'app\libs\arm64-v8a' } else { "app\libs-test\$Abi" })
    New-Item -ItemType Directory -Force -Path $libs | Out-Null
    Invoke-Logged 'llvm-strip' $strip @('--strip-unneeded', $main, '-o', (Join-Path $libs 'libmain.so')) $log
    foreach ($file in $copies) { Copy-Item -LiteralPath $file -Destination $libs -Force }
    Get-ChildItem -LiteralPath $libs | Format-Table Length, LastWriteTime, Name -AutoSize | Out-Host
} catch {
    Write-Host "build_native: $($_.Exception.Message)" -ForegroundColor Red
    $exitCode = 1
} finally {
    # env.ps1 changes the whole process: give the calling session its environment back
    foreach ($name in @(Get-ChildItem env: | ForEach-Object { $_.Name })) {
        if (-not $savedEnv.ContainsKey($name)) { Remove-Item -LiteralPath "env:$name" }
    }
    foreach ($name in $savedEnv.Keys) { Set-Item -LiteralPath "env:$name" -Value $savedEnv[$name] }
}
exit $exitCode
