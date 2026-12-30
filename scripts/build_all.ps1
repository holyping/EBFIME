param(
    [switch]$RebuildIcons,
    [switch]$RebuildMB,
    [switch]$SkipTests
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $RepoRoot

try {
    function Find-CMake {
        $cmd = Get-Command cmake -ErrorAction SilentlyContinue
        if ($cmd) {
            return $cmd.Source
        }

        $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
        if (Test-Path $vswhere) {
            $vsPath = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
            if ($vsPath) {
                $candidate = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
                if (Test-Path $candidate) {
                    return $candidate
                }
            }
        }

        throw "Could not find cmake.exe. Please install Visual Studio 2022/2026 with 'Desktop development with C++' or add CMake to PATH."
    }

    $CMake = Find-CMake
    Write-Host "Using CMake: $CMake"

    # 1. Generate icons if requested or missing
    if ($RebuildIcons -or -not (Test-Path "assets\ebfime.ico") -or -not (Test-Path "assets\mode_cn.ico") -or -not (Test-Path "assets\mode_en.ico")) {
        Write-Host "=== Step 1: Generating icons ==="
        & powershell -ExecutionPolicy Bypass -File "scripts\build_icon.ps1"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    # 2. Build 32-bit TSF DLL FIRST (setup.rc embeds build-x86\Release\EBFIME32.dll)
    Write-Host "=== Step 2: Building 32-bit EBFIME32.dll ==="
    & $CMake -B build-x86 -A Win32
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $CMake --build build-x86 --config Release --target ebfime
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    # 3. Configure & build 64-bit core, mb_maker, tests, and EBFIME64.dll
    Write-Host "=== Step 3: Building 64-bit targets ==="
    & $CMake -B build-x64 -A x64 -DEBF_BUILD_SETUP=ON
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $CMake --build build-x64 --config Release --target ebf_core ebf_mb_maker ebf_tests ebfime
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    # 4. Build .mb dictionaries if requested or missing
    if ($RebuildMB -or -not (Test-Path "cqlb.mb") -or -not (Test-Path "quanpin.mb") -or -not (Test-Path "punct.mb")) {
        Write-Host "=== Step 4: Building .mb dictionaries ==="
        & powershell -ExecutionPolicy Bypass -File "scripts\build_mb.ps1"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    # 5. Build standalone installer EXE (embeds EBFIME64.dll, EBFIME32.dll, and all .mb files)
    Write-Host "=== Step 5: Building standalone installer ==="
    & $CMake --build build-x64 --config Release --target ebf_setup
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    # 6. Run unit tests & leak stress tests
    if (-not $SkipTests) {
        Write-Host "=== Step 6: Running unit & leak tests ==="
        & ".\build-x64\Release\ebf_tests.exe" "cqlb.mb" "quanpin.mb" "punct.mb"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    Write-Host "=== DONE ==="
    Write-Host "Installer output: $(Join-Path $RepoRoot '超强两笔输入法安装程序.exe')"
} finally {
    Pop-Location
}
