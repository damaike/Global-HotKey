# 热键宝（KeyVoke）软件需求说明书（SRS）

| 项目属性 | 说明 |
| --- | --- |
| 产品名称 | 热键宝（简体中文）/ KeyVoke（其他语言） |
| 产品版本 | `1.1.0.20261228`（文件版本 `1.1.0.1228`） |
| 目标平台 | Windows 10（1809 / Build 17763+）与 Windows 11 x64 |
| 技术形态 | 纯原生 C++20 单文件桌面程序（`KeyVoke.exe`，零外部运行时依赖） |
| 文档日期 | 2026-12-28 |

---

## 1. 引言

### 1.1 编写目的
本文档明确定义 **热键宝（KeyVoke）** 的全部功能性需求、非功能性需求、外部接口规范与约束条件，作为概要设计、详细设计、编码实现与测试验收的权威依据。

### 1.2 产品定位
KeyVoke 是一款面向 Windows 桌面高效办公用户的全局快捷键与效率工具，聚焦以下核心痛点：
- 通过单一全局快捷键一键**启动或切换**常用桌面应用、Edge/Chrome PWA、系统 UWP 应用与本地文件，消除任务栏/Alt+Tab 查找成本；
- 一键将当前前台窗口垂直撑满并按 **2/3 宽** 或 **3/4 宽** 居中显示，再次按下即可恢复原始位置与尺寸；
- 通过 Core Audio 精确按 **±4%** 步进调节系统主音量并展示极简无焦点穿透浮层提示（OSD）；
- 极致轻量（单文件约 256 KiB、托盘常驻私有内存约 1.6 MiB）、100% 离线隐私安全、开箱即用。

### 1.3 术语与缩略语
| 术语 | 含义 |
| --- | --- |
| AUMID | Application User Model ID，Windows 用于唯一标识 UWP / MSIX / PWA 应用窗口与快捷方式的标识 |
| PWA | Progressive Web App，本文特指通过 Microsoft Edge 或 Google Chrome 安装的独立窗口 Web 应用 |
| OSD | On-Screen Display，音量调节时在屏幕底部显示的无焦点、鼠标穿透浮层 |
| MSIX | Microsoft Store 及现代 Windows 桌面应用的打包格式 |
| DWM | Desktop Window Manager，Windows 桌面窗口管理器 |

---

## 2. 功能性需求

### FR-01：单实例运行与命令行参数
1. 系统通过会话级命名互斥量（`Local\KeyVoke_SingleInstance_7E2B8D3C`）保证同一用户登录会话仅运行一个实例。
2. 当用户重复启动程序时，新进程应通过命名事件（`Local\KeyVoke_Wakeup_7E2B8D3C`）唤醒已有实例并展示主设置窗口，随后自身立即退出。
3. 支持以下可选命令行参数（大小写不敏感）：
   - `--show`：本次启动强制显示主设置窗口；
   - `--tray`：本次启动强制直接驻留系统托盘，不打开主窗口；
   - `--lang=zh` / `--lang=en`：手动覆盖系统语言自动检测，强制使用简体中文或英文界面。

### FR-02：全局快捷键注册、回退与冲突检测
1. 支持 `Ctrl`、`Alt`、`Shift`、`Win` 任意非空修饰键组合搭配主键（字母、数字、小键盘、标点、方向键、`F1–F24`、`Space`、`Tab`、`Enter`、`Esc`、`Home/End/PgUp/PgDn/Ins/Del` 等）。
2. 优先调用 Win32 `RegisterHotKey` 注册全局热键：
   - 音量增减热键允许长按连发（不附加 `MOD_NOREPEAT`）；
   - 其余热键默认启用 `MOD_NOREPEAT` 防止误连发。
3. 当某些热键被操作系统或其他软件占用导致 `RegisterHotKey` 失败（如部分系统中的 `Win+F11`）时，自动回退至轻量级 `WH_KEYBOARD_LL` 低级键盘钩子接管触发；若钩子亦无法安装，在界面对应条目下方显示冲突警告提示。
4. 钩子吞掉含 `Win` 的组合键时，需注入虚拟键释放事件抑制 Windows 开始菜单误弹出。
5. 支持一键「暂停全局快捷键 / 恢复运行」，暂停期间释放全部热键注册与键盘钩子；打开「添加/编辑快捷键」或「修改内置快捷键」弹窗时自动临时暂停，关闭弹窗后恢复原状态。
6. 录制快捷键时实时校验是否与其他内置或自定义快捷键冲突，冲突时禁止保存并提示冲突目标名称。

