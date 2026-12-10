#pragma once

#include "FocusTracker.h"

#include <string>

class TextInjector {
public:
    // True means paste was submitted, not verified by an arbitrary external editor.
    bool insertText(const FocusTarget& target, const std::wstring& text, HWND owner, std::wstring* reason = nullptr) const;
    static bool putUnicodeTextOnClipboard(const std::wstring& text, HWND owner);
};
