#pragma once

#include "app_discovery.h"
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>

namespace keyvoke {

constexpr UINT WM_APP_ICON_READY = WM_APP + 55;

struct IconRequest {
    std::wstring key;
    std::wstring path;
    int index = 0;
    std::wstring target;
    std::wstring aumid;
    bool isDark = false;
    int targetSize = 32;
};

// On-demand async STA icon loader using native Win32 SRWLOCK + CONDITION_VARIABLE + CreateThread + intrusive refcount
class IconLoader {
public:
    explicit IconLoader(HWND notifyHwnd);
    ~IconLoader();

    IconLoader(const IconLoader&) = delete;
    IconLoader& operator=(const IconLoader&) = delete;

    const IconBitmap* GetOrRequest(const std::wstring& key,
                                   const std::wstring& path,
                                   int index,
                                   const std::wstring& target,
                                   const std::wstring& aumid,
                                   bool isDark,
                                   int targetSize);

    bool DrainCompleted();
    void Reset();
    void Close();

private:
    struct SharedState {
        volatile LONG refCount = 1;
        SRWLOCK lock = SRWLOCK_INIT;
        CONDITION_VARIABLE cv = CONDITION_VARIABLE_INIT;
        std::deque<IconRequest> pending;
        std::deque<std::pair<std::wstring, IconBitmap>> completed;
        HWND notifyHwnd = nullptr;
        uint32_t generation = 1;
        bool running = false;
        bool closed = false;

        void AddRef() { InterlockedIncrement(&refCount); }
        void Release() {
            if (InterlockedDecrement(&refCount) == 0) delete this;
        }
    };

    static DWORD WINAPI WorkerProc(LPVOID param);

    SharedState* state_ = nullptr;
    std::unordered_map<std::wstring, IconBitmap> cache_;
    std::unordered_map<std::wstring, bool> requested_;
};

} // namespace keyvoke
