#include "TextInjector.h"
#include "AutomationThread.h"
#include <cstring>

static bool deliver(const FocusTarget& target, const std::wstring& text, HWND owner, std::wstring* reason) {
    const auto fail = [&](const wchar_t* message) { if (reason) *reason=message; return false; };
    if (text.empty() || target.password) return false;
    // A copy made while recognition was running belongs to the user, not us.
    if (GetClipboardSequenceNumber() != target.clipboardSequence) return fail(L"A newer clipboard copy was preserved.");
    if (!TextInjector::putUnicodeTextOnClipboard(text, owner)) return fail(L"The clipboard is busy.");
    DWORD pid = 0;
    const DWORD thread = GetWindowThreadProcessId(target.foregroundWindow, &pid);
    if (!thread || pid != target.processId || pid == GetCurrentProcessId() ||
        !IsWindow(target.focusedControl) || !IsWindowVisible(target.foregroundWindow)) return fail(L"The original destination is unavailable; the transcript is copied.");
    if (target.nativeEdit && (GetWindowLongPtrW(target.focusedControl, GWL_STYLE) & ES_PASSWORD)) return false;
    if (!target.nativeEdit && !target.element) return fail(L"This editor does not expose a restorable text field.");
    for (int key : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN})
        if (GetAsyncKeyState(key) & 0x8000) return fail(L"A keyboard modifier is held; automatic paste was skipped.");

    Microsoft::WRL::ComPtr<IUIAutomation> automation;
    if (target.element) {
        BOOL password = TRUE;
        if (FAILED(target.element->get_CurrentIsPassword(&password)) || password) return fail(L"The original field is unavailable or protected.");
        BSTR name = nullptr;
        if (FAILED(target.element->get_CurrentName(&name))) return false;
        const bool sameName = target.elementName == (name ? name : L"");
        SysFreeString(name);
        if (!sameName) return fail(L"The original field changed during transcription.");
        if (target.hasValue) {
            Microsoft::WRL::ComPtr<IUIAutomationValuePattern> value;
            if (FAILED(target.element->GetCurrentPatternAs(UIA_ValuePatternId,IID_PPV_ARGS(&value))) || !value) return false;
            BSTR current = nullptr;
            if (FAILED(value->get_CurrentValue(&current))) return false;
            const bool unchanged = target.elementValue == (current ? current : L"");
            SysFreeString(current);
            if (!unchanged) return fail(L"The field contents changed during transcription.");
        }
        automation = createAutomation();
        if (!automation) return fail(L"Windows UI Automation is unavailable.");
    }
    if (IsIconic(target.foregroundWindow)) ShowWindow(target.foregroundWindow, SW_RESTORE);
    const DWORD ownThread = GetCurrentThreadId();
    const DWORD activeThread = GetWindowThreadProcessId(GetForegroundWindow(),nullptr);
    const bool joined = activeThread && activeThread != ownThread && AttachThreadInput(ownThread,activeThread,TRUE);
    SetForegroundWindow(target.foregroundWindow);
    if (joined) AttachThreadInput(ownThread,activeThread,FALSE);
    if (GetForegroundWindow() != target.foregroundWindow) return fail(L"Windows would not restore the original app.");
    if (target.element) {
        if (FAILED(target.element->SetFocus())) return fail(L"The original field could not regain focus.");
        Microsoft::WRL::ComPtr<IUIAutomationElement> focused;
        BOOL same = FALSE;
        if (FAILED(automation->GetFocusedElement(&focused)) || !focused ||
            FAILED(automation->CompareElements(target.element.Get(), focused.Get(), &same)) || !same) return fail(L"Focus verification did not match the original field.");
        if (target.document) {
            auto restored = FocusTracker().captureCurrentTarget();
            same = FALSE;
            if (!restored.document || FAILED(automation->CompareElements(target.document.Get(),restored.document.Get(),&same)) || !same) return false;
        }
        if (target.selection && FAILED(target.selection->Select())) return false;
    } else {
        const DWORD ownThread = GetCurrentThreadId();
        const bool attached = thread != ownThread && AttachThreadInput(ownThread, thread, TRUE);
        SetFocus(target.focusedControl);
        if (attached) AttachThreadInput(ownThread, thread, FALSE);
    }
    GUITHREADINFO info{sizeof(info)};
    if (!GetGUIThreadInfo(thread, &info) || info.hwndFocus != target.focusedControl ||
        GetForegroundWindow() != target.foregroundWindow) return fail(L"Focus changed before delivery.");
    if (target.nativeEdit) {
        DWORD_PTR length = 0;
        if (!SendMessageTimeoutW(target.focusedControl, WM_GETTEXTLENGTH, 0, 0, SMTO_ABORTIFHUNG, 150, &length) || length >= 1000000) return false;
        std::wstring current(static_cast<size_t>(length) + 1, 0);
        if (!SendMessageTimeoutW(target.focusedControl, WM_GETTEXT, current.size(), reinterpret_cast<LPARAM>(current.data()), SMTO_ABORTIFHUNG, 150, nullptr)) return false;
        current.resize(wcslen(current.c_str()));
        if (current != target.originalText) return fail(L"The document changed during transcription.");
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
        return fail(L"Windows blocked the paste shortcut.");
    }
    return true;
}

bool TextInjector::insertText(const FocusTarget& target, const std::wstring& text, HWND owner, std::wstring* reason) const {
    return AutomationThread::shared().invoke([&] { return deliver(target,text,owner,reason); });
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
