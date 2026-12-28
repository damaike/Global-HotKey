param([string]$Exe = "$PSScriptRoot\..\bin\Release\KeyVoke.exe")
$ErrorActionPreference = 'Stop'
$framework = "$env:windir\Microsoft.NET\Framework64\v4.0.30319"
$outDir = New-Item -ItemType Directory -Force "$PSScriptRoot\..\bin\measure"
Copy-Item -LiteralPath $Exe -Destination "$outDir\KeyVoke.exe" -Force
& "$framework\csc.exe" /nologo /optimize+ /out:"$outDir\Measure.exe" /r:"$outDir\KeyVoke.exe" `
    /r:"$framework\WPF\PresentationFramework.dll" /r:"$framework\WPF\PresentationCore.dll" `
    /r:"$framework\WPF\WindowsBase.dll" /r:"$framework\System.Xaml.dll" "$PSScriptRoot\Measure.cs"
if ($LASTEXITCODE) { throw 'Compilation failed' }
& "$outDir\Measure.exe"
if ($LASTEXITCODE) { throw 'Measurement failed' }
