# 热键宝（KeyVoke）详细设计说明书（LLD）

| 项目属性 | 说明 |
| --- | --- |
| 产品名称 | 热键宝（KeyVoke） |
| 代码基准 | `src/` 全量 C++20 源码（版本 `1.1.0.20261228`） |
| 文档日期 | 2026-12-28 |

---

## 1. 核心数据结构设计

### 1.1 配置与绑定模型（`src/models.h`）

```cpp
struct HotkeyBinding {
    static constexpr uint32_t kModAlt     = 0x0001;
    static constexpr uint32_t kModControl = 0x0002;
    static constexpr uint32_t kModShift   = 0x0004;
    static constexpr uint32_t kModWin     = 0x0008;
    uint32_t modifiers = 0;
    uint32_t virtualKey = 0;
};

struct CustomHotkeyEntry {
    std::wstring id;               // 32位小写十六进制ID（本地xorshift128+生成）
    std::wstring name;             // 显示名称
    std::wstring kind;             // StartMenu | EdgePwa | ChromePwa | Uwp | File
    std::wstring target;           // .lnk路径 / shell:AppsFolder\<AUMID> / 本地文件路径
    std::wstring arguments;        // 可执行文件参数（.lnk自带参数时不重复传参）
    std::wstring workingDirectory; // 工作目录
    std::wstring appUserModelId;   // AUMID（PWA唯一匹配依据）
    std::wstring executablePath;   // 桌面应用真实exe路径
    std::wstring iconPath;         // 图标源路径
    int          iconIndex = 0;    // 图标资源索引
    bool         enabled = true;
    HotkeyBinding hotkey;
};

struct DiscoverableApp {
    std::wstring name, kind, target, arguments, workingDirectory;
    std::wstring appUserModelId, executablePath, iconPath;
    int iconIndex = 0;
    std::vector<uint64_t> searchTokens; // 每Token 1个uint64位掩码：bit 0..25='A'..'Z', bit 26..35='0'..'9'
    std::wstring cachedSubtitle;
};
```

### 1.2 主题配色与图形对象（`src/theme.h`、`src/app_discovery.h`）
- `Color`：4 字节 BGRA 紧凑结构（`b, g, r, a`），提供 `FromHex`、`FromArgb`、`ToColorRef`、`WithAlpha`。
- `ThemePalette`：包含 31 个语义色槽（窗口背景、卡片表面、边框、三级文字、主强调色、成功/警告/危险状态色、开关轨道/滑块、按键胶囊、OSD 半透明背景、分数徽章专用色），分别在 `kLightPalette` 与 `kDarkPalette` 中静态 `constexpr` 定义。
- `IconBitmap`：`width`、`height` 与 top-down 预乘 32-bit BGRA 像素数组 `std::vector<uint8_t> bgra`。

---

## 2. 核心模块详细设计

### 2.1 快捷键 5 级排序算法（`src/models.cpp`）
`HotkeyBinding::CompareForSort(a, b)` 实现确定性全序比较：
1. **有效性**：有效快捷键排在未设置前。
2. **修饰键数量**：`CountModifiers(modifiers)` 升序（两键组合优先于三键、四键）。
3. **修饰键优先级字典序**：`GetModifierOrderRank(modifiers)` 按 `Ctrl=1, Alt=2, Shift=3, Win=4` 依次左移 3 bit 拼装为 12 位整数；修饰键个数相同时，整数大小严格等价于修饰键优先级序列的字典序。
4. **主键类别**：
   - `1`：字母 `0x41..0x5A`
   - `2`：数字 `0x30..0x39` 与小键盘 `0x60..0x69`
   - `3`：标点与小键盘运算符 `0xBA..0xC0`、`0xDB..0xDF`、`0xE2`、`0x6A/6B/6D/6E/6F`
   - `4`：方向键 `0x25..0x28`
   - `5`：功能键 `0x70..0x87`（F1–F24）
   - `6`：其他功能键
5. **类内自然顺序**：数字类将主键盘 `0..9` 映射为 `0..9`，小键盘映射为 `100..109`；其余按 `vk` 及展示名比较。

