#include "HotkeyManager.h"

#include "WindowsIds.h"

bool HotkeyManager::registerRightAlt(HWND window) { return registerKey(window,VK_RMENU,L"Right Alt"); }
bool HotkeyManager::registerKey(HWND window,UINT vk,const std::wstring& label) {
    unregister(window);
    hookWindow_ = window; trigger_=vk;
    hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, hookProc, GetModuleHandleW(nullptr), 0);
    if (!hook_) { hookWindow_ = nullptr; return false; }
    registered_ = true;
    activeHotkeyLabel_ = label;
    return true;
}

LRESULT CALLBACK HotkeyManager::hookProc(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION) {
        const auto* key = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
        if (!(key->flags & LLKHF_INJECTED) || (testMarker && key->dwExtraInfo==testMarker)) {
            const bool down = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
            if (key->vkCode == trigger_) {
                if (down && !altDown_) { altDown_ = true; altUsed_ = false; PostMessageW(hookWindow_,WM_APP+7,0,0); }
                else if (!down && altDown_) {
                    altDown_ = false;
                    if(hookWindow_) PostMessageW(hookWindow_,WM_APP+8,altUsed_,0);
                    if (!altUsed_ && hookWindow_) PostMessageW(hookWindow_, WM_HOTKEY, ID_DICTATOR_HOTKEY, 0);
                }
            } else if (down && altDown_) altUsed_ = true;
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

bool HotkeyManager::registerF8(HWND window) {
    return registerCandidate(window, {0, VK_F8, L"F8"});
}

bool HotkeyManager::registerCtrlAltSpace(HWND window) {
    return registerCandidate(window, {MOD_CONTROL | MOD_ALT, VK_SPACE, L"Ctrl+Alt+Space"});
}

bool HotkeyManager::registerCandidate(HWND window, const Candidate& candidate) {
    unregister(window);
    if (RegisterHotKey(window, ID_DICTATOR_HOTKEY, candidate.modifiers | MOD_NOREPEAT, candidate.virtualKey) == 0) {
        return false;
    }

    registered_ = true;
    usedFallback_ = false;
    activeHotkeyLabel_ = candidate.label;
    return true;
}

void HotkeyManager::unregister(HWND window) {
    if (hook_) { UnhookWindowsHookEx(hook_); hook_ = nullptr; }
    hookWindow_ = nullptr;
    altDown_ = altUsed_ = false;
    if (!registered_) {
        return;
    }

    UnregisterHotKey(window, ID_DICTATOR_HOTKEY);
    registered_ = false;
    usedFallback_ = false;
    activeHotkeyLabel_.clear();
}