### FR-03：应用与文件发现
1. 自动扫描三类应用来源并合并去重：
   - **开始菜单快捷方式**：递归扫描当前用户与公共开始菜单 Programs 目录下的 `.lnk` 文件，解析目标路径、启动参数、工作目录、图标位置与 `AppUserModelId`，过滤卸载程序、帮助文档（`.chm/.hlp/.txt/.pdf/.url/.html`）等非应用项；
   - **Chromium 本地 Web Applications**：扫描 Microsoft Edge 与 Google Chrome 各 Profile 目录下的 `Web Applications\_crx_*` 子目录，补全未创建开始菜单快捷方式的 PWA；
   - **现代应用目录**：枚举 `shell:AppsFolder` 下的 UWP 系统应用、Microsoft Store / MSIX 桌面应用及 AppX 打包 PWA（例如 `<host>-<8位十六进制>_<publisher>!App`）。
2. 自动将应用归类为：`StartMenu`（应用）、`EdgePwa` / `ChromePwa`（PWA）、`Uwp`（系统应用）、`File`（本地文件）。
3. 历史配置中以 `Uwp` 保存的 PWA 或第三方 MSIX 应用在加载配置时自动迁移为正确分类。
4. 应用图标采用**按需异步提取**，扫描阶段不预加载图标；仅当列表行进入可视区域时按以下优先级提取：AppXManifest 主题自适应 PNG（浅色优先 `altform-lightunplated`，深色优先 `altform-unplated`）→ `IShellItemImageFactory`（对纯白/纯黑单色图标按当前主题自动反色以防隐形）→ `.ico` → `ExtractIconExW` → `SHGetFileInfoW`。

### FR-04：拼音首字母、多音字与分类检索
1. 添加/编辑快捷键弹窗支持实时搜索已扫描应用：
   - 支持全名精确匹配、名称前缀匹配、名称子串匹配、可执行文件名（副标题）匹配；
   - 支持汉字转拼音首字母连续匹配与跳字子序列匹配（覆盖 `U+4E00–U+9FFF` 全部汉字）；
   - 支持常见多音字全读音首字母匹配（例如 `CJ` 与 `ZJ` 均可匹配「长江」，`TDX` 可同时匹配「通达信」与 `Tell Dax Xany`）；
   - 支持英文单词及驼峰命名首字母拆分（例如 `VSC` 匹配 `Visual Studio Code`，`PT` 匹配 `PowerToys`）。
2. 支持按分类胶囊快速筛选：`全部`、`应用`、`Edge / Chrome PWA`、`系统应用`。
3. 支持在「应用 / PWA」与「指定文件」两种模式之间切换，文件模式支持手动输入或通过系统文件对话框浏览任意本地文件。

### FR-05：智能启动与窗口切换（PWA 严格按 AUMID 匹配）
1. 按下自定义快捷键时，先枚举当前桌面可见、非工具窗口、非隐藏（非 Cloaked）、非壳层（`Progman/WorkerW/Shell_TrayWnd`）的顶层窗口：
   - **规则 1（最高优先级，且为 PWA 的唯一匹配规则）**：读取窗口属性存储 `PKEY_AppUserModel_ID`，按 `AppUserModelId` 精确匹配或按 Chromium `--app-id` 子串匹配；
   - **PWA 严格隔离**：当条目类型为 `EdgePwa` 或 `ChromePwa` 时，**严禁**回退到进程路径或窗口标题匹配，确保绝不会误切到普通 Edge/Chrome 浏览器窗口；
   - **规则 2（普通桌面应用）**：按窗口所属进程完整路径或可执行文件名匹配；
   - **规则 3（UWP 应用与本地文件）**：按窗口标题匹配（UWP 支持 `ApplicationFrameHost.exe` 宿主窗口标题包含匹配；文件支持带/不带扩展名标题匹配）。
2. 若找到已打开窗口，若处于最小化状态则先还原，并通过线程输入附加（`AttachThreadInput`）前置激活；若未运行，则按安全路径校验规则启动对应目标。