### 2.2 5-bit 压缩拼音查表与位掩码检索（`src/pinyin_table.h`、`src/pinyin_matcher.cpp`）
1. **O(1) 紧凑静态查表**：
   - 将 Windows `zh-CN` NLS 拼音排序边界预计算为覆盖 `U+4E00..U+9FFF`（共 20,992 个码点）的 5-bit 打包数组 `kPinyinInitialPacked[13121]`（仅占 12.8 KiB `.rdata`）；值 `0` 表示无、`1..26` 对应 `'A'..'Z'`。
   - 查询函数 `LookupPackedPinyinInitial(offset)` 通过 `bitPos = offset * 5` 跨两字节移位掩码 O(1) 提取，无锁、零系统调用。
   - 叠加静态多音字表 `kPolyphonic`（覆盖 130+ 常见异声母多音字，如 `长 -> C|Z`、`单 -> D|S|C`、`龟 -> G|J|Q`），最终输出单个 `uint64_t` 位掩码。
2. **分词与 6 级匹配评分（`PinyinMatcher::MatchScore`）**：
   - 分词规则：每个汉字产出一个位掩码；英文词首字母及驼峰大写字母各产出一个位掩码；数字单独产出。
   - 评分层级（0 表示不匹配）：
     - `1000`：全名忽略大小写精确匹配；
     - `920`：全名前缀匹配；
     - `900` / `860`：从 Token 0 开始的连续首字母位掩码匹配（全长 900，前缀 860）；
     - `780 - min(subIdx * 3, 60)`：名称直接子串匹配；
     - `700 - min(idx * 5, 50)`：非起始位置的连续首字母匹配；
     - `max(520 - gaps * 10, 420)`：跳字子序列首字母匹配；
     - `380`：副标题 / 可执行文件名子串回退匹配。
3. **前缀缓存剪枝（`AppSearchModel` in `src/edit_dialog.cpp`）**：
   - 维护最近 8 条查询结果缓存（FIFO 淘汰）；新查询若以某缓存键为前缀，则仅在该缓存子集上二次过滤，实现连续输入/退格的亚毫秒级响应。

### 2.3 全局热键管理器（`src/hotkey_manager.cpp`）
1. 创建 `HWND_MESSAGE` 隐藏消息窗（类名 `KeyVoke_MessageSink`）接收 `WM_HOTKEY` 与自定义 `WM_APP_HOOK_HOTKEY`。
2. `ApplyConfig` 遍历启用的内置与自定义条目：
   - 先调用 `RegisterHotKey(hwnd_, id, mods, vk)`；
   - 失败且 `vk < 256` 时写入固定 256 槽数组 `hookBuckets_[vk]` 并记录当前 `generation_`；
   - 仅当 `hasHookBindings_ == true` 时才调用 `SetWindowsHookExW(WH_KEYBOARD_LL, ...)`。
3. `LowLevelKeyboardProc` 极速路径：
   - 忽略 `LLKHF_INJECTED` 注入键；
   - 直接按 `hookBuckets_[kb->vkCode]` O(1) 检查，非目标键零额外调用直接 `CallNextHookEx`；
   - 命中按下事件且 `modifiers == GetLiveModifiers()` 时：若含 `kModWin`，调用 `keybd_event(0xE8, 0, KEYEVENTF_KEYUP, 0)` 防止抬起 Win 键呼出开始菜单；若满足触发条件（允许连发或首次按下），`PostMessageW(hwnd_, WM_APP_HOOK_HOTKEY, generation, actionIndex)` 异步派发并返回 `1` 拦截；
   - 主线程收到 `WM_APP_HOOK_HOTKEY` 时校验 `!isPaused_ && gen == generation_`，确保配置变更或暂停后的在途消息不会误触发。

