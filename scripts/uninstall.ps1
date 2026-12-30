#Requires -RunAsAdministrator
param(
    [string]$InstallDir = "C:\ProgramData\EBFIME"
)

$ErrorActionPreference = "Continue"

$Installed64 = Join-Path $InstallDir "EBFIME64.dll"
if (Test-Path $Installed64) {
    Start-Process -FilePath "regsvr32.exe" -ArgumentList "/u /s `"$Installed64`"" -Wait -NoNewWindow
}

$Installed32 = Join-Path $InstallDir "EBFIME32.dll"
$Regsvr32 = Join-Path $env:SystemRoot "SysWOW64\regsvr32.exe"
if ((Test-Path $Installed32) -and (Test-Path $Regsvr32)) {
    Start-Process -FilePath $Regsvr32 -ArgumentList "/u /s `"$Installed32`"" -Wait -NoNewWindow
}

Write-Host "超强两笔输入法 unregistered. Note: if a running app still holds the DLL, reboot before deleting $InstallDir."