### FR-06：自定义快捷键列表排序
1. 当自定义快捷键数量大于 1 条时，主界面列表上方展示排序栏，支持：
   - **按名称**（正序 / 倒序，本地化忽略大小写，同名时以快捷键顺序作为次级排序）；
   - **按快捷键**（正序 / 倒序），正序规则严格定义为：
     1. 已设置有效快捷键优先于未设置；
     2. 按键总数少优先（两键 > 三键 > 四键）；
     3. 修饰键优先级字典序：`Ctrl > Alt > Shift > Win`；
     4. 主键类别优先级：字母（A–Z）> 数字（0–9 / Num0–9）> 标点符号 > 方向键 > 功能键（F1–F24）> 其他按键；
     5. 同类主键按自然顺序升序（主键盘数字排在小键盘数字前）。
2. 再次点击当前激活排序按钮切换正序（`↑`）/ 倒序（`↓`），排序偏好自动持久化至 `config.json`。

### FR-07：内置窗口居中缩放与恢复
1. 提供两个内置窗口动作（默认热键可自定义与开关）：
   - `WindowTwoThirds`（默认 `Win + F9`）：垂直撑满当前显示器工作区、水平居中、宽度设为工作区宽度的 2/3；
   - `WindowThreeQuarters`（默认 `Win + F10`）：垂直撑满当前显示器工作区、水平居中、宽度设为工作区宽度的 3/4。
2. 跳过桌面/任务栏/Shell 系统窗口以及不可调整大小的固定窗口（无 `WS_THICKFRAME` 样式）。
3. 自动通过 `DWMWA_EXTENDED_FRAME_BOUNDS` 计算并补偿 Windows 10/11 不可见窗口阴影边框（单边钳制在 `0–32 px`），支持多显示器与 Per-Monitor V2 DPI。
4. 记录每个窗口调整前的原始矩形与 `WINDOWPLACEMENT`（含是否最大化）：
   - 窗口仍处于吸附位置（允许 16 px 容差）且再次按下**同一**比例热键时，恢复其原始尺寸、位置与最大化状态；
   - 在 2/3 与 3/4 之间直接切换时保留最初的原始状态，以便后续仍可恢复到调整前状态；
   - 自动清理已关闭窗口的历史状态记录。

### FR-08：Core Audio 精确音量控制与无焦点 OSD
1. 提供两个内置音量动作（默认热键可自定义与开关）：
   - `VolumeDown`（默认 `Win + F11`）：通过 Core Audio `IAudioEndpointVolume` 将默认多媒体渲染设备主音量精确降低 4%（下限 0%）；
   - `VolumeUp`（默认 `Win + F12`）：精确提高 4%（上限 100%），若当前处于静音状态则自动取消静音。
2. 当底部开关「音量浮层提示」开启时，在当前前台窗口所在显示器工作区底部居中（距底部 28 DIP）显示半透明圆角 OSD 浮层，包含静音/低音量/高音量扬声器图标、进度条与百分比/静音文案：
   - 浮层具备 `WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE` 属性，绝不抢夺焦点、绝不拦截鼠标点击；
   - 连续按键时刷新内容并重置 1100 ms 自动隐藏计时器。

### FR-09：主题、多语言与纯键盘交互体验
1. **中英文双语**：简体中文系统（`zh-CN / zh-SG / zh-Hans`）显示「热键宝」全中文界面（标题旁展示 `KeyVoke` 徽章），其余语言系统显示 `KeyVoke` 全英文界面。
2. **深浅色主题自适应**：读取 `HKCU\...\Themes\Personalize\AppsUseLightTheme`，监听 `WM_SETTINGCHANGE("ImmersiveColorSet")` 实时切换浅色/深色配色、Win11 标题栏深色模式、窗口圆角、托盘右键菜单主题及应用图标反色。
3. **纯键盘流程**：
   - 主窗口：`Esc` 隐藏到托盘，`Ctrl+N` 打开添加快捷键弹窗；关闭按钮默认隐藏至托盘（仅退出指令真正销毁进程）；
   - 添加快捷键弹窗：搜索框内 `↑/↓` 选应用、`Enter` 跳至热键录制框、`Esc` 清空或关闭；录制框内 `Enter` 直接保存、`Esc` 清空或关闭、`Backspace` 清空、`Tab` 失焦、`Shift+Tab` 返回搜索/文件路径框；支持中文输入法（IME）。