### 2.4 应用发现与图标提取（`src/app_discovery.cpp`、`src/icon_loader.cpp`）
1. **双线程并行扫描（`DiscoverAll`）**：
   - 后台 STA 线程执行 `ScanAppsFolderUwp`：通过 `SHGetKnownFolderItem(FOLDERID_AppsFolder)` → `IShellItem::BindToHandler(BHID_EnumItems)` → `IEnumShellItems::Next(32, ...)` 批量枚举，跳过含 `\` 或 `:` 的传统路径项，仅保留 PWA 或含 `!` 的现代应用；
   - 主线程同步执行 `ScanStartMenuFolder`（用户+公共 Programs，最大递归深度 16，跳过重解析点目录，每 `.lnk` 独立创建 `IShellLinkW` 防止 `IPropertyStore` 残留旧 AUMID）与 `ScanChromiumWebApps`（扫描 Edge/Chrome 各 Profile `Web Applications\_crx_*`）；
   - 主线程等待后台线程后按 `existingPwaByName` 与 `dedupeKeys` 合并去重，生成搜索 Token 并按本地化名称排序。
2. **PWA AUMID 识别规则（`TargetKinds::IsPwaAumid`）**：
   - 包含 `_crx_`（Edge/Chrome 代理型 PWA）；或
   - 符合 `<host>-<8位十六进制哈希>_<publisherId>!App`（Edge AppX 打包型 PWA）。
3. **图标提取与单色自适应**：
   - AppX/MSIX 应用先查 `HKCU\...\AppModel\Repository\Packages` 获取 `PackageRootFolder`（经 `ReadRegStringValue` 安全读取），解析 `AppxManifest.xml` 中 `Square44x44Logo`/`Square150x150Logo`，通过 `ResolveBestThemeLogoFile`（含 `..` 拦截与 `GetFullPathNameW` 根路径前缀校验）按当前深浅色优选 `_altform-unplated` / `_altform-lightunplated` PNG；
   - 回退至 `IShellItemImageFactory::GetImage(48×48)`，统计非透明像素中近似纯白（RGB>215）或纯黑（RGB<40）占比 ≥ 92% 时自动按浅色/深色重着色为 `#1E293B` / `#F1F5F9`；
   - WIC 与 HBITMAP 解码均强制限制宽高 `≤ 2048 px` 并采用区域面积加权盒式滤波高质量下采样至目标像素尺寸。

### 2.5 应用启动与窗口切换（`src/app_launcher.cpp`）
- 窗口枚举过滤：`IsWindowVisible`、非 `WS_EX_TOOLWINDOW`、标题非空、非 `DWMWA_CLOAKED`、非壳层类名。
- 匹配严格分层：
  1. `SHGetPropertyStoreForWindow` 读取 `PKEY_AppUserModel_ID` 匹配 `appUserModelId` 或 Chromium `appId`；**命中即提前终止枚举**。
  2. 若条目为 `EdgePwa` / `ChromePwa`，**直接跳过后续规则**，保证仅按 AUMID 匹配。
  3. 非 PWA 桌面应用按 `QueryFullProcessImageNameW` 完整路径或文件名匹配。
  4. UWP 与本地文件回退标题匹配。
- 新启动安全边界：`shell:AppsFolder\` 经 `IsSafeShellAppsTarget` 白名单校验后以 `%SystemRoot%\explorer.exe` 绝对路径启动；本地文件经 `IsSafeLocalFilePath` 校验后再调用 `ShellExecuteW`。

### 2.6 窗口居中与恢复状态机（`src/window_manager.cpp`）

```mermaid
stateDiagram-v2
    [*] --> Original: 前台可调大小窗口
    Original --> Snapped_2_3: 按 Win+F9 (记录OriginalRect & WINDOWPLACEMENT)
    Original --> Snapped_3_4: 按 Win+F10 (记录OriginalRect & WINDOWPLACEMENT)
    Snapped_2_3 --> Original: 仍在16px容差内再按 Win+F9 (恢复原始状态)
    Snapped_3_4 --> Original: 仍在16px容差内再按 Win+F10 (恢复原始状态)
    Snapped_2_3 --> Snapped_3_4: 仍在容差内按 Win+F10 (保留Original状态)
    Snapped_3_4 --> Snapped_2_3: 仍在容差内按 Win+F9 (保留Original状态)
    Snapped_2_3 --> Original: 用户手动拖动/最大化离开容差
    Snapped_3_4 --> Original: 用户手动拖动/最大化离开容差
