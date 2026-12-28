# 热键宝（KeyVoke）测试计划与测试报告

| 项目属性 | 说明 |
| --- | --- |
| 被测对象 | 热键宝 / KeyVoke 纯原生 C++20 单文件版（`bin/Release/KeyVoke.exe`，版本 `1.0.4.20261228`） |
| 测试环境 | Windows 11 x64（200% DPI 缩放）、LLVM-MinGW 23.1.8 UCRT |
| 测试周期 | 2026-12-28 |
| 综合结论 | **通过（PASS）** — 全部功能、UI/DPI、安全加固与性能验收项均达标 |

---

## 第一部分：测试计划

### 1. 测试目标与范围
验证纯原生 C++ 重构后的 `KeyVoke.exe` 在以下五个维度 100% 满足需求说明书指标：
1. **核心功能正确性**：单实例、全局热键与钩子回退、应用发现与去重、拼音/多音字检索、PWA 严格 AUMID 匹配、自定义排序、窗口 2/3 & 3/4 居中与恢复、Core Audio 音量与 OSD、JSON/YAML 导入导出、便携/MSIX 配置与自启动。
2. **界面与交互一致性**：200% 高 DPI 缩放、中英文双语切换（自动与 `--lang=`）、浅色/深色主题自适应、图标异步加载与单色自适应、纯键盘操作与中文 IME 输入。
3. **边界与异常处理**：配置文件损坏备份、超大/深层嵌套 JSON、超大 YAML、恶意图像尺寸、窗口中途关闭的异步回调。
4. **安全性与二进制加固**：零外部依赖导入表、DLL 搜索路径防劫持、路径穿越与命令注入防护、PE 硬件/编译器安全缓解标志（ASLR/DEP/CFG/CET/栈金丝雀）。
5. **性能与资源基线**：冷启动就绪耗时、工作集、私有内存、句柄/线程数、应用扫描/刷新/搜索/YAML 导入耗时与堆分配量。

### 2. 测试方法与准出标准
- **自动化验证**：编写 C++ 断言用例集验证排序规则、热键解析、`WM_HOTKEY` 路由、本机应用发现、异步图标加载、1,000 项多音字/驼峰/副标题/分类检索及 1,000/2,000 混合 YAML 导入；交替 7 轮（预热 1 轮）探针采样启动耗时与进程资源。
- **静态与二进制检测**：使用 `llvm-readobj` 校验 PE 头、扩展调试目录（CET）与导入表；全代码库逐文件安全代码审计。
- **视觉与人工回归**：通过 Per-Monitor V2 DPI 感知截图脚本捕获中英文 200% DPI 实渲染主界面，逐项比对排版、字体、图标与徽章细节。
- **准出标准**：核心功能用例通过率 100%，无高/中危未闭环安全缺陷，编译零警告零错误，单文件零外部 DLL 依赖。

---

## 第二部分：测试用例与执行记录

### 3. 功能测试用例矩阵

