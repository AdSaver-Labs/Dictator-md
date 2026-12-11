#pragma once

#include <windows.h>
#include <string>

constexpr bool matchesDoubleTap(unsigned long long deadline,unsigned long long now) {
    return deadline!=0 && now<=deadline;
}
class HotkeyManager {
public:
    static inline ULONG_PTR testMarker=0;
    bool registerRightAlt(HWND window);
    bool registerKey(HWND window,UINT vk,const std::wstring& label);
    bool registerF8(HWND window);
    bool registerCtrlAltSpace(HWND window);
    void unregister(HWND window);
    const std::wstring& activeHotkeyLabel() const { return activeHotkeyLabel_; }
    bool usedFallback() const { return usedFallback_; }

private:
    static LRESULT CALLBACK hookProc(int code, WPARAM wParam, LPARAM lParam);
    static inline HWND hookWindow_ = nullptr;
    static inline UINT trigger_=VK_RMENU;
    static inline bool altDown_ = false;
    static inline bool altUsed_ = false;
    HHOOK hook_ = nullptr;
    struct Candidate {
        UINT modifiers;
        UINT virtualKey;
        const wchar_t* label;
    };

    bool registerCandidate(HWND window, const Candidate& candidate);

    bool registered_ = false;
    bool usedFallback_ = false;
    std::wstring activeHotkeyLabel_;
};
