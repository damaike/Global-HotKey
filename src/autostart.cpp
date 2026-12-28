#include "autostart.h"
#include "common.h"
#include <inspectable.h>

namespace keyvoke {

namespace {

constexpr const wchar_t* kRunKeyPath = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kValueName = L"KeyVoke";
constexpr const wchar_t* kLegacyValueName = L"GlobalHotkey";
constexpr const wchar_t* kPackagedStartupTaskId = L"KeyVokeStartup";

std::wstring GetRegisteredExePath() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return {};
    }
    std::wstring val;
    bool ok = ReadRegStringValue(hKey, kValueName, val);
    RegCloseKey(hKey);
    if (!ok) return {};

    std::wstring raw = TrimWide(val);
    if (raw.empty()) return {};
    if (raw[0] == L'"') {
        size_t endQuote = raw.find(L'"', 1);
        return (endQuote != std::wstring::npos && endQuote > 1) ? raw.substr(1, endQuote - 1) : raw;
    }
    size_t sp = raw.find(L' ');
    return (sp != std::wstring::npos) ? raw.substr(0, sp) : raw;
}

// ---------------- Native WinRT COM ABI for Windows.ApplicationModel.StartupTask ----------------
// Loaded dynamically from combase.dll only when running inside an MSIX package.

using HSTRING_LOCAL = struct HSTRING__* ;
enum class AsyncStatusLocal : int { Started = 0, Completed = 1, Canceled = 2, Error = 3 };
enum class StartupTaskStateLocal : int {
    Disabled = 0,
    DisabledByUser = 1,
    Enabled = 2,
    DisabledByPolicy = 3,
    EnabledByPolicy = 4
};

struct IAsyncInfoLocal : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Id(UINT32* id) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Status(AsyncStatusLocal* status) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ErrorCode(HRESULT* errorCode) = 0;
    virtual HRESULT STDMETHODCALLTYPE Cancel() = 0;
    virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};

