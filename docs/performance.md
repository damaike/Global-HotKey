# KeyVoke C# 性能与资源占用对比

Windows 11 x64 本机实测。优化前取自提交 `19640ba`，优化后为 `v1.0.4.20261228` 的 C# 优化代码。使用相同的 .NET Framework 4.8 构建工具和 Release 配置。两个版本的功能检查均通过。

直接启动到托盘时，进程工作集减少约 39 MiB。首次打开设置后，两版工作集只相差约 0.7 MiB。列表内容未变化时可以跳过重建，这项操作加速超过 100 倍。程序整体未达到 100 倍加速或资源占用降至 1% 的目标。

## 启动与进程资源

| 指标 | 仅托盘，优化前 | 仅托盘，优化后 | 变化 | 打开设置，优化前 | 打开设置，优化后 | 变化 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 就绪耗时 | 141.22 ms | 111.36 ms | −21.1% | 237.08 ms | 232.15 ms | −2.1% |
| 工作集 | 79.52 MiB | 40.57 MiB | −49.0% | 90.02 MiB | 89.32 MiB | −0.8% |
| 私有字节 | 70.39 MiB | 34.95 MiB | −50.4% | 101.77 MiB | 100.95 MiB | −0.8% |
| 累计 CPU 时间 | 203.12 ms | 125.00 ms | −38.5% | 250.00 ms | 250.00 ms | 持平 |
| 句柄数 | 878 | 292 | −66.7% | 894 | 896 | +2 个 |
| 线程数 | 12 | 11 | −1 个 | 12 | 12 | 持平 |

- 两种模式分别启动新进程，各预热一次后交替运行 7 轮，报告各指标中位数。使用默认配置和隔离的单实例标识，跳过自启动同步和真实热键注册。
- 仅托盘从进程创建计时至托盘图标创建完成。打开设置还包括窗口创建和首次布局，测试窗口透明且不抢焦点。进程资源在就绪约 900 ms 后采集，未测长时间驻留、关闭设置后的回收或空闲 CPU 占用率。
- 工作集是当前驻留的物理内存，私有字节是进程专用的已提交内存。两者有重叠。CPU 时间统计进程创建至采样时各线程累计的处理器时间，受系统计时精度影响。
- 优化版延迟加载主题和界面资源，所以直接启动到托盘时节省最多。默认启动会打开设置。日常只用热键时，可勾选“启动直接到托盘”或传入 `--tray`。
- Release 可执行文件从 148 KiB 增至 153.5 KiB，增加 5.5 KiB。

## 界面、应用扫描和配置导入

| 操作 | 优化前 | 优化后 | 加速比 | 优化前分配 | 优化后分配 | 分配量变化 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 扫描本机 151 个应用 | 640.9909 ms | 331.5038 ms | 1.93 倍 | 11,817,792 B | 493,016 B | −95.8% |
| 刷新 20 条快捷键，内容未变化 | 18.8123 ms | 0.0124 ms | 1,517 倍 | 3,791,705 B | 1,520 B | −99.96% |
| 切换 20 条中一条的启用状态并刷新 | 19.4530 ms | 17.7347 ms | 1.10 倍 | 3,791,390 B | 3,844,316 B | +1.4% |
| 在 1,000 个应用中单次搜索新词 | 0.4461 ms | 0.1761 ms | 2.53 倍 | 218,933 B | 18,712 B | −91.5% |
| 在 1,000 个应用中连续输入和退格 9 次 | 6.1179 ms | 0.1615 ms | 37.88 倍 | 1,732,160 B | 130,960 B | −92.4% |
| 从 2,000 个候选项匹配 1,000 条 YAML 记录 | 28.2816 ms | 1.6733 ms | 16.90 倍 | 1,880,968 B | 1,693,496 B | −10.0% |

每项预热后测 5 组，取每次操作耗时和分配量的中位数。`GC.GetAllocatedBytesForCurrentThread` 只计算测试线程新分配的托管字节，不能据此推算进程节约了多少常驻内存。

- 扫描计时止于可搜索列表返回。优化前预加载 151 个图标，优化后按需加载，部分开销推迟到显示列表时。
- 刷新测试在隐藏的 WPF 渲染目标上完成，包含布局。修改时每轮切换一行的启用状态并刷新，检查复选框状态。未计入写入配置和重新注册热键。
- 搜索计时包含文本变更与结果更新，未计入屏幕绘制。导入测试使用预构造的应用列表，不包含系统扫描。
- 功能检查覆盖列表增删和刷新、图标加载、热键消息分发、拼音和多音字搜索、文件名匹配、分类筛选及混合 YAML 导入。

## 复测

在 Windows x64 项目根目录用 PowerShell 7 运行。需要 Git 和 .NET Framework 4.8。测试副本和输出保存在 `bin` 目录。

```powershell
.\build.ps1
git archive -o bin\baseline.zip 19640ba -- App.xaml.cs App.config App.xaml app.ico app.manifest KeyVoke.csproj Models Native Properties Services UI
Expand-Archive -LiteralPath bin\baseline.zip -DestinationPath bin\baseline -Force
& "$env:windir\Microsoft.NET\Framework64\v4.0.30319\MSBuild.exe" .\bin\baseline\KeyVoke.csproj /p:Configuration=Release /t:Rebuild /v:minimal /nologo

.\tests\MeasureTray.ps1 -Baseline .\bin\baseline | Export-Csv .\bin\tray-comparison.csv
.\tests\MeasureTray.ps1 -Baseline .\bin\baseline -Settings | Export-Csv .\bin\settings-comparison.csv
.\tests\Measure.ps1 .\bin\baseline\bin\Release\KeyVoke.exe | Tee-Object -FilePath bin\benchmark-before.txt
.\tests\Measure.ps1 | Tee-Object -FilePath bin\benchmark-after.txt
```
