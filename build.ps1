$ErrorActionPreference = 'Stop'
$msbuild = 'C:\Windows\Microsoft.NET\Framework64\v4.0.30319\MSBuild.exe'
$proj = Join-Path $PSScriptRoot 'GlobalHotkey.csproj'
& $msbuild $proj /p:Configuration=Release /t:Rebuild /v:minimal /nologo
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
$binExe = Join-Path $PSScriptRoot 'bin\Release\GlobalHotkey.exe'
$releaseDir = Join-Path $PSScriptRoot 'release'
$releaseExe = Join-Path $releaseDir 'GlobalHotkey.exe'
New-Item -ItemType Directory -Force -Path $releaseDir | Out-Null
try {
    Copy-Item $binExe $releaseExe -Force -ErrorAction Stop
    Write-Host "Build succeeded: $binExe (synced to $releaseExe)" -ForegroundColor Green
} catch {
    Write-Host "Build succeeded: $binExe (warning: $releaseExe is in use and was not overwritten)" -ForegroundColor Yellow
}
