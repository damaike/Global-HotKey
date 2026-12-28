#include "app_launcher.h"
#include "app_discovery.h"
#include "common.h"
#include "guids.h"

#include <propsys.h>
#include <shellapi.h>
#include <shobjidl.h>

namespace keyvoke {

namespace {

std::wstring GetWindowClass(HWND hWnd) {
    wchar_t buf[256] = {};
    int len = GetClassNameW(hWnd, buf, static_cast<int>(std::size(buf)));
    return (len > 0) ? std::wstring(buf, static_cast<size_t>(len)) : std::wstring();
}

std::wstring GetWindowTitleStr(HWND hWnd) {
    int len = GetWindowTextLengthW(hWnd);
    if (len <= 0) return {};
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    int copied = GetWindowTextW(hWnd, buf.data(), static_cast<int>(buf.size()));
    buf.resize(copied > 0 ? static_cast<size_t>(copied) : 0);
    return buf;
}

bool IsWindowCloaked(HWND hWnd) {
    int cloaked = 0;
    if (SUCCEEDED(LazyDwmGetWindowAttribute(hWnd, 14 /*DWMWA_CLOAKED*/, &cloaked, sizeof(cloaked)))) {
        return cloaked != 0;
    }
    return false;
}

std::wstring GetProcessImagePath(DWORD pid) {
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return {};
    wchar_t buf[1024];
    DWORD size = static_cast<DWORD>(std::size(buf));
    std::wstring out;
    if (QueryFullProcessImageNameW(hProc, 0, buf, &size)) {
        out.assign(buf, size);
    }
    CloseHandle(hProc);
    return out;
}

std::wstring GetWindowProcessPath(HWND hWnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hWnd, &pid);
    return pid ? GetProcessImagePath(pid) : std::wstring();
}

std::wstring GetWindowAppUserModelId(HWND hWnd) {
    ComPtr<IPropertyStore> store;
    if (FAILED(SHGetPropertyStoreForWindow(hWnd, guids::kIID_IPropertyStore, store.PutVoid())) || !store) {
        return {};
    }
    PROPVARIANT pv;
    PropVariantInit(&pv);
    std::wstring out;
    if (SUCCEEDED(store->GetValue(guids::kPKEY_AppUserModel_ID, &pv))) {
        if (pv.vt == VT_LPWSTR && pv.pwszVal) {
            out = pv.pwszVal;
        }
        PropVariantClear(&pv);
    }
    return out;
}

bool IsCandidateAppWindow(HWND hWnd, std::wstring& title) {
    title.clear();
    if (!IsWindowVisible(hWnd)) return false;

    LONG_PTR exStyle = GetWindowLongPtrW(hWnd, GWL_EXSTYLE);
    if (exStyle & WS_EX_TOOLWINDOW) return false;

    title = GetWindowTitleStr(hWnd);
    if (TrimWideView(title).empty()) return false;
    if (IsWindowCloaked(hWnd)) return false;

    std::wstring cls = GetWindowClass(hWnd);
    if (EqualsIgnoreCase(cls, L"Progman") ||
        EqualsIgnoreCase(cls, L"WorkerW") ||
        EqualsIgnoreCase(cls, L"Shell_TrayWnd")) {
        return false;
    }
    return true;
}

struct FindContext {
    std::wstring expectedAumid;
    std::wstring expectedExe;
    std::wstring expectedAppId;
    std::wstring expectedName;
    std::wstring expectedFileName;
    std::wstring fileNameWithExt;
    std::wstring fileNameNoExt;
    bool isPwa = false;
    bool isFile = false;
    bool isUwp = false;
    bool checkAumid = false;
    bool checkExe = false;
    bool checkTitle = false;