```

- DWM 边框补偿：`borderLeft = clamp(frame.left - win.left, 0, 32)`（四边同理），目标 `SetWindowPos` 坐标向四边外扩对应不可见边框像素，使肉眼可见窗口边缘严格对齐工作区。

### 2.7 2D 抗锯齿画布与交互窗口（`src/canvas.cpp`、`src/main_window.cpp`、`src/edit_dialog.cpp`、`src/volume_osd.cpp`）
- **SDF 抗锯齿原语**：`FillRoundedRect`、`StrokeRoundedRect`、`FillCircle`、`DrawLineAA` 使用欧氏有向距离函数计算 `cov = clamp(0.5 - dist, 0, 1)` 并执行预乘 Porter-Duff SrcOver 混合；对圆角矩形中间非圆角扫描线走 32-bit 整行填充快路径。
- **透明通道文字（`DrawTextLayered`）**：用于 `UpdateLayeredWindow` 音量浮层——先在临时黑底 DIB 上渲染白字取得灰度覆盖率掩码，再按目标前景色与 Alpha 混合写入透明画布，避免 GDI `DrawTextW` 清零 Alpha 通道导致的文字透明发虚问题。
- **主界面脏标记与缓存**：`MainWindow::RefreshView()` 在 `!rowsDirty_ && !hadRegistrationErrors_ && !hasErrors` 时直接 O(1) 返回；`pillWidthCache_` 按 DPI 缓存快捷键胶囊宽度，`ComputeStaticChrome()` 仅在窗口尺寸/DPI/暂停或导入状态变更时重算。
- **异步生命周期桥接**：`EditHotkeyDialog::ScanBridge` 与 `MainWindow::ImportBridge` 采用 `volatile LONG refCount` + `SRWLOCK`，窗口销毁前先置 `closed = true; hwnd = nullptr` 并释放持有计数；工作线程仅通过 `PostMessageW(..., 0, 0)` 通知拉取，彻底消除裸指针泄漏与跨生命周期悬垂风险。

### 2.8 配置持久化与安全边界（`src/config.cpp`、`src/autostart.cpp`、`src/common.h`）
- **JSON 解析**：手写 RFC-8259 递归下降解析器，限制文件 ≤ 4 MiB、最大嵌套深度 32 层、UTF-16 代理对解码、无符号溢出保护；保存时拒绝覆盖重解析点（`FILE_FLAG_OPEN_REPARSE_POINT`），经 `.tmp` + `ReplaceFileW` 原子替换。
- **YAML 解析**：`std::wstring_view` 零拷贝行解析，单文件上限 2 MiB，构建一次性 `AppNameIndex`（O(N) 精确 + 去 `PWA` 后缀双哈希表）；本地文件类型强制过 `IsSafeLocalFilePath`（拦截 UNC、URI、`..` 穿越、ADS 多冒号及非法字符）并在导入摘要中明示路径。
- **开机自启动**：便携版使用 `ReadRegStringValue`（底层 `RegGetValueW` 强制 `\0` 终止）读写 `HKCU\...\Run`；MSIX 版通过 `LoadSystemLibrary(L"combase.dll")` 动态解析 `WindowsCreateString` / `RoGetActivationFactory`，以纯 COM vtable ABI 调用 `Windows.ApplicationModel.StartupTask`，无 C++/WinRT 运行时开销。

### 2.9 极简无异常 C++ 运行时（`src/minimal_rt.cpp`、`src/guids.h`）
- 配合 `-nostdlib++ -fno-exceptions -fno-rtti`，提供最小化 `operator new/delete`、`__cxa_pure_virtual`、基于 `SRWLOCK` 的线程安全 `__cxa_guard_acquire/release/abort`、`__libcpp_verbose_abort`、`__hash_memory`（FNV-1a+雪崩混淆）、`__next_prime` 及 `basic_string<char/wchar_t>` 无异常显式实例化。
- `src/guids.h` 集中定义全部 20 个 COM `GUID` / `PROPERTYKEY`，替代 205 KiB 的 `libuuid.a`。