### FR-10：系统托盘、配置持久化、YAML 导入导出与自启动
1. **系统托盘**：常驻自定义抗锯齿闪电图标（运行中为蓝色渐变，暂停时为灰蓝色），左键单击切换主窗口显示/隐藏，右键弹出菜单（`打开设置`、`暂停全局快捷键`、`开机自启动`、`退出`），并监听 `TaskbarCreated` 在资源管理器重启后自动恢复托盘图标。
2. **便携 / MSIX 双模式存储与自启动**：
   - 便携版：配置保存于程序同目录 `config.json`；开机自启动读写 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` 键 `KeyVoke`（自动清理旧键 `GlobalHotkey`，启动时若程序位置移动则自动同步注册表路径）；
   - MSIX 打包版：通过 `GetCurrentPackageFullName` 自动识别，配置保存于 `%LocalAppData%\KeyVoke\config.json`；开机自启动通过原生 WinRT `Windows.ApplicationModel.StartupTask`（TaskId：`KeyVokeStartup`）管理。
3. **原子保存与损坏保护**：`config.json` 写入 `.tmp` 后原子替换目标文件；若加载损坏 JSON，自动备份为 `config.json.bak` 并回退默认配置。
4. **跨机便携 YAML 导入导出**：
   - 导出仅包含全局选项、内置动作与应用显示名/类型/开关/快捷键（仅 `File` 类型导出 `target`），不绑定本机安装路径；
   - 导入支持 ≤ 2 MiB 的 `.yaml/.yml` 文件，自动扫描本机应用并按精确名 / 去 `PWA` 后缀名关联（优先匹配 PWA 类型），未匹配且本机原配置有同名项时自动复用，导入完成后弹窗汇报更新数、匹配数、本地文件路径列表及未匹配跳过列表。

---

## 3. 非功能性需求

| 编号 | 类别 | 具体要求 |
| --- | --- | --- |
| NFR-01 | 启动与响应性能 | 托盘模式冷启动就绪 < 50 ms；打开设置就绪 < 100 ms；1,000 条应用实时检索 < 1 ms；未变化刷新零分配 |
| NFR-02 | 资源占用 | 托盘常驻私有内存 < 5 MiB、线程数 ≤ 6；隐藏设置窗口或 OSD 时立即释放像素后备画布 |
| NFR-03 | 部署与体积 | 单文件 `KeyVoke.exe`（< 300 KiB），零第三方 DLL、零托管运行时依赖，下载即用 |
| NFR-04 | 视觉与 DPI 适配 | 完整支持 Per-Monitor V2 DPI（100%–200%+），抗锯齿圆角、ClearType 字体、悬停提示与平滑滚动 |
| NFR-05 | 隐私与安全性 | 100% 离线、零网络库导入、零键击日志；启用 System32 DLL 锁定、ASLR/DEP/CFG/CET/栈金丝雀；严格校验所有配置路径、AUMID、JSON 深度与图像尺寸 |
| NFR-06 | 兼容性 | 兼容 Windows 10 1809+ 与 Windows 11 x64；兼容原 `config.json` 与 `配置/keyvoke-config.yaml` 格式 |

---

## 4. 外部接口规范

### 4.1 `config.json` 顶层字段
`ShowVolumeOsd`（bool）、`StartMinimizedToTray`（bool）、`CustomSortBy`（`"" | "Name" | "Hotkey"`）、`CustomSortDescending`（bool）、`BuiltInActions`（数组：`ActionId`、`Enabled`、`Hotkey{Modifiers, VirtualKey}`）、`CustomHotkeys`（数组：`Id`、`Name`、`Kind`、`Target`、`Arguments`、`WorkingDirectory`、`AppUserModelId`、`ExecutablePath`、`IconPath`、`IconIndex`、`Enabled`、`Hotkey`）。

### 4.2 `keyvoke-config.yaml` 顶层字段
`show_volume_osd`、`start_minimized_to_tray`、`start_with_windows`、`built_in_actions`（`action_id`、`title`、`enabled`、`hotkey`）、`custom_hotkeys`（`name`、`kind`、`enabled`、`hotkey`、可选 `target`）。