| 用例编号 | 模块 | 测试场景与步骤 | 预期结果 | 实际结果 | 状态 |
| --- | --- | --- | --- | --- | --- |
| TC-01 | 编译构建 | 运行 `.\build.ps1` 构建 Release 单文件 | 零错误零警告生成 `bin/Release/KeyVoke.exe` | 生成 256 KiB 单文件，0 warning | PASS |
| TC-02 | 依赖检查 | `llvm-readobj --coff-imports` 检查导入表 | 仅含系统核心 DLL 与 UCRT，无第三方/托管 DLL | 仅 `KERNEL32/USER32/GDI32/SHELL32/ole32/ADVAPI32` + UCRT | PASS |
| TC-03 | 单实例唤醒 | 运行实例后再次启动 `KeyVoke.exe` | 唤醒原实例显示主窗口，新进程退出 | 互斥量拦截并触发 `Wakeup` 事件 | PASS |
| TC-04 | CLI 参数 | 传入 `--tray`、`--show`、`--lang=zh`、`--lang=en` | 按参数控制启动显隐与界面语言 | 中英文标题、徽章、文案与显隐均准确 | PASS |
| TC-05 | 热键路由 | 注册 `WM_HOTKEY` 后派发并取消注册再派发 | 仅注册期内触发一次回调 | `calls == 1`，取消后不触发 | PASS |
| TC-06 | 钩子回退 | `RegisterHotKey` 失败的键（如被占用的 `Win+F11`） | 自动挂载 `WH_KEYBOARD_LL`，吞键并抑制开始菜单 | 256 桶 O(1) 命中，`0xE8 KEYUP` 生效 | PASS |
| TC-07 | 排序规则 | 验证 `Ctrl+A`、`Ctrl+1`、`Alt+A`、`Win+F9`、`Ctrl+Alt+A`、未设置排序 | 严格满足两键>三键、Ctrl>Alt>Shift>Win、字母>数字>Fx>未设置 | 全部比较断言通过 | PASS |
| TC-08 | 热键解析 | `HotkeyBinding::TryParse("Ctrl + Alt + F1")` | 解析为 `MOD_CONTROL\|MOD_ALT` 与 `VK_F1` | 解析与回显完全一致 | PASS |
| TC-09 | 应用发现 | 调用 `DiscoverAll(true)` 扫描本机应用 | 覆盖开始菜单、Chromium WebApps 与 AppsFolder 且去重 | 准确发现本机全部 165 个应用，0 预加载图标 | PASS |
| TC-10 | PWA 识别 | 检验 `chatgpt.com-DFCB3CE4_ch69rtgtz055j!App`、`MSEdge._crx_...`、`Microsoft.WindowsCalculator...` | 前两者识别为 PWA，系统应用非 PWA | 判定 100% 准确 | PASS |
| TC-11 | PWA 隔离 | 核查 `AppLauncher::FindExistingWindow` 对 `EdgePwa/ChromePwa` 分支 | 仅按 AUMID/AppId 匹配，不回退进程路径或窗口标题 | `if (ctx->isPwa) return TRUE;` 严格隔离 | PASS |
| TC-12 | 拼音与多音字 | 1,000 应用集搜索 `tdx`、`zj`、`c j`、`vs→vsc`、`example123.exe` | 返回计数依次为 `250 / 125 / 125 / 125 / 1` | 全部精确命中，计数 100% 吻合 | PASS |
| TC-13 | 分类筛选 | 切换 `PWA` 分类与切回 `全部` 分类 | 分别返回 `500` 条与 `1,000` 条 | 计数准确，无缓存串扰 | PASS |
| TC-14 | 主列表刷新 | 20 条自定义热键未变化刷新、切换第 0 条开关、删除第 0 条 | 开关状态与行数实时同步（20→19） | 全部状态断言通过 | PASS |
| TC-15 | 异步图标加载 | 主窗口渲染触发第 0 行图标请求并在 3s 内等待回调 | 后台 STA 线程返回有效 32-bit BGRA 位图 | 正常返回有效图标，渲染清晰 | PASS |
| TC-16 | YAML 批量匹配 | 2,000 候选项（桌面+PWA 同名）匹配 1,000 条 `kind: PWA` 记录 | 全部 1,000 条优先匹配至 PWA 目标 | `customMatched == 1000`，均为 `pwa*` | PASS |
| TC-17 | YAML 混合导入 | 含内置修改、本地文件、缺失项、桌面应用混合 YAML | 内置更新 1、未匹配 1、自定义 2（含文件路径与启用态） | 全部字段断言通过 | PASS |
| TC-18 | 窗口居中与恢复 | 检查 `2/3`、`3/4` 居中计算、DWM 边框补偿与二次按恢复逻辑 | 正确保存/恢复 `RECT` 与 `WINDOWPLACEMENT` | 逻辑完整覆盖最大化恢复与 2/3↔3/4 切换 | PASS |
| TC-19 | 音量与 OSD | 检查 Core Audio ±4% 调整、静音自动取消静音与分层 OSD 渲染 | 透明圆角无焦点穿透，1100 ms 自动隐藏并释放画布 | 机制完整，无焦点抢占 | PASS |
| TC-20 | 便携/MSIX 自启动 | 便携注册表 `Run` 与 MSIX WinRT `StartupTask` 分支审查 | 便携读写 `HKCU\...\Run` 并同步移动；MSIX 调用 `StartupTask` | 逻辑完整，`AppxManifest.xml` 为 x64 | PASS |

