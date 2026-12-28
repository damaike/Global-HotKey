#pragma once

#include "canvas.h"

namespace keyvoke {

class VolumeOsdWindow {
public:
    VolumeOsdWindow();
    ~VolumeOsdWindow();

    VolumeOsdWindow(const VolumeOsdWindow&) = delete;
    VolumeOsdWindow& operator=(const VolumeOsdWindow&) = delete;

    void ShowVolume(int percent, bool isMuted);
    void Hide();
    void OnThemeChanged();

private:
    static constexpr UINT_PTR kHideTimerId = 1;
    void EnsureCreated();
    void RenderAndPresent();
    void PositionOnActiveMonitor();
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND hwnd_ = nullptr;
    Canvas canvas_;
    FontCache fonts_;
    int percent_ = 0;
    bool isMuted_ = false;
    bool visible_ = false;
    UINT dpi_ = 96;
};

} // namespace keyvoke
