# Builds the phone app, copies it to the user's folder and installs it (Wi-Fi or USB serial).
param([string]$Serial = 'PHONE-IP:5555', [switch]$NoInstall)
powershell -NoProfile -ExecutionPolicy Bypass -File C:\TrapPort\swap\android\build_native.ps1 -Jobs 7 *> C:\TrapPort\run\native.txt
"native $LASTEXITCODE"
if ($LASTEXITCODE) { Select-String C:\TrapPort\build\android\game.log -Pattern 'error' | Select-Object -First 10 | ForEach-Object { $_.Line }; exit 1 }
$env:JAVA_HOME = 'C:\Program Files\Microsoft\jdk-17.0.21.103-hotspot'; $env:ANDROID_HOME = 'C:\Android\Sdk'
Set-Location C:\TrapPort\swap\android
.\gradlew.bat --no-daemon assembleRelease *> C:\TrapPort\run\gradle.txt
"gradle $LASTEXITCODE"
if ($LASTEXITCODE) { exit 1 }
Copy-Item app\build\outputs\apk\release\app-release.apk C:\Cemu\Games\trapteam-android\TrapTeam.apk -Force
if ($NoInstall) { 'not installed'; exit 0 }
$adb = 'C:\Android\Sdk\platform-tools\adb.exe'
if ($Serial -match ':') { & $adb connect $Serial | Out-Null }
& $adb -s $Serial install -r C:\Cemu\Games\trapteam-android\TrapTeam.apk
