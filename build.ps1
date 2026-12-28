$ErrorActionPreference = 'Stop'

function Find-LlvmMingwBin {
    if ($env:LLVM_MINGW_BIN -and (Test-Path (Join-Path $env:LLVM_MINGW_BIN 'x86_64-w64-mingw32-clang++.exe'))) {
        return $env:LLVM_MINGW_BIN
    }
    $cmds = Get-Command clang++.exe -All -ErrorAction SilentlyContinue
    foreach ($cmd in $cmds) {
        $dir = Split-Path $cmd.Source -Parent
        if (Test-Path (Join-Path $dir 'x86_64-w64-mingw32-clang++.exe')) {
            return $dir
        }
    }
    $pkg = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\MartinStorsjo.LLVM-MinGW.UCRT*" -Directory -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($pkg) {
        $clang = Get-ChildItem $pkg.FullName -Filter "x86_64-w64-mingw32-clang++.exe" -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($clang) { return $clang.DirectoryName }
    }
    throw "LLVM-MinGW UCRT clang++.exe not found. Install via: winget install MartinStorsjo.LLVM-MinGW.UCRT"
}

$binDir = Find-LlvmMingwBin
$clangxx = Join-Path $binDir "clang++.exe"
$windres = Join-Path $binDir "llvm-windres.exe"

$objDir = Join-Path $PSScriptRoot 'obj\native'
$outDir = Join-Path $PSScriptRoot 'bin\Release'
New-Item -ItemType Directory -Force -Path $objDir, $outDir | Out-Null

$resFile = Join-Path $objDir 'resource.res'
& $windres -I $PSScriptRoot (Join-Path $PSScriptRoot 'src\resource.rc') -O coff -o $resFile
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$sources = @(
    'src\minimal_rt.cpp',
    'src\branding.cpp',
    'src\models.cpp',
    'src\pinyin_matcher.cpp',
    'src\config.cpp',
    'src\autostart.cpp',
    'src\core_audio.cpp',
    'src\window_manager.cpp',
    'src\hotkey_manager.cpp',
    'src\app_discovery.cpp',
    'src\app_launcher.cpp',
    'src\theme.cpp',
    'src\canvas.cpp',
    'src\icon_loader.cpp',
    'src\tray.cpp',
    'src\volume_osd.cpp',
    'src\record_dialog.cpp',
    'src\edit_dialog.cpp',
    'src\main_window.cpp',
    'src\app.cpp',
    'src\main.cpp'
) | ForEach-Object { Join-Path $PSScriptRoot $_ }

$binExe = Join-Path $outDir 'KeyVoke.exe'
& $clangxx -std=c++20 -Oz -flto -ffunction-sections -fdata-sections -fno-rtti -fno-exceptions -fno-asynchronous-unwind-tables -fno-unwind-tables `
    -fstack-protector-strong -mguard=cf `
    -Wall -Wextra -Wno-unused-parameter -DUNICODE -D_UNICODE -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 `
    -municode -mwindows -nostdlib++ -s "-Wl,--gc-sections" "-Wl,--icf=all" "-Wl,-Xlink=-cetcompat" `
    $sources $resFile `
    -o $binExe `
    -luser32 -lgdi32 -lshell32 -lole32 -ladvapi32
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$sizeBytes = (Get-Item $binExe).Length
$sizeKiB = [Math]::Round($sizeBytes / 1024.0, 1)

$releaseDir = Join-Path $PSScriptRoot 'release'
$releaseExe = Join-Path $releaseDir 'KeyVoke.exe'
New-Item -ItemType Directory -Force -Path $releaseDir | Out-Null
try {
    Copy-Item $binExe $releaseExe -Force -ErrorAction Stop
    Write-Host "Build succeeded: $binExe ($sizeKiB KiB, synced to $releaseExe)" -ForegroundColor Green
} catch {
    Write-Host "Build succeeded: $binExe ($sizeKiB KiB, warning: $releaseExe is in use and was not overwritten)" -ForegroundColor Yellow
}