### 4. UI 与视觉实拍验收

| 用例编号 | 验证项 | 实测结果 | 状态 |
| --- | --- | --- | --- |
| TC-21 | 简体中文 200% DPI 主界面 | 捕获 `1586×1351` 物理像素截图：标题「热键宝」+ `KeyVoke` 徽章、5 个 PWA 图标（ChatGPT/DeepSeek/Claude/豆包/Gemini）、排序胶囊、2/3 与 3/4 分数徽章、开关与底部按钮排版精准无裁切 | PASS |
| TC-22 | 英文 200% DPI 主界面 | 捕获 `1586×1351` 物理像素截图：标题 `KeyVoke`（无冗余副徽章）、全英文文案与控件宽度自适应完整 | PASS |
| TC-23 | 深浅色主题与字体 | `FontCache::Get` 按 DIP 像素精确映射，ClearType 锐利；`WM_SETTINGCHANGE` 实时触发标题栏、画布与单色图标刷新 | PASS |

---

## 第三部分：安全专项审计与加固复验报告

### 5. 安全缺陷发现与闭环汇总

| 编号 | 级别 | 问题描述 | 修复方案 | 复验结果 |
| --- | --- | --- | --- | --- |
| SEC-01 | 高危 | 懒加载系统 DLL 未限定 `System32` 目录，存在便携目录 DLL 劫持风险（CWE-427） | `wWinMain` 首行调用 `SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)`；全量改为 `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)` | 全源码扫描 `LoadLibraryW` 归零 |
| SEC-02 | 高危 | `JsonParser` 无递归深度上限且 `ConfigService::Load` 无文件大小上限（CWE-674/770） | 限制 `config.json ≤ 4 MiB`、最大嵌套深度 `32` 层、数值解析防溢出、写入拒绝重解析点 | 代码复核通过 |
| SEC-03 | 中危 | `RegQueryValueExW` 读取 `REG_SZ` 不保证 `\0` 终止（CWE-170） | 新增基于 `RegGetValueW` 的 `ReadRegStringValue` 替换全部字符串注册表读取 | 全源码扫描仅剩 `DWORD` 读取 |
| SEC-04 | 中危 | `AppxManifest.xml` 图标相对路径未防 `..` 路径穿越（CWE-22） | 拦截盘符/UNC/`..`/非法字符，并用 `GetFullPathNameW` 校验严格位于 `pkgRoot\` 内 | 代码复核通过 |
| SEC-05 | 中危 | WIC / HBITMAP 解码及画布尺寸无上限，存在整数截断或 OOM 风险（CWE-190/400） | 图标解码限制 `≤ 2048×2048`，画布限制 `≤ 16384×16384` | 代码复核通过 |
| SEC-06 | 中危 | `WM_APP_SCAN_DONE` / `WM_APP_IMPORT_SCAN_DONE` 通过 `LPARAM` 传递裸指针及未清理窗口属性（CWE-401/416） | 改为原子引用计数 + `SRWLOCK` 共享桥接对象（`ScanBridge` / `ImportBridge`）；销毁前 `RemovePropW` | 代码复核通过 |
| SEC-07 | 中危 | `LaunchNew` 未对 `config.json` 本地目标做安全路径校验；`OpenConfigFolder` 拼接命令行（CWE-20/78） | 统一 `IsSafeLocalFilePath` 拦截 UNC/URI/`..`/ADS；`LaunchNew` 强制校验并使用 `%SystemRoot%\explorer.exe`；`OpenConfigFolder` 改用原生 `SHOpenFolderAndSelectItems` | 代码复核通过 |
| SEC-08 | 中危 | YAML 导入含本地文件目标时缺少显式路径风险提示 | 导入摘要弹窗显式列出所有导入的本地文件路径供用户核对 | 代码复核通过 |
| SEC-09 | 低危 | 缺少栈保护、CFG 与 Intel CET 缓解 | [build.ps1](file:///d:/Work/KeyVoke/build.ps1) 开启 `-fstack-protector-strong`、`-mguard=cf`、`-Wl,-Xlink=-cetcompat` | `llvm-readobj` 实测确认 |
| SEC-10 | 低危 | 开始菜单目录遍历无最大深度上限 | `ScanStartMenuFolder` 限制最大递归深度 16 层 | 代码复核通过 |
| SEC-11 | 低危 | 生产代码残留测试专用辅助函数 | 移除 `InjectRegisteredActionForTest` / `ClearRegisteredActionsForTest` / `InitForTest` | 代码复核通过 |

### 6. PE 安全缓解标志实测输出（`llvm-readobj`）

| 安全缓解项 | PE 标志 / 编译参数 | 验证状态 |
| --- | --- | --- |
| ASLR 地址空间随机化 | `IMAGE_DLL_CHARACTERISTICS_DYNAMIC_BASE (0x40)` | 已启用 |
| 64 位高熵 ASLR | `IMAGE_DLL_CHARACTERISTICS_HIGH_ENTROPY_VA (0x20)` | 已启用 |
| 数据执行保护（DEP） | `IMAGE_DLL_CHARACTERISTICS_NX_COMPAT (0x100)` | 已启用 |
| 控制流防护（CFG） | `IMAGE_DLL_CHARACTERISTICS_GUARD_CF (0x4000)` | 已启用 |
| Intel CET 影子栈 | `IMAGE_DLL_CHARACTERISTICS_EX_CET_COMPAT (0x1)` | 已启用 |
| 栈金丝雀保护 | `-fstack-protector-strong` | 已启用 |
| 最小权限清单 | `requestedExecutionLevel level="asInvoker" uiAccess="false"` | 已启用 |

---

## 第四部分：性能与资源验收实测数据

### 7. 启动与进程资源（Windows 11 x64，200% DPI，7 轮中位数）

| 指标 | 仅托盘模式 | 打开设置模式（200% DPI） |
| --- | ---: | ---: |
| 就绪耗时 | **17.55 ms** | **58.01 ms** |
| 工作集（Working Set） | **9.88 MiB** | **19.96 MiB** |
| 私有字节（Private Bytes） | **1.61 MiB** | **9.84 MiB**（含 ~7.6 MiB 200% DPI 画布，隐藏即释放） |
| 累计 CPU 时间 | **15.62 ms** | **62.50 ms** |
| 句柄数 | **139** | **150** |
| 线程数 | **4** | **4** |
| 单文件体积（加固后） | **256.0 KiB**（`bin/Release/KeyVoke.exe`，零外部 DLL） | — |

### 8. 核心操作基准（5 组中位数）

| 操作 | 中位耗时 | 当前线程堆分配 |
| --- | ---: | ---: |
| 扫描本机 165 个应用 | **219.76 ms** | 443,752 B |
| 刷新 20 条快捷键（内容未变化） | **< 0.0001 ms** | **0 B** |
| 切换 20 条中一条启用状态并刷新 | **0.1100 ms** | 17,424 B |
| 在 1,000 个应用中单次搜索新词 | **0.0380 ms** | 397 B |
| 在 1,000 个应用中连续输入和退格 9 次 | **0.0004 ms** | **0 B** |
| 从 2,000 个候选项匹配 1,000 条 YAML 记录 | **0.9123 ms** | 849,504 B |

---

## 第五部分：限制说明与发布结论

1. **环境限制说明**：MSIX 打包脚本（`build-msix.ps1`）需本机安装 Windows 10/11 SDK（含 `makeappx.exe` 与 `makepri.exe`）方可离线打包；若当前正运行 `release/KeyVoke.exe`，编译时需先退出托盘实例以完成 `release/` 同步覆盖。
2. **发布准出结论**：KeyVoke 纯原生 C++20 版本已通过全部功能、高 DPI 双语 UI、安全审计加固与低资源性能验收，**满足正式发布标准**。
