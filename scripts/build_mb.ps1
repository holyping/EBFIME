param(
    [switch]$ReconvertFromBak
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
$Maker = Join-Path $RepoRoot "build-x64\Release\ebf_mb_maker.exe"

if (-not (Test-Path $Maker)) {
    throw "Missing $Maker. Build Release x64 first."
}

$ErbiTxt = Join-Path $RepoRoot "cqlb.txt"
$QpTxt = Join-Path $RepoRoot "QuanPin.txt"
$QpBak = Join-Path $RepoRoot "QuanPin.txt.bak"
$PunctTxt = Join-Path $RepoRoot "punct.txt"

if ($ReconvertFromBak) {
    if (-not (Test-Path $QpBak)) {
        throw "Missing $QpBak for reconversion."
    }
    Write-Host "Converting QuanPin.txt.bak -> QuanPin.txt ..."
    & $Maker --convert-quanpin $QpBak $QpTxt
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

Write-Host "Building cqlb.mb ..."
& $Maker --build $ErbiTxt (Join-Path $RepoRoot "cqlb.mb")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Building quanpin.mb ..."
& $Maker --build $QpTxt (Join-Path $RepoRoot "quanpin.mb") --quanpin
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Building punct.mb ..."
& $Maker --build $PunctTxt (Join-Path $RepoRoot "punct.mb") --punct
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "All .mb dictionaries built successfully."
