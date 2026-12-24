@echo off
set "SCRIPT_PATH=%~f0"
powershell -NoProfile -ExecutionPolicy Bypass -Command "Invoke-Expression ((Get-Content -LiteralPath $env:SCRIPT_PATH | Select-Object -Skip 4) -join [Environment]::NewLine)"
exit /b

# High FPS installer for Disney Pixar Cars (Steam) - PowerShell script
# Put this file in the game folder (next to Cars.exe) and double-click it.
# No game file is edited. Run it again to change the FPS or to uninstall.

$url  = "DOWNLOAD_LINK_GOES_HERE"
$hash = "426852BA06EC76A90A4016C0C34EB10D7B6CE8D9EA31CF855E82BD7BEC47B62D"

Set-Location -LiteralPath (Split-Path -LiteralPath $env:SCRIPT_PATH)
function Stop-Here($text, $color) { Write-Host $text -ForegroundColor $color; Read-Host "Press Enter to close" | Out-Null; exit }
function Test-Ours($file) { (Test-Path $file) -and ([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $file).ProviderPath)).Contains("CarsFPS.ini")) }

if (-not (Test-Path "Cars.exe")) { Stop-Here "ERROR: Cars.exe not found. Put this script in the game folder." Red }
if (Get-Process Cars -ErrorAction SilentlyContinue) { Stop-Here "Close the game first." Red }

Write-Host "1. Install / change FPS" -ForegroundColor Cyan
Write-Host "2. Uninstall" -ForegroundColor Cyan
$choice = Read-Host "Enter number"

if ($choice -eq "2") {
    if (Test-Ours "d3d9.dll") { Remove-Item "d3d9.dll" }
    if ((Test-Path "d3d9_next.dll") -and -not (Test-Path "d3d9.dll")) { Rename-Item "d3d9_next.dll" "d3d9.dll" }
    Remove-Item "CarsFPS.ini", "CarsFPS.log" -ErrorAction SilentlyContinue
    Stop-Here "Uninstalled. The game is back to how it was." Green
}
if ($choice -ne "1") { Stop-Here "Invalid choice." Red }

$fps = Read-Host "Target FPS (leave empty to match your monitor)"
if (-not $fps) { $fps = "0" }
if ($fps -notmatch '^\d+$' -or ([int]$fps -ne 0 -and ([int]$fps -lt 30 -or [int]$fps -gt 1000))) { Stop-Here "Enter a number from 30 to 1000." Red }

if (-not (Test-Ours "d3d9.dll") -or (Get-FileHash "d3d9.dll").Hash -ne $hash) {
    $new = Join-Path $env:TEMP "CarsFPS_d3d9.dll"
    if (Test-Path "CarsFPS_d3d9.dll") {
        Copy-Item "CarsFPS_d3d9.dll" $new -Force
    } else {
        Write-Host "Downloading..." -ForegroundColor Cyan
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -Uri $url -OutFile $new -UseBasicParsing
    }
    if ((Get-FileHash $new).Hash -ne $hash) { Stop-Here "ERROR: the file does not match the expected one. Nothing was changed." Red }

    # Another d3d9.dll (dgVoodoo, for example) is kept and still used.
    if ((Test-Path "d3d9.dll") -and -not (Test-Ours "d3d9.dll")) {
        if (Test-Path "d3d9_next.dll") { Stop-Here "ERROR: both d3d9.dll and d3d9_next.dll already exist. Nothing was changed." Red }
        Rename-Item "d3d9.dll" "d3d9_next.dll"
    }
    Copy-Item $new "d3d9.dll" -Force
}
Set-Content "CarsFPS.ini" "[CarsFPS]`r`nFPS=$fps`r`nCounter=0" -Encoding ascii
Stop-Here "Done. Start the game through Steam. In game: F8 = smoothing on/off, F9 = FPS counter." Green