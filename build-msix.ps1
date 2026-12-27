$ErrorActionPreference = 'Stop'

# 1. Build Release KeyVoke.exe
& (Join-Path $PSScriptRoot 'build.ps1')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# 2. Ensure Store visual assets exist
& (Join-Path $PSScriptRoot 'msix\generate-store-assets.ps1')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# 3. Locate makeappx.exe from Windows Kits
$makeappx = $null
$kitsRoot = 'C:\Program Files (x86)\Windows Kits\10\bin'
if (Test-Path $kitsRoot) {
    $candidates = Get-ChildItem -Path $kitsRoot -Filter 'makeappx.exe' -Recurse -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match '\\x64\\' } |
        Sort-Object FullName -Descending
    if ($candidates.Count -gt 0) {
        $makeappx = $candidates[0].FullName
    }
}
if (-not $makeappx) {
    $cmd = Get-Command makeappx.exe -ErrorAction SilentlyContinue
    if ($cmd) { $makeappx = $cmd.Source }
}
if (-not $makeappx) {
    Write-Error "makeappx.exe not found. Install Windows 10/11 SDK or build via GitHub Actions (.github/workflows/build-msix.yml)."
    exit 1
}

# 4. Read version from AppxManifest.xml
[xml]$manifest = Get-Content (Join-Path $PSScriptRoot 'msix\AppxManifest.xml') -Encoding UTF8
$version = $manifest.Package.Identity.Version

# 5. Stage package contents
$stageDir = Join-Path $PSScriptRoot 'obj\msix-stage'
if (Test-Path $stageDir) { Remove-Item -Recurse -Force $stageDir }
New-Item -ItemType Directory -Force -Path (Join-Path $stageDir 'Assets') | Out-Null

Copy-Item (Join-Path $PSScriptRoot 'bin\Release\KeyVoke.exe') (Join-Path $stageDir 'KeyVoke.exe') -Force
Copy-Item (Join-Path $PSScriptRoot 'msix\AppxManifest.xml') (Join-Path $stageDir 'AppxManifest.xml') -Force
Get-ChildItem (Join-Path $PSScriptRoot 'msix\Assets\*.png') |
    Where-Object { $_.Name -ne 'StoreAppIcon300x300.png' } |
    ForEach-Object { Copy-Item $_.FullName (Join-Path $stageDir "Assets\$($_.Name)") -Force }

# 6. Pack MSIX (unsigned; Microsoft Store signs packages automatically upon submission)
$releaseDir = Join-Path $PSScriptRoot 'release'
New-Item -ItemType Directory -Force -Path $releaseDir | Out-Null
$msixOut = Join-Path $releaseDir "KeyVoke_$version.msix"
if (Test-Path $msixOut) { Remove-Item -Force $msixOut }

& $makeappx pack /d $stageDir /p $msixOut /o
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "MSIX package created: $msixOut ($((Get-Item $msixOut).Length) bytes)" -ForegroundColor Green