struct IStartupTaskLocal : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE RequestEnableAsync(IInspectable** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE Disable() = 0;
    virtual HRESULT STDMETHODCALLTYPE get_State(StartupTaskStateLocal* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_TaskId(HSTRING_LOCAL* value) = 0;
};

struct IStartupTaskStaticsLocal : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetForCurrentPackageAsync(IInspectable** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetAsync(HSTRING_LOCAL taskId, IInspectable** operation) = 0;
};

template <typename TResult>
struct IAsyncOperationLocal : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE put_Completed(IUnknown* handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(IUnknown** handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults(TResult* results) = 0;
};

// IIDs from Windows SDK windows.applicationmodel.h
static const GUID kIID_IStartupTaskStatics = { 0xEE5B60BD, 0xA148, 0x41A7, { 0xB2, 0x6E, 0xE8, 0xB8, 0x8A, 0x1E, 0x62, 0xF8 } };
static const GUID kIID_IAsyncInfo = { 0x00000036, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };

struct WinRtFuncs {
    using CreateStrFn = HRESULT(WINAPI*)(LPCWSTR, UINT32, HSTRING_LOCAL*);
    using DeleteStrFn = HRESULT(WINAPI*)(HSTRING_LOCAL);
    using GetFactoryFn = HRESULT(WINAPI*)(HSTRING_LOCAL, REFIID, void**);

    CreateStrFn createStr = nullptr;
    DeleteStrFn deleteStr = nullptr;
    GetFactoryFn getFactory = nullptr;

    bool Load() {
        HMODULE mod = LoadSystemLibrary(L"combase.dll");
        if (!mod) return false;
        createStr = reinterpret_cast<CreateStrFn>(GetProcAddress(mod, "WindowsCreateString"));
        deleteStr = reinterpret_cast<DeleteStrFn>(GetProcAddress(mod, "WindowsDeleteString"));
        getFactory = reinterpret_cast<GetFactoryFn>(GetProcAddress(mod, "RoGetActivationFactory"));
        return createStr && deleteStr && getFactory;
    }
};

bool WaitAsyncOp(IInspectable* op) {
    if (!op) return false;
    ComPtr<IAsyncInfoLocal> info;
    if (FAILED(op->QueryInterface(kIID_IAsyncInfo, info.PutVoid())) || !info) return false;
    for (int waited = 0; waited < 3000; waited += 15) {
        AsyncStatusLocal status = AsyncStatusLocal::Error;
        if (FAILED(info->get_Status(&status))) return false;
        if (status != AsyncStatusLocal::Started) {
            return status == AsyncStatusLocal::Completed;
        }
        Sleep(15);
    }
    return false;
}

ComPtr<IStartupTaskLocal> GetPackagedStartupTask() {
    EnsureComInitialized();
    WinRtFuncs rt;
    if (!rt.Load()) return {};

    HSTRING_LOCAL hClass = nullptr;
    const wchar_t* className = L"Windows.ApplicationModel.StartupTask";
    if (FAILED(rt.createStr(className, static_cast<UINT32>(wcslen(className)), &hClass))) return {};

    ComPtr<IStartupTaskStaticsLocal> statics;
    HRESULT hr = rt.getFactory(hClass, kIID_IStartupTaskStatics, statics.PutVoid());
    rt.deleteStr(hClass);
    if (FAILED(hr) || !statics) return {};

    HSTRING_LOCAL hTaskId = nullptr;
    if (FAILED(rt.createStr(kPackagedStartupTaskId, static_cast<UINT32>(wcslen(kPackagedStartupTaskId)), &hTaskId))) return {};

    ComPtr<IInspectable> asyncOp;
    hr = statics->GetAsync(hTaskId, asyncOp.Put());
    rt.deleteStr(hTaskId);
    if (FAILED(hr) || !asyncOp) return {};

    if (!WaitAsyncOp(asyncOp.Get())) return {};

    auto* typedOp = static_cast<IAsyncOperationLocal<IStartupTaskLocal*>*>(asyncOp.Get());
    IStartupTaskLocal* rawTask = nullptr;
    if (FAILED(typedOp->GetResults(&rawTask)) || !rawTask) return {};
    return ComPtr<IStartupTaskLocal>(rawTask);
}

bool IsPackagedStartupEnabled() {
    auto task = GetPackagedStartupTask();
    if (!task) return false;
    StartupTaskStateLocal state = StartupTaskStateLocal::Disabled;
    if (FAILED(task->get_State(&state))) return false;
    return state == StartupTaskStateLocal::Enabled || state == StartupTaskStateLocal::EnabledByPolicy;
}

void SetPackagedStartupEnabled(bool enabled) {
    auto task = GetPackagedStartupTask();
    if (!task) return;
    if (enabled) {
        ComPtr<IInspectable> asyncOp;
        if (SUCCEEDED(task->RequestEnableAsync(asyncOp.Put())) && asyncOp) {
            WaitAsyncOp(asyncOp.Get());
        }
    } else {
        task->Disable();
    }
}

} // namespace

bool AutoStartService::IsEnabled() {
    if (IsPackagedApp()) return IsPackagedStartupEnabled();
    std::wstring registered = GetRegisteredExePath();
    if (registered.empty()) return false;
    return EqualsIgnoreCase(registered, GetExePath());
}

void AutoStartService::SyncIfMoved() {
    if (IsPackagedApp()) return;
    std::wstring registered = GetRegisteredExePath();
    if (registered.empty()) return;
    if (!EqualsIgnoreCase(registered, GetExePath())) {
        SetEnabled(true);
    }
}

void AutoStartService::SetEnabled(bool enabled) {
    if (IsPackagedApp()) {
        SetPackagedStartupEnabled(enabled);
        return;
    }
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
        return;
    }
    if (enabled) {
        std::wstring value = L"\"" + GetExePath() + L"\"";
        RegSetValueExW(hKey, kValueName, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(value.c_str()),
                       static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
        RegDeleteValueW(hKey, kLegacyValueName);
    } else {
        RegDeleteValueW(hKey, kValueName);
        RegDeleteValueW(hKey, kLegacyValueName);
    }
    RegCloseKey(hKey);
}

} // namespace keyvoke
