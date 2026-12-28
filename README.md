# 热键宝 (KeyVoke)

一个轻量、优雅、零外部依赖的 Windows 全局快捷键与效率工具（纯原生 C++20 单文件 `.exe`，约 256 KB，托盘常驻私有内存约 1.6 MiB），基于原生 Win32 / COM / WIC / Core Audio API 与自研抗锯齿 2D 画布构建。

## 界面预览

<table>
  <tr>
    <th width="51%" align="center">主界面</th>
    <th width="49%" align="center">添加应用快捷键</th>
  </tr>
  <tr>
    <td align="center" valign="top">
      <img src="docs/screenshots/main-window-zh.png" alt="主界面" width="100%" />
    </td>
    <td align="center" valign="top">
      <img src="docs/screenshots/add-hotkey-zh.png" alt="添加应用快捷键" width="100%" />
    </td>
  </tr>
</table>

## 主要功能

### 1. 全局快捷键启动 / 切换应用与文件
- **广泛的目标支持**：自动扫描开始菜单程序、Edge / Chrome PWA（含 AppX/MSIX 打包与多 Profile Web Apps）、`shell:AppsFolder` 系统应用，以及任意本地文件。
- **智能切换已有窗口**：按下快捷键时，若目标应用已打开则直接前置还原，未运行时再启动；其中 Edge / Chrome PWA **严格按 `AppUserModelID`（AUMID）匹配**，不会误切到普通浏览器窗口；普通桌面应用与文件按进程路径 / 窗口标题智能匹配。
- **列表排序**：应用与文件快捷键支持按 **应用名称** 或 **快捷键** 正/倒序排序并自动记忆排序状态（快捷键正序规则：两键 > 三键，`Ctrl` > `Alt` > `Shift` > `Win`，字母 > 数字 > 标点 > 方向键 > `F1–F24` > 其他功能键）。
- **拼音首字母 & 多音字检索**：选择应用时支持实时模糊搜索，自动将汉字转为拼音首字母并兼容常见多音字（如输入 `TDX` 同时匹配「通达信」与 `Tell Dax Xany`，输入 `CJ` / `ZJ` 均可匹配「长江」）。
- **纯键盘添加流程**：添加快捷键弹窗支持键盘方向键选应用、回车跳至录制框、`Tab` 跳保存、`Shift+Tab` 返回搜索框、回车直接添加。

### 2. 内置窗口调整与音量控制（均可自定义热键）
| 默认快捷键 | 功能 | 说明 |
| --- | --- | --- |
| `Win + F9` | 窗口居中 · 2/3 宽 | 垂直撑满当前显示器工作区、水平居中、宽度设为 2/3<br>**再次按下恢复原大小与位置** |
| `Win + F10` | 窗口居中 · 3/4 宽 | 垂直撑满当前显示器工作区、水平居中、宽度设为 3/4<br>**再次按下恢复原大小与位置** |
| `Win + F11` | 减小音量 4% | 通过 Core Audio 精确降低系统主音量 4% |
| `Win + F12` | 增大音量 4% | 通过 Core Audio 精确提高系统主音量 4% <br>（静音时自动取消静音） |

- 自动补偿 Windows 10/11 不可见 DWM 窗口阴影边框，支持多显示器与 Per-Monitor V2 DPI 缩放。
- 优先使用 `RegisterHotKey`，若个别热键（如 `Win+F11`）被系统或其他软件占用，自动回退至轻量 `WH_KEYBOARD_LL` 钩子确保可用。
- 内置无焦点穿透的极简底部音量浮层提示（可在底部开关控制）。

