# 热键宝（KeyVoke）概要设计说明书（HLD）

| 项目属性 | 说明 |
| --- | --- |
| 产品名称 | 热键宝（KeyVoke） |
| 架构风格 | 纯原生 C++20 分层事件驱动桌面架构（Win32 + COM + WIC + Core Audio + 自研 2D 软渲染画布） |
| 构建工具链 | LLVM-MinGW UCRT (`clang++` + `lld` + `llvm-windres`)，`-Oz -flto -nostdlib++` |
| 文档日期 | 2026-12-28 |

---

## 1. 架构设计目标与原则

1. **极致轻量与瞬时启动**：抛弃托管运行时与重型 UI 框架，托盘常驻模式不初始化 COM/RPC、不加载 `dwmapi`/`comdlg32`/`uxtheme`/`shcore` 等非必要 DLL，不创建任何常驻后台工作线程。
2. **零外部依赖单文件交付**：通过自研极简无异常 C++ 运行时（`minimal_rt.cpp`）与显式内联 GUID 表（`guids.h`），彻底脱离 `libc++.a`、`libc++abi`、`libunwind`、`libuuid.a` 与 MinGW `gdtoa/pformat`，仅链接系统核心 DLL 与内置 UCRT。
3. **高保真现代 UI 与原生体验融合**：使用 32 位 BGRA DIBSection 配合 SDF 抗锯齿绘制现代圆角卡片、开关、徽章与半透明 OSD，同时在输入场景嵌入真实 Win32 `EDIT` 控件以原生兼容中文 IME、剪贴板与无障碍交互。
4. **纵深安全防御**：最小权限（`asInvoker`）、零网络模块、`System32` DLL 搜索锁定、严格路径/AUMID/解析深度/图像尺寸边界检查，以及全量 PE 硬件/编译器安全缓解。

---

## 2. 系统总体分层架构

```mermaid
flowchart TB
    subgraph Entry["入口与应用协调层"]
        Main["main.cpp (wWinMain / DLL锁定)"]
        App["AppController (单实例 / 消息循环 / 事件分发)"]
    end

    subgraph UI["原生 UI 呈现层"]
        Tray["TrayService (托盘图标 / 右键菜单)"]
        MainWin["MainWindow (设置主界面 / 排序 / 导入导出)"]
        EditDlg["EditHotkeyDialog (应用搜索 / 虚拟列表 / 录制)"]
        RecDlg["RecordHotkeyDialog (内置热键录制)"]
        Osd["VolumeOsdWindow (UpdateLayeredWindow 半透明浮层)"]
        Canvas["Canvas + FontCache (SDF抗锯齿 / ClearType / 透明文字)"]
        Theme["ThemeService (浅色/深色主题 / DWM Chrome / DPI)"]
        Icons["IconLoader (按需异步 STA 图标加载器)"]
    end

    subgraph Core["核心业务服务层"]
        HK["HotkeyManager (RegisterHotKey + WH_KEYBOARD_LL回退)"]
        Launch["AppLauncher (AUMID优先/PWA隔离激活与启动)"]
        WinMgr["WindowManager (2/3 & 3/4居中 / DWM补偿 / 恢复)"]
        Audio["CoreAudioVolume (IAudioEndpointVolume ±4%)"]
        Disc["AppDiscoveryService (开始菜单 / Chromium / AppsFolder)"]
        Pinyin["PinyinMatcher (5-bit查表 + uint64位掩码)"]
        Cfg["ConfigService (JSON持久化 + YAML导入导出)"]
        Auto["AutoStartService (Registry Run / WinRT StartupTask)"]
    end

    subgraph Base["基础模型与极简运行时"]
        Models["Models + AppBranding (数据模型 / 排序 / 中英文)"]
        Common["common.h + guids.h + minimal_rt.cpp"]
    end

    Main --> App
    App --> Tray
    App --> MainWin
    App --> Osd
    App --> HK
    App --> Launch
    App --> WinMgr
    App --> Audio
    App --> Cfg
    App --> Auto

    MainWin --> EditDlg
    MainWin --> RecDlg
    MainWin --> Canvas
    MainWin --> Icons
    MainWin --> Theme
    EditDlg --> Canvas
    EditDlg --> Icons
    EditDlg --> Disc
    EditDlg --> Pinyin
    RecDlg --> Canvas
    Osd --> Canvas
    Icons --> Disc

    Core --> Models
    UI --> Models
    Models --> Common
```

