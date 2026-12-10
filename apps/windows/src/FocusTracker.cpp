#include "FocusTracker.h"
#include "AutomationThread.h"

static FocusTarget captureTarget(HWND foreground) {
    FocusTarget target;
    target.foregroundWindow = foreground;
    target.clipboardSequence = GetClipboardSequenceNumber();
    target.focusedControl = target.foregroundWindow;

    if (!target.foregroundWindow) {
        return target;
    }

    const DWORD foregroundThread = GetWindowThreadProcessId(target.foregroundWindow, &target.processId);
    if (target.processId == GetCurrentProcessId()) return target;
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
            SendMessageTimeoutW(target.focusedControl, EM_GETSEL, reinterpret_cast<WPARAM>(&target.selectionStart),
                reinterpret_cast<LPARAM>(&target.selectionEnd), SMTO_ABORTIFHUNG, 150, nullptr);
        }
    }
    if (target.nativeEdit) return target;
    auto automation = createAutomation();
    if (automation && GetForegroundWindow() == foreground) {
        automation->GetFocusedElement(&target.element);
        if (target.element) {
            BOOL secure = FALSE;
            if (FAILED(target.element->get_CurrentIsPassword(&secure)) || secure) target.password = true;
            BSTR name = nullptr;
            if (SUCCEEDED(target.element->get_CurrentName(&name)) && name) target.elementName = name;
            SysFreeString(name);
            if (!target.password) {
                Microsoft::WRL::ComPtr<IUIAutomationValuePattern> value;
                if (SUCCEEDED(target.element->GetCurrentPatternAs(UIA_ValuePatternId,IID_PPV_ARGS(&value))) && value) {
                    BSTR text = nullptr;
                    if (SUCCEEDED(value->get_CurrentValue(&text))) {
                        target.hasValue = true; target.elementValue = text ? text : L"";
                    }
                    SysFreeString(text);
                }
                Microsoft::WRL::ComPtr<IUIAutomationTextPattern> text;
                if (SUCCEEDED(target.element->GetCurrentPatternAs(UIA_TextPatternId,IID_PPV_ARGS(&text))) && text) {
                    Microsoft::WRL::ComPtr<IUIAutomationTextRangeArray> selection;
                    int count = 0;
                    if (SUCCEEDED(text->GetSelection(&selection)) && selection &&
                        SUCCEEDED(selection->get_Length(&count)) && count == 1) selection->GetElement(0,&target.selection);
                }
                Microsoft::WRL::ComPtr<IUIAutomationTreeWalker> walker;
                if (SUCCEEDED(automation->get_ControlViewWalker(&walker)) && walker) {
                    auto current = target.element;
                    for (int depth=0;depth<16 && current;++depth) {
                        CONTROLTYPEID type = 0;
                        if (SUCCEEDED(current->get_CurrentControlType(&type)) && type == UIA_DocumentControlTypeId) { target.document=current; break; }
                        Microsoft::WRL::ComPtr<IUIAutomationElement> parent;
                        if (FAILED(walker->GetParentElement(current.Get(),&parent))) break;
                        current=parent;
                    }
                }
            }
        }
    }

    return target;
}

FocusTarget FocusTracker::captureCurrentTarget() const {
    const HWND foreground = GetForegroundWindow();
    return AutomationThread::shared().invoke([foreground] { return captureTarget(foreground); });
}
