# Builds out\d3d9.dll (32-bit). Needs Visual Studio or its free Build Tools with
# "Desktop development with C++".
$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'No Visual Studio C++ tools found.' }
New-Item -ItemType Directory -Force "$PSScriptRoot\out" | Out-Null
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars32.bat`" >nul && cl /nologo /O2 /MT /LD /EHsc /D_CRT_SECURE_NO_WARNINGS `"$PSScriptRoot\src\carsfps.cpp`" /Fo`"$PSScriptRoot\out\\`" /Fe`"$PSScriptRoot\out\d3d9.dll`""
if ($LASTEXITCODE) { throw 'compile failed' }
Get-FileHash "$PSScriptRoot\out\d3d9.dll" | Format-List Hash, Path
