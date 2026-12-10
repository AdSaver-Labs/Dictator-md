#include "TextInjector.h"
#include <cstring>

bool TextInjector::insertText(const FocusTarget& target, const std::wstring& text, HWND owner) const {
    if (text.empty() || target.password) return false;
    // A copy made while recognition was running belongs to the user, not us.
    if (GetClipboardSequenceNumber() != target.clipboardSequence) return false;
    if (!putUnicodeTextOnClipboard(text, owner)) return false;
    DWORD pid = 0;
    const DWORD thread = GetWindowThreadProcessId(target.foregroundWindow, &pid);
    if (!thread || pid != target.processId || pid == GetCurrentProcessId() ||
        !IsWindow(target.focusedControl) || !IsWindowVisible(target.foregroundWindow)) return false;
    if (target.nativeEdit && (GetWindowLongPtrW(target.focusedControl, GWL_STYLE) & ES_PASSWORD)) return false;
    if (!target.nativeEdit && !target.element) return false;
    for (int key : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN})
        if (GetAsyncKeyState(key) & 0x8000) return false;

    Microsoft::WRL::ComPtr<IUIAutomation> automation;
    if (target.element) {
        BOOL password = TRUE;
        if (FAILED(target.element->get_CurrentIsPassword(&password)) || password) return false;
        if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation)))) return false;
    }
    if (IsIconic(target.foregroundWindow)) ShowWindow(target.foregroundWindow, SW_RESTORE);
    SetForegroundWindow(target.foregroundWindow);
    if (GetForegroundWindow() != target.foregroundWindow) return false;
    if (target.element) {
        if (FAILED(target.element->SetFocus())) return false;
        Microsoft::WRL::ComPtr<IUIAutomationElement> focused;
        BOOL same = FALSE;
        if (FAILED(automation->GetFocusedElement(&focused)) || !focused ||
            FAILED(automation->CompareElements(target.element.Get(), focused.Get(), &same)) || !same) return false;
    } else {
        const DWORD ownThread = GetCurrentThreadId();
        const bool attached = thread != ownThread && AttachThreadInput(ownThread, thread, TRUE);
        SetFocus(target.focusedControl);
        if (attached) AttachThreadInput(ownThread, thread, FALSE);
    }
    GUITHREADINFO info{sizeof(info)};
    if (!GetGUIThreadInfo(thread, &info) || info.hwndFocus != target.focusedControl ||
        GetForegroundWindow() != target.foregroundWindow) return false;
    if (target.nativeEdit) {
        DWORD_PTR length = 0;
        if (!SendMessageTimeoutW(target.focusedControl, WM_GETTEXTLENGTH, 0, 0, SMTO_ABORTIFHUNG, 150, &length) || length >= 1000000) return false;
        std::wstring current(static_cast<size_t>(length) + 1, 0);
        if (!SendMessageTimeoutW(target.focusedControl, WM_GETTEXT, current.size(), reinterpret_cast<LPARAM>(current.data()), SMTO_ABORTIFHUNG, 150, nullptr)) return false;
        current.resize(wcslen(current.c_str()));
        if (current != target.originalText) return false;
        SendMessageTimeoutW(target.focusedControl, EM_SETSEL, target.selectionStart, target.selectionEnd, SMTO_ABORTIFHUNG, 150, nullptr);
    }
    INPUT inputs[4]{};
    for (auto& input : inputs) input.type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = VK_CONTROL;
    inputs[1].ki.wVk = 'V';
    inputs[2].ki.wVk = 'V'; inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
    inputs[3].ki.wVk = VK_CONTROL; inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
    const UINT sent = SendInput(4, inputs, sizeof(INPUT));
    if (sent != 4) {
        // Avoid leaving a modifier held if Windows accepted only part of the batch.
        SendInput(2, inputs + 2, sizeof(INPUT));
        return false;
    }
    return true;
}

bool TextInjector::putUnicodeTextOnClipboard(const std::wstring& text, HWND owner) {
    if (text.empty() || !owner) return false;
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory) return false;
    void* locked = GlobalLock(memory);
    if (!locked) { GlobalFree(memory); return false; }
    std::memcpy(locked, text.c_str(), bytes);
    GlobalUnlock(memory);
    bool opened = false;
    for (int attempt = 0; attempt < 5 && !opened; ++attempt) {
        opened = OpenClipboard(owner) != 0;
        if (!opened) Sleep(10);
    }
    if (!opened) { GlobalFree(memory); return false; }
    const bool success = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory);
    CloseClipboard();
    if (!success) GlobalFree(memory);
    return success;
}
