#pragma once

#include <windows.h>
#include <objbase.h>
#include <UIAutomationClient.h>
#include <wrl/client.h>
#include <string>

struct FocusTarget {
    HWND foregroundWindow = nullptr;
    HWND focusedControl = nullptr;
    DWORD processId = 0;
    DWORD clipboardSequence = 0;
    bool password = false;
    bool nativeEdit = false;
    DWORD selectionStart = 0;
    DWORD selectionEnd = 0;
    std::wstring originalText;
    std::wstring elementName;
    std::wstring elementValue;
    bool hasValue = false;
    Microsoft::WRL::ComPtr<IUIAutomationElement> element;
    Microsoft::WRL::ComPtr<IUIAutomationTextRange> selection;
    Microsoft::WRL::ComPtr<IUIAutomationElement> document;
};

class FocusTracker {
public:
    FocusTarget captureCurrentTarget() const;
};
