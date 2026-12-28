param([string]$Source = "$PSScriptRoot\..", [string]$Baseline, [switch]$Settings)
$ErrorActionPreference = 'Stop'

# Build a separate executable so the probe cannot wake the user's instance,
# move their startup entry or take over any global shortcuts.
function New-TrayProbe([string]$Source) {
    $id = [guid]::NewGuid().ToString('N')
    $dir = New-Item -ItemType Directory -Path "$PSScriptRoot\..\bin\tray-$id" -Force
    foreach ($name in 'App.xaml.cs','App.config','App.xaml','app.ico','app.manifest','KeyVoke.csproj','Models','Native','Properties','Services','UI') {
        Copy-Item -LiteralPath (Join-Path $Source $name) -Destination $dir -Recurse
    }
    $path = Join-Path $dir 'App.xaml.cs'
    $code = [IO.File]::ReadAllText($path)
    $marker = '            // Open main window by default'
    foreach ($pattern in '7E2B8D3C','AutoStartService.SyncIfMoved();','_hotkeyManager.ApplyConfig(_config);',$marker) {
        if (!$code.Contains($pattern)) { throw "Unsupported startup code in $path" }
    }
    $code = $code.Replace('7E2B8D3C', $id).Replace('AutoStartService.SyncIfMoved();','').Replace('_hotkeyManager.ApplyConfig(_config);','')
    $code = $code.Replace($marker, @'
            long ready = DateTime.UtcNow.Ticks - 621355968000000000L;
            var timer = new System.Windows.Threading.DispatcherTimer();
            timer.Interval = TimeSpan.FromMilliseconds(900);
            timer.Tick += delegate {
                timer.Stop();
                var p = System.Diagnostics.Process.GetCurrentProcess();
                System.IO.File.WriteAllText(System.IO.Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "sample.txt"),
                    p.WorkingSet64 + " " + p.PrivateMemorySize64 + " " + p.HandleCount + " " + ready +
                    " " + p.TotalProcessorTime.Ticks + " " + p.Threads.Count);
                ExitApplication();
            };
            timer.Start();
            // Open main window by default
'@)
    if ($Settings) {
        # Include initial layout without activating a window or taking keyboard focus.
        $code = $code.Replace('            long ready = DateTime.UtcNow.Ticks', @'
            _mainWindow = new MainWindow(this) { ShowActivated = false, ShowInTaskbar = false, Opacity = 0 };
            _mainWindow.RefreshView();
            _mainWindow.Show();
            _mainWindow.UpdateLayout();
            long ready = DateTime.UtcNow.Ticks
'@)
    }
    [IO.File]::WriteAllText($path, $code)
    & "$env:windir\Microsoft.NET\Framework64\v4.0.30319\MSBuild.exe" "$dir\KeyVoke.csproj" /p:Configuration=Release /t:Rebuild /v:minimal /nologo | Out-Host
    if ($LASTEXITCODE) { throw 'Build failed' }
    return "$dir\bin\Release"
}

$hosts = [ordered]@{}
if ($Baseline) { $hosts['Original'] = New-TrayProbe $Baseline }
$hosts['Optimized'] = New-TrayProbe $Source
for ($i = 0; $i -le 7; $i++) {
    foreach ($label in $hosts.Keys) {
        $bin = $hosts[$label]
        $sample = "$bin\sample.txt"
        $proc = Start-Process -FilePath "$bin\KeyVoke.exe" -ArgumentList '--tray' -WindowStyle Hidden -PassThru
        $started = $proc.StartTime.ToUniversalTime().Ticks - 621355968000000000L
        if (!$proc.WaitForExit(10000) -or $proc.ExitCode -ne 0) { throw "Probe failed for $label" }
        $proc.WaitForExit()
        $proc.Dispose()
        if ($i -eq 0) { continue }
        $fields = (Get-Content -LiteralPath $sample -Raw).Trim().Split(' ')
        [pscustomobject]@{
            HostName = $label
            Mode = if ($Settings) { 'Settings' } else { 'Tray' }
            ReadyMs = [Math]::Round(([long]$fields[3] - $started) / 10000.0, 2)
            WorkingSet = [long]$fields[0]
            PrivateBytes = [long]$fields[1]
            Handles = [int]$fields[2]
            CpuMs = [Math]::Round([long]$fields[4] / 10000.0, 2)
            Threads = [int]$fields[5]
        }
    }
}