### 3. 界面、多语言、托盘与配置
- **自动跟随系统语言**：简体中文系统显示 **热键宝** 中文界面，其他语言系统自动切换为 **KeyVoke** 英文界面（也可通过 `--lang=zh` / `--lang=en` 启动参数手动指定）。
- **自动跟随系统深浅色主题**：实时响应 Windows 浅色/深色模式，支持 Win11 圆角与深色标题栏。
- **系统托盘常驻**：默认启动打开主界面，可在底部开启「启动直接到托盘」与「开机自启动」（便携版使用注册表 `Run`，Microsoft Store MSIX 版自动切换为 `StartupTask`）；关闭主窗口自动隐藏到托盘并立即释放画布后备内存，单实例防多开。
- **绿色便携配置 & YAML 导入/导出**：便携版配置保存在同目录 `config.json`（MSIX 打包版自动保存在 `%LocalAppData%\KeyVoke\config.json`）；支持一键导出精简跨机便携的 `.yaml` 配置（应用项仅导出显示名、类型、状态与快捷键，不绑定本机路径），并支持在另一台电脑一键导入 YAML、自动按名称扫描并重新关联本机应用与 PWA。

### 4. 极致轻量与安全加固
- **原生高性能低占用**：零第三方 DLL 与托管运行时依赖（仅依赖 Windows 系统核心 DLL 与内置 UCRT），托盘模式冷启动就绪约 18 ms、常驻私有内存约 1.6 MiB；内置 5-bit 压缩的 `U+4E00–U+9FFF` O(1) 拼音首字母查表与按需异步图标加载。
- **离线隐私与安全缓解**：100% 离线运行、零网络模块、不记录任何键盘输入；启用 `ASLR`（高熵 64 位）、`DEP`、`CFG`（控制流防护）、`Intel CET` 影子栈与栈金丝雀；启动即锁定 `System32` DLL 搜索路径防劫持，对所有启动目标、YAML 导入路径与 `AppxManifest` 资源路径执行严格安全校验。

## 默认快捷键配置

仓库内置了跨机便携的默认配置文件：[配置/keyvoke-config.yaml](配置/keyvoke-config.yaml)。在新电脑运行程序后，点击主界面底部的 **「导入 YAML」** 选择该文件，即可一键恢复全部快捷键并自动匹配本机对应的应用与 PWA。

### 预设自定义应用快捷键
| 快捷键 | 应用 | 类型 |
| --- | --- | --- |
| `Ctrl + Alt + F1` | ChatGPT PWA | PWA |
| `Ctrl + Alt + F2` | DeepSeek | PWA |
| `Ctrl + Alt + F3` | Claude PWA | PWA |
| `Ctrl + Alt + F4` | 豆包 | PWA |
| `Ctrl + Alt + F5` | Gemini PWA | PWA |

### 预设常规选项
- `show_volume_osd: true`：启用音量调节底部浮层提示
- `start_minimized_to_tray: true`：启动后直接最小化到系统托盘
- `start_with_windows: true`：启用开机自启动

## 下载与编译

### 直接下载
请前往 [GitHub Releases](https://github.com/damaike/KeyVoke/releases/latest) 下载最新版本的单文件程序 `KeyVoke.exe`，下载后直接运行即可。

如需一键导入预设快捷键，可同时下载 Release 附件中的 `keyvoke-config.yaml`（或使用仓库中的 [配置/keyvoke-config.yaml](配置/keyvoke-config.yaml)），在主界面底部点击 **「导入 YAML」** 选择该文件。

### 自行编译
安装 LLVM-MinGW（UCRT）：

```powershell
winget install MartinStorsjo.LLVM-MinGW.UCRT
```

然后直接运行构建脚本即可编译纯原生 C++ 单文件 `KeyVoke.exe`：

```powershell
.\build.ps1
```

编译产物位于 `bin\Release\KeyVoke.exe`（并同步复制一份至本地 `release\KeyVoke.exe`，不纳入 Git 版本控制），为 Windows x64 原生单文件程序，直接双击运行即可。

### 可选启动参数
- `--show`：强制打开主设置界面
- `--tray`：本次启动直接最小化驻留系统托盘
- `--lang=zh` / `--lang=en`：强制使用中文（热键宝）或英文（KeyVoke）界面

### Microsoft Store MSIX 打包
如需在本地打包，请安装 Windows 10 或 11 SDK，然后运行 [build-msix.ps1](build-msix.ps1)。脚本使用 [应用清单](msix/AppxManifest.xml) 和多语言资源生成未签名的 MSIX 包。另见[隐私政策](PRIVACY.md)。
