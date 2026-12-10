#include "App.h"

#include <windows.h>
#include <commctrl.h>
#include <exception>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\Dictator-md-Windows-Instance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND window = FindWindowW(L"DictatorMDWindowsMainWindow",nullptr)) {
            ShowWindow(window,SW_RESTORE); SetForegroundWindow(window);
        }
        if (mutex) CloseHandle(mutex);
        return 0;
    }
    const HRESULT com = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_PROGRESS_CLASS|ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);
    int status = 1;
    try { App app; status = app.run(instance, showCommand); }
    catch (const std::exception&) {
        MessageBoxW(nullptr,L"Dictator-md could not start. Check that your Local AppData folder is writable and that sufficient memory is available.",L"Dictator-md",MB_ICONERROR);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return status;
}