---

## 3. 模块划分与源码映射

| 层级 | 模块文件 | 核心职责 |
| --- | --- | --- |
| 入口与协调 | `src/main.cpp`、`src/app.h/.cpp` | 锁定 `System32` DLL 搜索目录；单实例互斥量与唤醒事件；基于 `MsgWaitForMultipleObjects` 的零额外线程消息循环；全局热键动作路由 |
| 极简运行时与公共基础 | `src/minimal_rt.cpp`、`src/common.h`、`src/guids.h`、`src/resource.rc` | 无异常 `operator new/delete`、`SRWLOCK` 静态初始化守卫、`__hash_memory`/`__next_prime`；UTF-8/16 转换、安全路径/注册表读取、懒加载系统 DLL、20 个 COM GUID 内联定义、资源与版本信息 |
| 领域模型与本地化 | `src/models.h/.cpp`、`src/branding.h/.cpp` | `HotkeyBinding` 解析/展示/5 级排序、`AppConfig`、`CustomHotkeyEntry`、`DiscoverableApp`、PWA/UWP AUMID 判定；系统语言检测与 `--lang=` 覆盖 |
| 热键与动作执行 | `src/hotkey_manager.h/.cpp`、`src/app_launcher.h/.cpp`、`src/window_manager.h/.cpp`、`src/core_audio.h/.cpp` | 消息窗口 `WM_HOTKEY` 与 256 桶 `WH_KEYBOARD_LL` 回退；窗口枚举与严格 AUMID PWA 匹配；窗口居中/恢复与 DWM 边框补偿；Core Audio 主音量控制 |
| 应用发现与检索 | `src/app_discovery.h/.cpp`、`src/pinyin_matcher.h/.cpp`、`src/pinyin_table.h` | 并行扫描开始菜单 `.lnk`、Edge/Chrome Web Apps 与 `FOLDERID_AppsFolder`；图标多源提取与单色反色；5-bit O(1) 拼音表与位掩码模糊匹配 |
| 配置与自启动 | `src/config.h/.cpp`、`src/autostart.h/.cpp` | RFC-8259 递归深度受限 JSON 解析/格式化、原子保存、便携 YAML 导出与按名重关联导入；注册表 `Run` 与 MSIX 原生 WinRT `StartupTask` |
| 图形、主题与托盘 | `src/canvas.h/.cpp`、`src/theme.h/.cpp`、`src/icon_loader.h/.cpp`、`src/tray.h/.cpp` | 32 位 DIBSection 与 SDF 抗锯齿绘制；深浅色配色与 DWM 标题栏/圆角适配；300ms 自动退出 STA 图标加载器；4×4 超采样托盘图标与右键菜单 |
| 交互窗口 | `src/main_window.h/.cpp`、`src/edit_dialog.h/.cpp`、`src/record_dialog.h/.cpp`、`src/volume_osd.h/.cpp` | 设置主界面（自定义/内置卡片、排序、开关、提示、滚动条）；添加/编辑模态框（虚拟化列表 + IME 编辑框 + 录制框）；内置热键录制框；半透明无焦点音量 OSD |

---

## 4. 核心业务时序设计

### 4.1 启动、单实例唤醒与消息循环

```mermaid
sequenceDiagram
    participant OS as Windows Shell
    participant P1 as 已有实例 (KeyVoke)
    participant P2 as 新启动实例
    participant Tray as TrayService

    OS->>P1: 启动 (wWinMain)
    P1->>P1: SetDefaultDllDirectories(SYSTEM32)
    P1->>P1: CreateMutexW(Local\KeyVoke_SingleInstance) = 新建
    P1->>P1: CreateEventW(Local\KeyVoke_Wakeup)
    P1->>P1: ConfigService::Load() & HotkeyManager::ApplyConfig()
    P1->>Tray: Shell_NotifyIconW(NIM_ADD)
    P1->>P1: MsgWaitForMultipleObjects(wakeupEvent, QS_ALLINPUT)

    OS->>P2: 用户再次双击 KeyVoke.exe
    P2->>P2: CreateMutexW -> ERROR_ALREADY_EXISTS
    P2->>P1: OpenEventW + SetEvent(wakeupEvent)
    P2-->>OS: 立即退出 (exit 0)
    P1->>P1: MsgWaitForMultipleObjects 返回 WAIT_OBJECT_0
    P1->>P1: ShowMainWindow() 前置展示主界面
```

