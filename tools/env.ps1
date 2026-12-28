# Build environment for this shell (dot-source it).
$vs = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools'
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item -LiteralPath "env:$($matches[1])" -Value $matches[2] }
}
$ninja = (Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Recurse -Filter ninja.exe | Select-Object -First 1).DirectoryName
$env:PATH = "C:\Program Files\LLVM\bin;$ninja;$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;C:\Program Files\Git\cmd;$env:LOCALAPPDATA\Programs\Python\Python312;$env:PATH"
