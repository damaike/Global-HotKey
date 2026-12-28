#pragma once

#include "models.h"
#include "canvas.h"
#include <functional>
#include <string>

namespace keyvoke {

class RecordHotkeyDialog {
public:
    using ConflictChecker = std::function<std::wstring(const HotkeyBinding&)>;

    static bool ShowModal(HWND owner,
                          const std::wstring& actionTitle,
                          const HotkeyBinding& initialBinding,
                          const HotkeyBinding& defaultBinding,
                          bool hasDefault,
                          ConflictChecker conflictChecker,
                          HotkeyBinding& outResult);

    static uint32_t CaptureCurrentModifiers();

private:
    enum class HitZone { None, Recorder, Reset, Cancel, Save };

    RecordHotkeyDialog(HWND owner,
                       const std::wstring& actionTitle,
                       const HotkeyBinding& initialBinding,
                       const HotkeyBinding& defaultBinding,
                       bool hasDefault,
                       ConflictChecker conflictChecker);
    ~RecordHotkeyDialog();

    bool RunModal(HotkeyBinding& outResult);
    void ComputeLayout();
    void UpdateValidation();
    void Render();
    HitZone HitTest(float x, float y) const;
    void HandleKeyDown(WPARAM vk);
    void CloseDialog(bool accepted);

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND owner_ = nullptr;
    HWND hwnd_ = nullptr;
    Canvas canvas_;
    FontCache fonts_;
    UINT dpi_ = 96;
    float scale_ = 1.0f;

    std::wstring actionTitle_;
    HotkeyBinding current_;
    HotkeyBinding defaultBinding_;
    bool hasDefault_ = false;
    ConflictChecker conflictChecker_;

    std::wstring recordedText_;
    std::wstring warningText_;
    bool saveEnabled_ = false;
    bool recorderFocused_ = true;
    HitZone hovered_ = HitZone::None;
    bool accepted_ = false;
    bool finished_ = false;

    RectF rcRecorder_{};
    RectF rcReset_{};
    RectF rcCancel_{};
    RectF rcSave_{};
};

} // namespace keyvoke