    HWND aumidMatch = nullptr;
    HWND exeMatch = nullptr;
    HWND titleMatch = nullptr;
};

BOOL CALLBACK EnumFindWindowProc(HWND hWnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<FindContext*>(lParam);
    std::wstring title;
    if (!IsCandidateAppWindow(hWnd, title)) return TRUE;

    // 1. Check AUMID / Chromium AppId (highest accuracy; sole matching rule for PWAs)
    if (ctx->checkAumid) {
        std::wstring winAumid = GetWindowAppUserModelId(hWnd);
        if (!winAumid.empty()) {
            if (!ctx->expectedAumid.empty() && EqualsIgnoreCase(winAumid, ctx->expectedAumid)) {
                ctx->aumidMatch = hWnd;
                return FALSE;
            }
            if (!ctx->expectedAppId.empty() && FindIgnoreCase(winAumid, ctx->expectedAppId) >= 0) {
                ctx->aumidMatch = hWnd;
                return FALSE;
            }
        }
    }

    // PWAs match strictly by AUMID / Chromium AppId only
    if (ctx->isPwa || ctx->exeMatch != nullptr) return TRUE;

    // 2. Desktop application executable path match
    std::wstring procFileName;
    if (ctx->checkExe) {
        std::wstring procPath = GetWindowProcessPath(hWnd);
        procFileName = GetFileName(procPath);
        if (EqualsIgnoreCase(procPath, ctx->expectedExe) ||
            (!ctx->expectedFileName.empty() && EqualsIgnoreCase(procFileName, ctx->expectedFileName))) {
            ctx->exeMatch = hWnd;
            return ctx->checkAumid ? TRUE : FALSE;
        }
    }

    // 3. Fallback title match for UWP apps or open files
    if (ctx->checkTitle && !ctx->titleMatch) {
        if (!ctx->isFile) {
            if (!ctx->expectedName.empty()) {
                if (EqualsIgnoreCase(title, ctx->expectedName)) {
                    ctx->titleMatch = hWnd;
                } else if (FindIgnoreCase(title, ctx->expectedName) >= 0) {
                    std::wstring pfn = ctx->checkExe ? procFileName : GetFileName(GetWindowProcessPath(hWnd));
                    if (EqualsIgnoreCase(pfn, L"ApplicationFrameHost.exe")) {
                        ctx->titleMatch = hWnd;
                    }
                }
            }
        } else {
            if ((!ctx->fileNameWithExt.empty() && FindIgnoreCase(title, ctx->fileNameWithExt) >= 0) ||
                (ctx->fileNameNoExt.size() >= 2 && FindIgnoreCase(title, ctx->fileNameNoExt) >= 0)) {
                ctx->titleMatch = hWnd;
            }
        }
    }

    return (!ctx->titleMatch || ctx->checkAumid || ctx->checkExe) ? TRUE : FALSE;
}

HWND FindExistingWindow(const CustomHotkeyEntry& entry) {
    FindContext ctx;
    ctx.expectedAumid = entry.appUserModelId;
    ctx.expectedExe = entry.executablePath;
    ctx.expectedAppId = AppDiscoveryService::ExtractChromiumAppId(entry.arguments);
    ctx.expectedName = entry.name;
    ctx.isPwa = (entry.kind == TargetKinds::EdgePwa || entry.kind == TargetKinds::ChromePwa);
    ctx.isFile = (entry.kind == TargetKinds::File);
    ctx.isUwp = (entry.kind == TargetKinds::Uwp);
    ctx.checkAumid = !ctx.expectedAumid.empty() || !ctx.expectedAppId.empty();
    ctx.checkExe = !ctx.isPwa && !ctx.isFile && !ctx.isUwp && !ctx.expectedExe.empty();
    ctx.checkTitle = !ctx.isPwa && (ctx.isFile || ctx.isUwp || !ctx.expectedAumid.empty());
    if (!ctx.checkAumid && !ctx.checkExe && !ctx.checkTitle) return nullptr;

    if (ctx.checkExe) ctx.expectedFileName = GetFileName(ctx.expectedExe);
    if (ctx.isFile && !entry.target.empty()) {
        ctx.fileNameWithExt = GetFileName(entry.target);
        ctx.fileNameNoExt = GetFileNameWithoutExtension(entry.target);
    }

    EnumWindows(EnumFindWindowProc, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.aumidMatch) return ctx.aumidMatch;
    if (ctx.exeMatch) return ctx.exeMatch;
    return ctx.titleMatch;
}

void ActivateWindow(HWND hWnd) {
    if (GetForegroundWindow() == hWnd && !IsIconic(hWnd)) return;

    if (IsIconic(hWnd)) {
        ShowWindow(hWnd, SW_RESTORE);
    }

    HWND fgWnd = GetForegroundWindow();
    DWORD curThread = GetCurrentThreadId();
    DWORD fgPid = 0;
    DWORD fgThread = fgWnd ? GetWindowThreadProcessId(fgWnd, &fgPid) : 0;
    DWORD targetPid = 0;
    DWORD targetThread = GetWindowThreadProcessId(hWnd, &targetPid);

    bool attachedFg = false;
    bool attachedTarget = false;
    if (fgThread && fgThread != curThread) {
        attachedFg = AttachThreadInput(curThread, fgThread, TRUE) != FALSE;
    }
    if (targetThread && targetThread != curThread && targetThread != fgThread) {
        attachedTarget = AttachThreadInput(curThread, targetThread, TRUE) != FALSE;
    }

    BringWindowToTop(hWnd);
    SetForegroundWindow(hWnd);

    if (attachedTarget) AttachThreadInput(curThread, targetThread, FALSE);
    if (attachedFg) AttachThreadInput(curThread, fgThread, FALSE);
}

bool IsSafeShellAppsTarget(std::wstring_view target) {
    if (TrimWideView(target).empty()) return false;
    if (!StartsWithIgnoreCase(target, L"shell:AppsFolder\\")) return false;
    std::wstring_view aumid = target.substr(17);
    if (aumid.empty() || aumid.size() > 260) return false;
    for (wchar_t c : aumid) {
        if (c <= 0x20 || c == L'"' || c == L'\'' || c == L'&' || c == L'|' ||
            c == L';' || c == L'<' || c == L'>' || c == L'^') {
            return false;
        }
    }
    return true;
}

std::wstring GetSystemExplorerPath() {
    wchar_t winDir[MAX_PATH] = {};
    UINT len = GetWindowsDirectoryW(winDir, static_cast<UINT>(std::size(winDir)));
    if (len > 0 && len < std::size(winDir)) {
        return CombinePath(std::wstring_view(winDir, len), L"explorer.exe");
    }
    return L"explorer.exe";
}

void LaunchNew(const CustomHotkeyEntry& entry) {
    if (!entry.target.empty() && StartsWithIgnoreCase(entry.target, L"shell:AppsFolder\\")) {
        if (!IsSafeShellAppsTarget(entry.target)) return;
        std::wstring explorer = GetSystemExplorerPath();
        ShellExecuteW(nullptr, L"open", explorer.c_str(), entry.target.c_str(), nullptr, SW_SHOWNORMAL);
        return;
    }

    if (entry.kind == TargetKinds::Uwp && !entry.appUserModelId.empty()) {
        std::wstring shellArg = L"shell:AppsFolder\\" + entry.appUserModelId;
        if (!IsSafeShellAppsTarget(shellArg)) return;
        std::wstring explorer = GetSystemExplorerPath();
        ShellExecuteW(nullptr, L"open", explorer.c_str(), shellArg.c_str(), nullptr, SW_SHOWNORMAL);
        return;
    }

    if (!IsSafeLocalFilePath(entry.target)) return;

    const wchar_t* args = nullptr;
    if (!EndsWithIgnoreCase(entry.target, L".lnk") && !entry.arguments.empty()) {
        args = entry.arguments.c_str();
    }

    std::wstring workDir;
    if (!entry.workingDirectory.empty() && IsSafeLocalFilePath(entry.workingDirectory) &&
        DirectoryExists(entry.workingDirectory)) {
        workDir = entry.workingDirectory;
    } else if (FileExists(entry.target)) {
        workDir = GetDirectoryName(entry.target);
    }

    ShellExecuteW(nullptr, L"open", entry.target.c_str(), args,
                  workDir.empty() ? nullptr : workDir.c_str(), SW_SHOWNORMAL);
}

} // namespace

void AppLauncher::LaunchOrActivate(const CustomHotkeyEntry& entry) {
    EnsureComInitialized();
    HWND existing = FindExistingWindow(entry);
    if (existing) {
        ActivateWindow(existing);
        return;
    }
    LaunchNew(entry);
}

} // namespace keyvoke
