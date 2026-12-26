$ErrorActionPreference = 'Stop'
$msbuild = 'C:\Windows\Microsoft.NET\Framework64\v4.0.30319\MSBuild.exe'
$proj = Join-Path $PSScriptRoot 'GlobalHotkey.csproj'
& $msbuild $proj /p:Configuration=Release /t:Rebuild /v:minimal /nologo
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
Write-Host "Build succeeded: $(Join-Path $PSScriptRoot 'bin\Release\GlobalHotkey.exe')" -ForegroundColor Green
