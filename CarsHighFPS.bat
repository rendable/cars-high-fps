@echo off
set "SCRIPT_PATH=%~f0"
powershell -NoProfile -ExecutionPolicy Bypass -Command "Invoke-Expression ((Get-Content -LiteralPath $env:SCRIPT_PATH | Select-Object -Skip 4) -join [Environment]::NewLine)"
exit /b

# High FPS and HD texture installer for Disney Pixar Cars (Steam) - PowerShell script
# Double-click it. It finds the game, or put it in the game folder.
# Cars.exe is never edited.

$repo    = "https://github.com/rendable/cars-high-fps"
$dllUrl  = "$repo/releases/latest/download/d3d9.dll"
# Filled in by the release build. Empty in the source tree: the release's .sha256 is used.
$dllHash = ""
$zipUrl  = "$repo/raw/main/hud-pack/Cars-HD-HUD.zip"
$zipHash = "583A621EF982B87811F560996FEB8D561BF69E011E04561961B390B7439288BE"

$ErrorActionPreference = "Stop"
$here = Split-Path -LiteralPath $env:SCRIPT_PATH
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

function Say($text, $color = "Gray") { Write-Host $text -ForegroundColor $color }

function Find-Game {
    $dirs = @($here)
    $steam = (Get-ItemProperty "HKCU:\Software\Valve\Steam" -ErrorAction SilentlyContinue).SteamPath
    if ($steam) {
        $libs = @($steam)
        $vdf = Join-Path $steam "steamapps\libraryfolders.vdf"
        if (Test-Path -LiteralPath $vdf) {
            $libs += Select-String -LiteralPath $vdf -Pattern '"path"\s+"([^"]+)"' | ForEach-Object { $_.Matches[0].Groups[1].Value -replace '\\\\', '\' }
        }
        $dirs += $libs | ForEach-Object { Join-Path $_ "steamapps\common\Cars" }
    }
    foreach ($d in $dirs) {
        if (Test-Path -LiteralPath (Join-Path $d "Cars.exe") -ErrorAction SilentlyContinue) { return (Resolve-Path -LiteralPath $d).ProviderPath }
    }
    $d = (Read-Host "Game not found. Paste the folder that contains Cars.exe").Trim('"')
    if ($d -and (Test-Path -LiteralPath (Join-Path $d "Cars.exe"))) { return (Resolve-Path -LiteralPath $d).ProviderPath }
    throw "Cars.exe not found."
}

function Test-Ours($file) {
    (Test-Path -LiteralPath $file) -and [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($file)).Contains("CarsFPS.ini")
}

# A file next to this script is used as it is; a download must match its checksum.
function Get-ModFile($localNames, $url, $sha) {
    foreach ($n in $localNames) {
        $p = Join-Path $here $n
        if (Test-Path -LiteralPath $p) { Say "Using $p" Cyan; return $p }
    }
    $p = Join-Path $env:TEMP (Split-Path $url -Leaf)
    Say "Downloading $url" Cyan
    Invoke-WebRequest -Uri $url -OutFile $p -UseBasicParsing
    if (-not $sha) {
        Invoke-WebRequest -Uri "$url.sha256" -OutFile "$p.sha256" -UseBasicParsing
        $sha = (Get-Content -LiteralPath "$p.sha256" -TotalCount 1).Trim()
    }
    if ((Get-FileHash -LiteralPath $p).Hash -ne $sha) { throw "The download does not match the expected file. Nothing was changed." }
    return $p
}

function Install-Fps {
    $fps = Read-Host "Target FPS (leave empty to match your monitor)"
    if (-not $fps) { $fps = "0" }
    if ($fps -notmatch '^\d{1,4}$' -or ([int]$fps -ne 0 -and ([int]$fps -lt 30 -or [int]$fps -gt 1000))) { throw "Enter a number from 30 to 1000." }

    $dll = Join-Path $game "d3d9.dll"
    $next = Join-Path $game "d3d9_next.dll"
    $local = "CarsFPS_d3d9.dll", "out\d3d9.dll"
    $haveLocal = $local | Where-Object { Test-Path -LiteralPath (Join-Path $here $_) }
    if ($haveLocal -or -not (Test-Ours $dll)) {
        $new = Get-ModFile $local $dllUrl $dllHash
        # Another d3d9.dll (dgVoodoo, for example) is kept and still used.
        if ((Test-Path -LiteralPath $dll) -and -not (Test-Ours $dll)) {
            if (Test-Path -LiteralPath $next) { throw "Both d3d9.dll and d3d9_next.dll already exist. Nothing was changed." }
            Rename-Item -LiteralPath $dll "d3d9_next.dll"
        }
        Copy-Item -LiteralPath $new $dll -Force
    }

    $ini = Join-Path $game "CarsFPS.ini"
    $counter = "0"
    if ((Test-Path -LiteralPath $ini) -and ((Get-Content -LiteralPath $ini) -match '^Counter=1')) { $counter = "1" }
    Set-Content -LiteralPath $ini "[CarsFPS]`r`nFPS=$fps`r`nCounter=$counter" -Encoding ascii
    Say "High FPS is installed. In game: F8 = smoothing on/off, F9 = FPS counter." Green
}

function Uninstall-Fps {
    $dll = Join-Path $game "d3d9.dll"
    $next = Join-Path $game "d3d9_next.dll"
    if (Test-Ours $dll) { Remove-Item -LiteralPath $dll }
    if ((Test-Path -LiteralPath $next) -and -not (Test-Path -LiteralPath $dll)) { Rename-Item -LiteralPath $next "d3d9.dll" }
    foreach ($f in "CarsFPS.ini", "CarsFPS.log") { Remove-Item -LiteralPath (Join-Path $game $f) -ErrorAction SilentlyContinue }
    Say "High FPS is removed." Green
}

function Install-Textures {
    $zip = Get-ModFile @("Cars-HD-HUD.zip", "hud-pack\Cars-HD-HUD.zip") $zipUrl $zipHash
    $tmp = Join-Path $env:TEMP "CarsHUD_$(Get-Random)"
    Say "Installing textures, this takes a moment..." Cyan
    try {
        Expand-Archive -LiteralPath $zip -DestinationPath $tmp
        & (Join-Path $tmp "Install-CarsHUD.ps1") -GameDir $game
    } finally {
        Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
    }
}

function Uninstall-Textures {
    $backups = @(Get-ChildItem -LiteralPath (Join-Path $game "Data") -Filter "*.pak.original")
    if (-not $backups) { Say "No texture backups found, nothing to remove." Yellow; return }
    foreach ($b in $backups) { Copy-Item -LiteralPath $b.FullName -Destination ($b.FullName -replace '\.original$', '') -Force }
    Say "Original textures restored." Green
}

try {
    $game = Find-Game
    Say "Game folder: $game"
} catch {
    Say "ERROR: $($_.Exception.Message)" Red
    Read-Host "Press Enter to close" | Out-Null
    exit
}

while ($true) {
    Say ""
    Say "1. Install high FPS / change FPS" Cyan
    Say "2. Remove high FPS" Cyan
    Say "3. Install HD menu and HUD textures" Cyan
    Say "4. Remove HD textures" Cyan
    Say "5. Exit" Cyan
    $choice = Read-Host "Enter number"
    if ($choice -eq "5" -or -not $choice) { break }
    if (Get-Process Cars -ErrorAction SilentlyContinue) { Say "Close the game first." Red; continue }
    try {
        switch ($choice) {
            "1" { Install-Fps }
            "2" { Uninstall-Fps }
            "3" { Install-Textures }
            "4" { Uninstall-Textures }
            default { Say "Invalid choice." Red }
        }
    } catch {
        Say "ERROR: $($_.Exception.Message)" Red
    }
}
