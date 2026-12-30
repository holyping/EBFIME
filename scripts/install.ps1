#Requires -RunAsAdministrator
param(
    [string]$InstallDir = "C:\ProgramData\EBFIME"
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot

$Dll64 = Join-Path $RepoRoot "build-x64\Release\EBFIME64.dll"
$Dll32 = Join-Path $RepoRoot "build-x86\Release\EBFIME32.dll"
$MbErbi = Join-Path $RepoRoot "cqlb.mb"
$MbQp = Join-Path $RepoRoot "quanpin.mb"
$MbPunct = Join-Path $RepoRoot "punct.mb"

if (-not (Test-Path $Dll64)) {
    throw "Missing $Dll64. Build Release x64 first."
}
if (-not (Test-Path $MbErbi) -or -not (Test-Path $MbQp) -or -not (Test-Path $MbPunct)) {
    throw "Missing cqlb.mb, quanpin.mb, or punct.mb. Run ebf_mb_maker first."
}

New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
Copy-Item -Force $Dll64 $InstallDir
Copy-Item -Force $MbErbi $InstallDir
Copy-Item -Force $MbQp $InstallDir
Copy-Item -Force $MbPunct $InstallDir
if (Test-Path $Dll32) {
    Copy-Item -Force $Dll32 $InstallDir
}

# Grant ALL APPLICATION PACKAGES (S-1-15-2-1) RX so Windows 11 UWP/AppContainer apps and games can load the DLL and .mb files
icacls $InstallDir /grant "*S-1-15-2-1:(OI)(CI)(RX)" /T | Out-Null

# Register 64-bit TSF IME
$Installed64 = Join-Path $InstallDir "EBFIME64.dll"
Start-Process -FilePath "regsvr32.exe" -ArgumentList "/s `"$Installed64`"" -Wait -NoNewWindow

# Register 32-bit TSF IME (for 32-bit DirectX games)
if (Test-Path (Join-Path $InstallDir "EBFIME32.dll")) {
    $Installed32 = Join-Path $InstallDir "EBFIME32.dll"
    $Regsvr32 = Join-Path $env:SystemRoot "SysWOW64\regsvr32.exe"
    if (Test-Path $Regsvr32) {
        Start-Process -FilePath $Regsvr32 -ArgumentList "/s `"$Installed32`"" -Wait -NoNewWindow
    }
}

Write-Host "超强两笔输入法 installed to $InstallDir and registered successfully."
Write-Host "You can switch to '超强两笔输入法' with Win+Space."
