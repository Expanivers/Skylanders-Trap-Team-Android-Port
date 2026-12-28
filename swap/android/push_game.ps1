# Copies the game folders (code, content, meta; about 14 GB) to the phone with adb, into the app's own
# folder. Install the app and start it once first: Android then creates that folder with the right owner.
# Files already there with the same size are skipped, so an interrupted copy can be continued by
# running this again. A file there with another size is overwritten; nothing is ever deleted.
#
# usage: powershell -ExecutionPolicy Bypass -File push_game.ps1 [-Game DIR] [-Adb FILE]
param(
    [string]$Game = 'C:\TrapPort\game',
    [string]$Adb = 'C:\Android\Sdk\platform-tools\adb.exe'
)

$remoteFiles = '/sdcard/Android/data/org.trapport.trapteam/files'
$remoteGame = "$remoteFiles/game"
$reserve = 1GB            # free space to leave on the phone
$maxCommandLine = 24000   # Windows allows 32767 characters

# Runs a shell command on the chosen phone and returns its output lines (adb passes on the exit code).
# Remote paths are put in single quotes; Get-LocalFile refuses names that this would not cover.
function Invoke-Phone([string]$command, [string]$what) {
    $ErrorActionPreference = 'Continue'
    $lines = @(& $Adb -s $script:serial shell $command)
    if ($LASTEXITCODE -ne 0) { throw "$what failed on the phone (exit code $LASTEXITCODE)" }
    $lines | ForEach-Object { "$_".TrimEnd("`r") }
}

# relative path (with /) -> size, of the files that are on the phone
function Get-RemoteSize {
    $sizes = @{}
    foreach ($line in (Invoke-Phone "find '$remoteGame' -type f -exec stat -c '%s %n' {} +" 'listing the game folder')) {
        if ($line -match '^(\d+) (.+)$' -and $matches[2].StartsWith("$remoteGame/")) {
            $size = [int64]$matches[1]
            $sizes[$matches[2].Substring($remoteGame.Length + 1)] = $size
        }
    }
    $sizes
}

function Get-LocalFile {
    foreach ($part in 'code', 'content', 'meta', 'update/content') {  # each may be a junction; nested ones are not followed
        $base = Join-Path $Game $part
        if (-not (Test-Path -LiteralPath $base -PathType Container)) { throw "missing folder $base" }
        $base = (Get-Item -LiteralPath $base -Force).FullName.TrimEnd('\')
        $files = @(Get-ChildItem -LiteralPath $base -Recurse -File -Force)
        if ($files.Count -eq 0) { throw "no files in $base" }
        foreach ($f in $files) {
            $relative = $part + $f.FullName.Substring($base.Length).Replace('\', '/')
            if ($relative -notmatch '^[\x20-\x7e]+$' -or $relative.Contains("'")) { throw "unsupported file name: $relative" }
            [pscustomobject]@{
                Local = $f.FullName
                Relative = $relative
                Folder = $relative.Substring(0, $relative.LastIndexOf('/'))
                Size = [int64]$f.Length
            }
        }
    }
}

function Select-Missing($files, $remote) {
    foreach ($f in $files) {
        if (-not $remote.ContainsKey($f.Relative) -or $remote[$f.Relative] -ne $f.Size) { $f }
    }
}

function Send-Batch([string[]]$paths, [string]$folder) {
    $ErrorActionPreference = 'Continue'
    & $Adb -s $script:serial push $paths "$remoteGame/$folder/" | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "adb push to $folder failed (exit code $LASTEXITCODE); run this again to continue" }
}

try {
    $ErrorActionPreference = 'Stop'
    if (-not (Test-Path -LiteralPath $Adb -PathType Leaf)) { throw "adb not found: $Adb" }

    # exactly one authorised phone
    $ErrorActionPreference = 'Continue'
    $listing = @(& $Adb devices)
    $adbExit = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($adbExit -ne 0) { throw "adb devices failed (exit code $adbExit)" }
    $devices = @($listing | ForEach-Object {
        if ("$_" -match '^([^\t]+)\t(.+?)\s*$') { [pscustomobject]@{ Serial = $matches[1]; State = $matches[2] } }
    })
    $ready = @($devices | Where-Object { $_.State -eq 'device' })
    if ($ready.Count -ne 1) {
        $states = ($devices | ForEach-Object { $_.State }) -join ', '
        if (-not $states) { $states = 'none' }
        throw "need exactly one authorised device, found $($ready.Count) (connected: $states). Connect one phone, turn on USB debugging and accept its prompt."
    }
    $script:serial = $ready[0].Serial
    $model = (Invoke-Phone 'getprop ro.product.model' 'reading the model') -join ' '
    Write-Host "Phone: $model"

    $state = (Invoke-Phone "if [ -d '$remoteFiles' ]; then echo present; else echo absent; fi" 'looking for the app folder') -join ''
    if ($state -ne 'present') { throw "$remoteFiles does not exist: install the app and start it once, then run this again" }

    Write-Host "Comparing $Game with the phone ..."
    $files = @(Get-LocalFile)
    [void](Invoke-Phone "mkdir -p '$remoteGame'" 'creating the game folder')
    $missing = @(Select-Missing $files (Get-RemoteSize))
    Write-Host "$($files.Count) files, $($files.Count - $missing.Count) already there"
    if ($missing.Count -eq 0) {
        Write-Host 'Nothing to copy.'
        exit 0
    }

    # free space (a file that is overwritten counts in full: the estimate is on the safe side)
    $need = [int64]($missing | Measure-Object -Property Size -Sum).Sum
    $df = @(Invoke-Phone "df -k '$remoteGame'" 'reading the free space' | Where-Object { $_.Trim() })
    $free = [int64]-1
    if ($df.Count -ge 2 -and $df[-1] -match '\s(\d+)\s+(\d+)\s+(\d+)\s+\d+%\s') { $free = [int64]$matches[3] * 1024 }
    if ($free -lt 0) { throw "cannot read the free space from: $($df -join ' | ')" }
    Write-Host ('To copy: {0:N2} GB, free on the phone: {1:N2} GB' -f ($need / 1GB), ($free / 1GB))
    if ($free -lt $need + $reserve) { throw ('not enough free space: {0:N2} GB needed (with 1 GB in reserve)' -f (($need + $reserve) / 1GB)) }

    # one adb call per folder, split where the command line would get too long
    $groups = @($missing | Group-Object Folder)
    $done = [int64]0
    foreach ($g in $groups) {
        [void](Invoke-Phone "mkdir -p '$remoteGame/$($g.Name)'" "creating $($g.Name)")
        $batch = @()
        $length = 0
        foreach ($f in $g.Group) {
            if ($batch.Count -gt 0 -and $length + $f.Local.Length + 3 -gt $maxCommandLine) {
                Send-Batch $batch $g.Name
                $batch = @()
                $length = 0
            }
            $batch += $f.Local
            $length += $f.Local.Length + 3
            $done += $f.Size
        }
        Send-Batch $batch $g.Name
        Write-Host ('{0:N2} of {1:N2} GB: {2}' -f ($done / 1GB), ($need / 1GB), $g.Name)
    }

    $left = @(Select-Missing $files (Get-RemoteSize))
    if ($left.Count -gt 0) { throw "$($left.Count) files are missing or have another size on the phone (first: $($left[0].Relative)); run this again" }
    Write-Host "Done: all $($files.Count) files are on the phone with the right size."
    exit 0
} catch {
    Write-Host "push_game: $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
