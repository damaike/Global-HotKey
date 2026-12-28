#include "icon_loader.h"

namespace keyvoke {

IconLoader::IconLoader(HWND notifyHwnd) : state_(new SharedState()) {
    state_->notifyHwnd = notifyHwnd;
}

IconLoader::~IconLoader() {
    Close();
    if (state_) {
        state_->Release();
        state_ = nullptr;
    }
}

const IconBitmap* IconLoader::GetOrRequest(const std::wstring& key,
                                           const std::wstring& path,
                                           int index,
                                           const std::wstring& target,
                                           const std::wstring& aumid,
                                           bool isDark,
                                           int targetSize) {
    auto it = cache_.find(key);
    if (it != cache_.end()) {
        return it->second.IsValid() ? &it->second : nullptr;
    }

    if (requested_.find(key) == requested_.end()) {
        requested_.emplace(key, true);
        AcquireSRWLockExclusive(&state_->lock);
        if (!state_->closed) {
            state_->pending.push_back(IconRequest{ key, path, index, target, aumid, isDark, targetSize });
            if (!state_->running) {
                state_->running = true;
                state_->AddRef();
                HANDLE hThread = CreateThread(nullptr, 0, WorkerProc, state_, 0, nullptr);
                if (hThread) {
                    CloseHandle(hThread);
                } else {
                    state_->running = false;
                    state_->Release();
                }
            } else {
                WakeConditionVariable(&state_->cv);
            }
        }
        ReleaseSRWLockExclusive(&state_->lock);
    }
    return nullptr;
}

bool IconLoader::DrainCompleted() {
    std::deque<std::pair<std::wstring, IconBitmap>> batch;
    AcquireSRWLockExclusive(&state_->lock);
    batch.swap(state_->completed);
    ReleaseSRWLockExclusive(&state_->lock);

    if (batch.empty()) return false;
    bool anyValid = false;
    for (auto& kv : batch) {
        if (kv.second.IsValid()) anyValid = true;
        cache_[kv.first] = std::move(kv.second);
    }
    return anyValid;
}

void IconLoader::Reset() {
    cache_.clear();
    requested_.clear();
    AcquireSRWLockExclusive(&state_->lock);
    ++state_->generation;
    state_->pending.clear();
    state_->completed.clear();
    ReleaseSRWLockExclusive(&state_->lock);
}

void IconLoader::Close() {
    if (!state_) return;
    AcquireSRWLockExclusive(&state_->lock);
    state_->closed = true;
    state_->notifyHwnd = nullptr;
    state_->pending.clear();
    state_->completed.clear();
    WakeAllConditionVariable(&state_->cv);
    ReleaseSRWLockExclusive(&state_->lock);
}

DWORD WINAPI IconLoader::WorkerProc(LPVOID param) {
    auto* state = static_cast<SharedState*>(param);
    HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    while (true) {
        IconRequest req;
        uint32_t gen = 0;

        AcquireSRWLockExclusive(&state->lock);
        if (!state->closed && state->pending.empty()) {
            SleepConditionVariableSRW(&state->cv, &state->lock, 300, 0);
        }
        if (state->closed || state->pending.empty()) {
            state->running = false;
            ReleaseSRWLockExclusive(&state->lock);
            break;
        }
        req = std::move(state->pending.front());
        state->pending.pop_front();
        gen = state->generation;
        ReleaseSRWLockExclusive(&state->lock);

        IconBitmap bmp = AppDiscoveryService::ExtractIconBitmap(
            req.path, req.index, req.target, req.isDark, req.targetSize);
        if (!bmp.IsValid() && !req.aumid.empty()) {
            std::wstring shellPath = L"shell:AppsFolder\\" + req.aumid;
            if (!EqualsIgnoreCase(req.target, shellPath)) {
                bmp = AppDiscoveryService::ExtractShellItemIcon(shellPath, req.isDark, req.targetSize);
            }
        }

        HWND targetHwnd = nullptr;
        bool shouldPost = false;
        AcquireSRWLockExclusive(&state->lock);
        if (!state->closed && gen == state->generation) {
            bool wasEmpty = state->completed.empty();
            state->completed.emplace_back(std::move(req.key), std::move(bmp));
            targetHwnd = state->notifyHwnd;
            shouldPost = wasEmpty && targetHwnd != nullptr;
        }
        ReleaseSRWLockExclusive(&state->lock);

        if (shouldPost) {
            PostMessageW(targetHwnd, WM_APP_ICON_READY, 0, 0);
        }
    }

    if (SUCCEEDED(comHr)) CoUninitialize();
    state->Release();
    return 0;
}

} // namespace keyvoke
