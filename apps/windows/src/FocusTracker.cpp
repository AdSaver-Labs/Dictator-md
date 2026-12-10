#include "FocusTracker.h"

FocusTarget FocusTracker::captureCurrentTarget() const {
    FocusTarget target;
    target.foregroundWindow = GetForegroundWindow();
    target.clipboardSequence = GetClipboardSequenceNumber();
    target.focusedControl = target.foregroundWindow;

    if (!target.foregroundWindow) {
        return target;
    }

    const DWORD foregroundThread = GetWindowThreadProcessId(target.foregroundWindow, &target.processId);
    GUITHREADINFO info = {};
    info.cbSize = sizeof(info);
    if (GetGUIThreadInfo(foregroundThread, &info) && info.hwndFocus) {
        target.focusedControl = info.hwndFocus;
    }

    wchar_t className[128]{};
    GetClassNameW(target.focusedControl, className, 128);
    target.nativeEdit = _wcsicmp(className, L"Edit") == 0;
    target.password = target.nativeEdit && (GetWindowLongPtrW(target.focusedControl, GWL_STYLE) & ES_PASSWORD);
    if (target.nativeEdit && !target.password) {
        DWORD_PTR length = 0;
        if (SendMessageTimeoutW(target.focusedControl, WM_GETTEXTLENGTH, 0, 0, SMTO_ABORTIFHUNG, 150, &length) && length < 1000000) {
            target.originalText.resize(static_cast<size_t>(length) + 1);
            SendMessageTimeoutW(target.focusedControl, WM_GETTEXT, target.originalText.size(),
                reinterpret_cast<LPARAM>(target.originalText.data()), SMTO_ABORTIFHUNG, 150, nullptr);
            target.originalText.resize(wcslen(target.originalText.c_str()));
            DWORD_PTR selection = 0;
            if (SendMessageTimeoutW(target.focusedControl, EM_GETSEL, 0, 0, SMTO_ABORTIFHUNG, 150, &selection)) {
                target.selectionStart = LOWORD(selection);
                target.selectionEnd = HIWORD(selection);
            }
        }
    }
    Microsoft::WRL::ComPtr<IUIAutomation> automation;
    if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation)))) {
        automation->GetFocusedElement(&target.element);
        if (target.element) {
            BOOL secure = FALSE;
            if (FAILED(target.element->get_CurrentIsPassword(&secure)) || secure) target.password = true;
        }
    }

    return target;
}