### 4.2 全局热键触发与回退分发

```mermaid
sequenceDiagram
    participant User as 用户按键
    participant Win as Windows 输入子系统
    participant HK as HotkeyManager
    participant App as AppController
    participant Act as Launcher / WindowMgr / Audio

    alt 正常路径: RegisterHotKey 成功
        User->>Win: 按下全局组合键
        Win->>HK: WM_HOTKEY (发送到 HWND_MESSAGE)
        HK->>App: 回调 OnHotkeyTriggered(action)
    else 回退路径: RegisterHotKey 被占用
        User->>Win: 按下被占用组合键
        Win->>HK: WH_KEYBOARD_LL -> O(1) hookBuckets_[vkCode]
        HK->>Win: 若含 Win 键则注入 0xE8 KEYUP 抑制开始菜单
        HK->>HK: PostMessageW(WM_APP_HOOK_HOTKEY, generation, actionIdx)
        HK-->>Win: 返回 1 吞掉原按键
        HK->>App: 消息循环校验 generation 后回调 OnHotkeyTriggered
    end

    App->>Act: LaunchOrActivate / ResizeForegroundWindow / AdjustPercent+OSD
```

---

## 5. 关键架构决策

### 5.1 渲染与 UI 技术选型
- **不采用 Direct2D 硬件目标**：硬件 D3D11/DXGI 会引入 30–50 MiB 工作集与多条 GPU 驱动线程，背离工具常驻极简占用的目标。
- **采用 32 位 DIBSection + SDF 抗锯齿 + GDI ClearType + 原生 `EDIT` 控件**：
  - 所有圆角矩形、描边、圆形开关、分数斜线由像素级有向距离场（SDF）抗锯齿绘制，高 DPI（200%+）边缘锐利无锯齿；
  - 文本采用原生 `Segoe UI Variable Text` / `Segoe UI` + `Segoe MDL2 Assets` ClearType 渲染，保证中英文混排与符号一致性；
  - 文本输入框使用无边框原生 `EDIT` 子窗口并通过 `WM_CTLCOLOREDIT` 与主画布配色无缝融合，获得 100% 原生中文 IME 与编辑能力；
  - `MainWindow::HideWindow()` 与 `VolumeOsdWindow::Hide()` 立即销毁后备 DIBSection，确保隐藏回托盘后像素内存归零。

### 5.2 线程模型与生命周期安全
- **主线程（UI/消息线程）**：运行全部窗口、托盘与热键消息分发；使用 `MsgWaitForMultipleObjects` 兼顾单实例唤醒，托盘待机零额外唤醒线程；按需调用 `EnsureComInitialized()` 延迟初始化 STA COM。
- **异步图标线程（`IconLoader`）**：按需拉起单条 STA 线程处理可视行图标提取，队列空闲 300 ms 自动退出；通过 `SRWLOCK` + `CONDITION_VARIABLE` + 原子引用计数 `SharedState` 保证窗口关闭时零悬挂指针。
- **异步应用扫描线程（`AppDiscoveryService::DiscoverAsync`）**：弹窗打开或 YAML 导入时后台扫描，结果通过原子引用计数桥接对象（`ScanBridge` / `ImportBridge`）加锁移交主线程，消息 `LPARAM` 不传递裸指针，杜绝窗口提前关闭引起的泄漏或句柄复用风险。

### 5.3 构建、体积优化与安全缓解体系
- **编译策略**：`-std=c++20 -Oz -flto -ffunction-sections -fdata-sections -fno-rtti -fno-exceptions -fno-unwind-tables -nostdlib++ -s -Wl,--gc-sections -Wl,--icf=all`。
- **二进制安全缓解**：`-fstack-protector-strong`（栈金丝雀）、`-mguard=cf`（Windows CFG）、`-Wl,-Xlink=-cetcompat`（Intel CET 影子栈）、自动开启 `DYNAMIC_BASE` / `HIGH_ENTROPY_VA` / `NX_COMPAT`。
- **双分发渠道**：[build.ps1](file:///d:/Work/KeyVoke/build.ps1) 生成便携单文件 `KeyVoke.exe`（约 256 KiB）；[build-msix.ps1](file:///d:/Work/KeyVoke/build-msix.ps1) 结合 [AppxManifest.xml](file:///d:/Work/KeyVoke/msix/AppxManifest.xml) 与多语言 `resources.pri` 打包 Microsoft Store x64 MSIX 安装包。
