#include "AudioCapture.h"
#include "DictationPipeline.h"
#include "FocusTracker.h"
#include "HotkeyManager.h"
#include "TextInjector.h"
#include "ModelDownload.h"
#include <windows.h>
#include <dbghelp.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
LONG WINAPI reportCrash(EXCEPTION_POINTERS* exception) {
    std::cerr << "Windows exception 0x" << std::hex << exception->ExceptionRecord->ExceptionCode
              << " at " << exception->ExceptionRecord->ExceptionAddress << std::dec << std::endl;
    HANDLE process=GetCurrentProcess(); SymInitialize(process,nullptr,TRUE);
    CONTEXT context=*exception->ContextRecord;
    STACKFRAME64 frame{};
    frame.AddrPC.Offset=context.Rip; frame.AddrStack.Offset=context.Rsp; frame.AddrFrame.Offset=context.Rbp;
    frame.AddrPC.Mode=frame.AddrStack.Mode=frame.AddrFrame.Mode=AddrModeFlat;
    for (int i=0;i<32 && StackWalk64(IMAGE_FILE_MACHINE_AMD64,process,GetCurrentThread(),&frame,&context,nullptr,SymFunctionTableAccess64,SymGetModuleBase64,nullptr);++i) {
        alignas(SYMBOL_INFO) char storage[sizeof(SYMBOL_INFO)+MAX_SYM_NAME]{};
        auto symbol=reinterpret_cast<SYMBOL_INFO*>(storage); symbol->SizeOfStruct=sizeof(SYMBOL_INFO); symbol->MaxNameLen=MAX_SYM_NAME;
        DWORD64 displacement=0;
        std::cerr << "  0x" << std::hex << frame.AddrPC.Offset;
        if (SymFromAddr(process,frame.AddrPC.Offset,&displacement,symbol)) std::cerr << " " << symbol->Name << "+" << displacement;
        IMAGEHLP_LINE64 line{sizeof(line)}; DWORD offset=0;
        if (SymGetLineFromAddr64(process,frame.AddrPC.Offset,&offset,&line)) std::cerr << " " << line.FileName << ":" << std::dec << line.LineNumber;
        std::cerr << std::dec << std::endl;
    }
    return EXCEPTION_EXECUTE_HANDLER;
}
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); std::cout << "PASS " << message << std::endl; }
void pump(int milliseconds = 100) {
    const ULONGLONG until = GetTickCount64() + milliseconds;
    do { MSG msg{}; while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); } Sleep(5); } while (GetTickCount64() < until);
}
std::wstring text(HWND window) {
    DWORD_PTR length = 0;
    SendMessageTimeoutW(window,WM_GETTEXTLENGTH,0,0,SMTO_ABORTIFHUNG,500,&length);
    std::wstring out(static_cast<size_t>(length) + 1,0);
    SendMessageTimeoutW(window,WM_GETTEXT,out.size(),reinterpret_cast<LPARAM>(out.data()),SMTO_ABORTIFHUNG,500,nullptr);
    out.resize(wcslen(out.c_str())); return out;
}
LRESULT CALLBACK editorProc(HWND w,UINT m,WPARAM wp,LPARAM lp) {
    if (m == WM_CREATE) CreateWindowExW(0,L"EDIT",L"prefix ",WS_VISIBLE|WS_CHILD|ES_MULTILINE,10,10,400,200,w,reinterpret_cast<HMENU>(1),GetModuleHandleW(nullptr),nullptr);
    if (m == WM_APP + 5) { SetForegroundWindow(w); SetFocus(GetDlgItem(w,1)); SendMessageW(GetDlgItem(w,1),EM_SETSEL,7,7); return 0; }
    if (m == WM_APP + 6) {
        DestroyWindow(GetDlgItem(w,1));
        HWND button=CreateWindowExW(0,L"BUTTON",L"Not a text editor",WS_VISIBLE|WS_CHILD,10,10,300,40,w,reinterpret_cast<HMENU>(1),GetModuleHandleW(nullptr),nullptr);
        SetFocus(button); return 0;
    }
    if (m == WM_CLOSE) { DestroyWindow(w); return 0; }
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(w,m,wp,lp);
}
int editor(const wchar_t* name) {
    WNDCLASSW cls{}; cls.lpfnWndProc = editorProc; cls.hInstance = GetModuleHandleW(nullptr); cls.lpszClassName = L"DictatorTestEditor";
    RegisterClassW(&cls);
    HWND w = CreateWindowExW(0,cls.lpszClassName,name,WS_OVERLAPPEDWINDOW|WS_VISIBLE,100,100,460,300,nullptr,nullptr,cls.hInstance,nullptr);
    ShowWindow(w,SW_SHOW);
    MSG msg{}; while (GetMessageW(&msg,nullptr,0,0)>0) { TranslateMessage(&msg); DispatchMessageW(&msg); } return 0;
}
struct Process {
    PROCESS_INFORMATION process{};
    HWND window = nullptr;
    ~Process() { if (window) PostMessageW(window,WM_CLOSE,0,0); if (process.hProcess) { if (WaitForSingleObject(process.hProcess,2000) == WAIT_TIMEOUT) TerminateProcess(process.hProcess,1); CloseHandle(process.hProcess); CloseHandle(process.hThread); } }
    void start(std::wstring command, const wchar_t* className, const wchar_t* title) {
        STARTUPINFOW startup{sizeof(startup)};
        check(CreateProcessW(nullptr,command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&process),"spawn test process");
        AllowSetForegroundWindow(process.dwProcessId);
        for (int i=0;i<100 && !window;++i) { pump(50); window = FindWindowW(className,title); }
        check(window != nullptr,"visible external window");
        if (std::wstring(className)==L"DictatorTestEditor")
            SetWindowPos(window,nullptr,std::wstring(title)==L"other" ? 540 : 30,80,460,300,SWP_NOZORDER|SWP_NOACTIVATE);
    }
    void focus() {
        ShowWindow(window,SW_RESTORE);
        SetWindowPos(window,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        POINT point{30,30}; ClientToScreen(window,&point); check(SetCursorPos(point.x,point.y),"position pointer inside disposable editor");
        INPUT click[2]{}; click[0].type=click[1].type=INPUT_MOUSE;
        click[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN; click[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
        check(SendInput(2,click,sizeof(INPUT))==2,"click the disposable editor"); pump();
        SendMessageW(window,WM_APP+5,0,0); pump();
        GUITHREADINFO info{sizeof(info)};
        const bool gotInfo=GetGUIThreadInfo(GetWindowThreadProcessId(window,nullptr),&info);
        if (GetForegroundWindow()!=window || !gotInfo || info.hwndFocus!=GetDlgItem(window,1)) {
            std::cerr << "Focus setup: expected=" << window << " (" << toUtf8(text(window)) << ") foreground=" << GetForegroundWindow()
                      << " (" << toUtf8(text(GetForegroundWindow())) << ") child=" << GetDlgItem(window,1) << " focused=" << info.hwndFocus << std::endl;
        }
        check(GetForegroundWindow()==window && gotInfo && info.hwndFocus==GetDlgItem(window,1),"test starts with the intended editor focused");
    }
};
void unsupportedPatterns() {
    wchar_t exe[32768]{}; GetModuleFileNameW(nullptr,exe,32768);
    Process app;
    app.start(L"\""+std::wstring(exe)+L"\" --editor unsupported",L"DictatorTestEditor",L"unsupported");
    app.focus(); SendMessageW(app.window,WM_APP+6,0,0); pump();
    auto target=FocusTracker().captureCurrentTarget();
    check(target.foregroundWindow==app.window && !target.nativeEdit,"capture non-editable accessibility provider without crash");
    check(!target.hasValue && !target.selection,"unsupported accessibility patterns remain optional");
}
std::vector<float> wav(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary);
    char header[12]{}; file.read(header,12);
    check(file && std::string(header,4)=="RIFF" && std::string(header+8,4)=="WAVE","WAV header");
    bool format = false;
    while (file) {
        char id[4]; uint32_t size = 0; file.read(id,4); file.read(reinterpret_cast<char*>(&size),4);
        if (!file || size > 20000000) break;
        std::vector<char> bytes(size); file.read(bytes.data(),size); if (size&1) file.get();
        if (std::string(id,4)=="fmt " && size>=16) {
            uint16_t code=0,channels=0,bits=0; uint32_t rate=0;
            memcpy(&code,bytes.data(),2); memcpy(&channels,bytes.data()+2,2); memcpy(&rate,bytes.data()+4,4); memcpy(&bits,bytes.data()+14,2);
            format = code==1 && channels==1 && rate==16000 && bits==16;
        }
        if (std::string(id,4)=="data") {
            check(format && file && size%2==0,"PCM16 mono 16k audio");
            std::vector<float> samples(size/2);
            for (size_t i=0;i<samples.size();++i) { int16_t v=0; memcpy(&v,bytes.data()+i*2,2); samples[i]=v/32768.0f; }
            return samples;
        }
    }
    throw std::runtime_error("Missing WAV samples");
}
void insertion(const std::wstring& payload) {
    wchar_t exe[32768]{}; GetModuleFileNameW(nullptr,exe,32768);
    Process original, other;
    original.start(L"\"" + std::wstring(exe) + L"\" --editor original",L"DictatorTestEditor",L"original");
    other.start(L"\"" + std::wstring(exe) + L"\" --editor other",L"DictatorTestEditor",L"other");
    HWND owner = CreateWindowExW(0,L"STATIC",L"Clipboard owner",WS_OVERLAPPED,0,0,10,10,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    original.focus();
    std::cout << "Capturing original editor" << std::endl;
    auto target = FocusTracker().captureCurrentTarget();
    check(target.foregroundWindow == original.window,"capture original destination");
    other.focus();
    std::wstring reason;
    bool inserted = TextInjector().insertText(target,payload,owner,&reason);
    if (!inserted) std::cerr << "Delivery reason: " << toUtf8(reason) << std::endl;
    check(inserted,"submit paste after focus moves to another app");
    pump(300);
    check(text(GetDlgItem(original.window,1)) == L"prefix " + payload,"actual original-editor text readback");
    check(text(GetDlgItem(other.window,1)) == L"prefix ","other editor remains unchanged");
    original.focus(); target = FocusTracker().captureCurrentTarget();
    TextInjector::putUnicodeTextOnClipboard(L"user copied something",owner);
    check(!TextInjector().insertText(target,L"wrong",owner),"new user clipboard blocks automatic overwrite");
    target.clipboardSequence = GetClipboardSequenceNumber(); target.password = true;
    check(!TextInjector().insertText(target,L"wrong",owner),"password fields blocked");
    target.password = false;
    original.focus(); target = FocusTracker().captureCurrentTarget();
    SendMessageW(GetDlgItem(original.window,1),WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"user edited this"));
    check(!TextInjector().insertText(target,L"wrong",owner),"changed document is not overwritten");
    check(text(GetDlgItem(original.window,1))==L"user edited this","changed document remains intact");
    target.clipboardSequence=GetClipboardSequenceNumber();
    SendMessageW(original.window,WM_CLOSE,0,0); original.window = nullptr;
    check(!TextInjector().insertText(target,L"recover me",owner),"closed destination never retargeted");
    check(text(GetDlgItem(other.window,1)) == L"prefix ","closed-target recovery leaves other editor intact");
    DestroyWindow(owner);
}
void ui(const std::wstring& exe) {
    const auto directory=std::filesystem::temp_directory_path() / (L"Dictator-md-ui-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    std::filesystem::create_directories(directory / L"History");
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code e; std::filesystem::remove_all(path,e); } } cleanup{directory};
    SetEnvironmentVariableW(L"DICTATOR_TEST_DATA",directory.c_str());
    const auto settings=directory / L"settings.ini";
    WritePrivateProfileStringW(L"Settings",L"SaveHistory",L"1",settings.c_str());
    const std::wstring saved=L"A saved test transcript. \u041d\u043e\u0432 \u043f\u0440\u043e\u0435\u043a\u0442.";
    { std::ofstream history(directory / L"History/1000.txt",std::ios::binary); history << toUtf8(saved); }
    Process app; app.start(L"\""+exe+L"\"",L"DictatorMDWindowsTestWindow",L"Dictator-md");
    wchar_t dpiText[16]{}; GetEnvironmentVariableW(L"DICTATOR_TEST_DPI",dpiText,16);
    const int dpi=dpiText[0] ? _wtoi(dpiText) : 96;
    {
        wchar_t self[32768]{}; GetModuleFileNameW(nullptr,self,32768);
        Process editor;
        editor.start(L"\""+std::wstring(self)+L"\" --editor recovery",L"DictatorTestEditor",L"recovery");
        editor.focus();
        HWND node=FindWindowW(L"DictatorMDRecordingIndicator",nullptr);
        check(node!=nullptr,"real overlay window exists");
        RECT bounds{}; GetWindowRect(node,&bounds);
        SetCursorPos((bounds.left+bounds.right)/2,(bounds.top+bounds.bottom)/2);
        pump(500);
        GetWindowRect(node,&bounds);
        check(bounds.right-bounds.left>=MulDiv(390,dpi,96),"hover reveals recovery action");
        SetCursorPos(bounds.left+MulDiv(228,dpi,96),(bounds.top+bounds.bottom)/2);
        INPUT clicks[2]{}; clicks[0].type=clicks[1].type=INPUT_MOUSE;
        clicks[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN; clicks[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
        check(SendInput(2,clicks,sizeof(INPUT))==2,"click recovery button");
        pump(800);
        check(text(GetDlgItem(editor.window,1))==L"prefix "+saved,"node click pastes exact saved text into foreground editor once");
    }
    for (auto size : {SIZE{900,580},SIZE{900,680},SIZE{1400,900}}) {
        SetWindowPos(app.window,nullptr,40,40,MulDiv(size.cx,dpi,96),MulDiv(size.cy,dpi,96),SWP_NOZORDER);
        for (int page : {101,102,103,104,105}) {
            SendMessageW(app.window,WM_COMMAND,page,0); pump();
            RECT outer{}; GetWindowRect(app.window,&outer);
            const int w=outer.right-outer.left,h=outer.bottom-outer.top;
            HDC dc=GetDC(app.window), memory=CreateCompatibleDC(dc);
            BITMAPINFO bitmap{}; bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            bitmap.bmiHeader.biWidth=w; bitmap.bmiHeader.biHeight=-h;
            bitmap.bmiHeader.biPlanes=1; bitmap.bmiHeader.biBitCount=32; bitmap.bmiHeader.biCompression=BI_RGB;
            void* pixels=nullptr; HBITMAP image=CreateDIBSection(dc,&bitmap,DIB_RGB_COLORS,&pixels,nullptr,0);
            HGDIOBJ previous=SelectObject(memory,image);
            PrintWindow(app.window,memory,2);
            BITMAPFILEHEADER header{}; header.bfType=0x4D42; header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER); header.bfSize=header.bfOffBits+w*h*4;
            std::ofstream capture("ui-"+std::to_string(dpi)+"-"+std::to_string(size.cx)+"x"+std::to_string(size.cy)+"-"+std::to_string(page)+".bmp",std::ios::binary);
            capture.write(reinterpret_cast<char*>(&header),sizeof(header)); capture.write(reinterpret_cast<char*>(&bitmap.bmiHeader),sizeof(BITMAPINFOHEADER)); capture.write(static_cast<char*>(pixels),w*h*4);
            SelectObject(memory,previous); DeleteObject(image); DeleteDC(memory); ReleaseDC(app.window,dc);
            RECT client{}; GetClientRect(app.window,&client);
            for (HWND child=GetWindow(app.window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)) {
                if (!IsWindowVisible(child)) continue;
                RECT bounds{}; GetWindowRect(child,&bounds); MapWindowPoints(nullptr,app.window,reinterpret_cast<POINT*>(&bounds),2);
                check(bounds.left>=0 && bounds.top>=0 && bounds.right<=client.right && bounds.bottom<=client.bottom,"visible control fits window");
            }
        }
    }
    SendMessageW(app.window,WM_COMMAND,105,0);
    SendMessageW(GetDlgItem(app.window,151),WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"Hermes"));
    SendMessageW(app.window,WM_COMMAND,152,0);
    std::ifstream vocabulary(directory / L"vocabulary.txt",std::ios::binary);
    std::string term; std::getline(vocabulary,term); check(term=="Hermes","save personal vocabulary"); vocabulary.close();
    SendMessageW(app.window,WM_COMMAND,104,0); check(text(GetDlgItem(app.window,110))==L"Dashboard","dashboard navigation");
    WritePrivateProfileStringW(L"2000-01-03",L"Words",L"123", (directory/L"activity.ini").c_str());
    SendMessageW(GetDlgItem(app.window,163),CB_SETCURSEL,5,0);
    SendMessageW(app.window,WM_COMMAND,MAKEWPARAM(163,CBN_SELCHANGE),0);
    check(text(GetDlgItem(app.window,165)).find(L"123 words")==0,"all-time includes previous years");
    SendMessageW(app.window,WM_COMMAND,102,0);
    check(text(GetDlgItem(app.window,164))==text(GetDlgItem(app.window,165)),"history and dashboard use same totals");
    SendMessageW(GetDlgItem(app.window,161),CB_SETCURSEL,4,0);
    SendMessageW(app.window,WM_COMMAND,MAKEWPARAM(161,CBN_SELCHANGE),0);
    check(text(GetDlgItem(app.window,164)).find(L"0 words")==0,"this year excludes previous years");
    SendMessageW(app.window,WM_COMMAND,145,0); check(GetPrivateProfileIntW(L"Settings",L"HoldToTalk",0,settings.c_str())==1,"hold mode persists");
    SendMessageW(app.window,WM_COMMAND,145,0);
    SendMessageW(app.window,WM_COMMAND,101,0); SendMessageW(app.window,WM_COMMAND,113,0); pump();
    const auto status=text(GetDlgItem(app.window,111));
    std::cout << "UI setup status: " << toUtf8(status) << std::endl;
    check(status.find(L"model") != std::wstring::npos,"record without model provides setup error, not crash");
    DWORD exit=0; GetExitCodeProcess(app.process.hProcess,&exit); check(exit==STILL_ACTIVE,"app stays responsive without model or hotkey");
    SendMessageW(app.window,WM_COMMAND,143,0);
    check(GetPrivateProfileIntW(L"Settings",L"Language",0,settings.c_str())==2,"Bulgarian selection persists");
    SendMessageW(app.window,WM_COMMAND,40004,0);
    check(text(GetDlgItem(app.window,136)).find(L"F8")!=std::wstring::npos,"settings shortcut is connected to active registration");
    check(GetPrivateProfileIntW(L"Settings",L"Hotkey",0,settings.c_str())==40004,"shortcut preference persists");
    SendMessageW(app.window,WM_COMMAND,40006,0);
    check(GetPrivateProfileIntW(L"Settings",L"Hotkey",99,settings.c_str())==0,"clearing shortcut persists without fallback");
    SendMessageW(app.window,WM_COMMAND,102,0);
    SendMessageW(GetDlgItem(app.window,120),LB_SETCURSEL,0,0);
    SendMessageW(app.window,WM_COMMAND,MAKEWPARAM(120,LBN_SELCHANGE),reinterpret_cast<LPARAM>(GetDlgItem(app.window,120)));
    check(text(GetDlgItem(app.window,121))==saved,"saved Unicode history is readable");
    SendMessageW(app.window,WM_COMMAND,122,0);
    check(OpenClipboard(nullptr),"open copied-history clipboard");
    auto memory=GetClipboardData(CF_UNICODETEXT); auto pointer=static_cast<const wchar_t*>(GlobalLock(memory));
    const bool copied=pointer && saved==pointer;
    if (pointer) GlobalUnlock(memory); CloseClipboard();
    check(copied,"History copy actually places full Unicode transcript on clipboard");
    SendMessageW(app.window,WM_COMMAND,103,0);
    check(RegisterHotKey(nullptr,9002,MOD_NOREPEAT,VK_F8),"reserve conflicting shortcut for test");
    SendMessageW(app.window,WM_COMMAND,40004,0);
    check(text(GetDlgItem(app.window,111)).find(L"unavailable")!=std::wstring::npos,"shortcut conflict is nonfatal and visible");
    UnregisterHotKey(nullptr,9002);
    PostMessageW(app.window,WM_COMMAND,131,0);
    HWND dialog=nullptr;
    for (int attempt=0;attempt<50 && !dialog;++attempt) { pump(50); dialog=FindWindowW(L"#32770",L"Download a local model"); }
    check(dialog!=nullptr,"model selection dialog opens from Settings");
    SendMessageW(dialog,WM_COMMAND,IDCANCEL,0); pump();
    check(!IsWindow(dialog),"model selection cancellation closes dialog");
    check(!std::filesystem::exists(directory / L"Models/ggml-small-q5_1.bin"),"cancelled model dialog downloads nothing");
    SendMessageW(app.window,WM_COMMAND,102,0);
    PostMessageW(app.window,WM_COMMAND,123,0); dialog=nullptr;
    for (int attempt=0;attempt<50 && !dialog;++attempt) { pump(50); dialog=FindWindowW(L"#32770",L"Clear history"); }
    check(dialog!=nullptr,"history deletion asks for confirmation");
    SendMessageW(dialog,WM_COMMAND,IDYES,0); pump();
    check(SendMessageW(GetDlgItem(app.window,120),LB_GETCOUNT,0,0)==0 && !std::filesystem::exists(directory / L"History"),"clear history removes only disposable test history");
    SendMessageW(app.window,WM_CLOSE,0,0); app.window=nullptr;
    check(WaitForSingleObject(app.process.hProcess,5000)==WAIT_OBJECT_0,"first UI closed");
    WritePrivateProfileStringW(L"Settings",L"Model",settings.c_str(),settings.c_str());
    WritePrivateProfileStringW(L"Settings",L"HoldToTalk",L"1",settings.c_str());
    Process gesture; gesture.start(L"\""+exe+L"\"",L"DictatorMDWindowsTestWindow",L"Dictator-md");
    for(UINT key : {UINT(VK_RMENU),UINT(VK_F9)}) {
        SendMessageW(gesture.window,WM_COMMAND,key==VK_RMENU?40003:41000+key,0);
        auto edge=[&](bool up){INPUT i{};i.type=INPUT_KEYBOARD;i.ki.wVk=key;
            i.ki.dwFlags=(up?KEYEVENTF_KEYUP:0)|(key==VK_RMENU?KEYEVENTF_EXTENDEDKEY:0);
            i.ki.dwExtraInfo=0xD1C7;check(SendInput(1,&i,sizeof(i))==1,"send marked keyboard edge");pump(25);};
        edge(false);edge(true);edge(false);edge(true);
        pump(GetDoubleClickTime()+150);
        check(text(GetDlgItem(gesture.window,113))==L"Stop and transcribe","double tap latches through both releases");
        edge(false);edge(true);pump(400);
        check(text(GetDlgItem(gesture.window,113))==L"Start recording","third tap stops without restarting");
    }
    check(WaitForSingleObject(app.process.hProcess,5000)==WAIT_OBJECT_0,"app closes cleanly");
}
}

static_assert(!matchesDoubleTap(0,0));
static_assert(matchesDoubleTap(1010,1009));
static_assert(matchesDoubleTap(1010,1010));
static_assert(!matchesDoubleTap(1010,1011));
int wmain(int argc,wchar_t** argv) {
    SetUnhandledExceptionFilter(reportCrash);
    if (argc>=3 && std::wstring(argv[1])==L"--editor") return editor(argv[2]);
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    int status=0;
    try {
        if(argc==6 && std::wstring(argv[1])==L"--timing"){
            auto dir=std::filesystem::absolute(L"timing-data");std::filesystem::create_directories(dir);
            SetEnvironmentVariableW(L"DICTATOR_TEST_DATA",dir.c_str());
            auto ini=dir/L"settings.ini";
            WritePrivateProfileStringW(L"Settings",L"Model",std::filesystem::absolute(argv[3]).c_str(),ini.c_str());
            WritePrivateProfileStringW(L"Settings",L"HoldToTalk",L"1",ini.c_str());
            Process app,edit;app.start(L"\""+std::wstring(argv[2])+L"\"",L"DictatorMDWindowsTestWindow",L"Dictator-md");
            edit.start(L"\""+std::wstring(argv[0])+L"\" --editor timing",L"DictatorTestEditor",L"timing");
            SendMessageW(app.window,WM_COMMAND,40003,0);
            auto en=wav(argv[4]),bg=wav(argv[5]);auto mixed=bg;mixed.insert(mixed.end(),en.begin(),en.end());
            auto key=[](bool up){INPUT i{};i.type=INPUT_KEYBOARD;i.ki.wVk=VK_RMENU;i.ki.dwFlags=KEYEVENTF_EXTENDEDKEY|(up?KEYEVENTF_KEYUP:0);i.ki.dwExtraInfo=0xD1C7;check(SendInput(1,&i,sizeof(i))==1,"right alt edge");};
            for(int n=0;n<10;++n){
                int k=n?(n-1)%3:0; auto &clip=k==0?en:k==1?bg:mixed;
                {std::ofstream f(dir/L"timing.f32",std::ios::binary);f.write(reinterpret_cast<const char*>(clip.data()),clip.size()*sizeof(float));}
                SendMessageW(app.window,WM_COMMAND,k==0?142:k==1?143:112,0);
                // Keep the dashboard out of the editor's hit area on small hosted displays.
                ShowWindowAsync(app.window,SW_MINIMIZE);pump(300);
                HWND field=GetDlgItem(edit.window,1);SendMessageW(field,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"prefix "));
                edit.focus();key(false);pump(450);
                check(text(GetDlgItem(app.window,113))==L"Stop and transcribe","global shortcut started recording");
                auto start=GetTickCount64();key(true);
                std::wstring value;
                do {value=text(field);if(value.size()>7)break;pump(10);
                    if(GetTickCount64()-start>2000 && !text(GetDlgItem(app.window,116)).empty() && text(GetDlgItem(app.window,111)).find(L"Use Copy transcript")!=std::wstring::npos)break;
                }while(GetTickCount64()-start<90000);
                if(value.size()<=7)std::cerr<<"No delivery. App status: "<<toUtf8(text(GetDlgItem(app.window,111)))<<" transcript: "<<toUtf8(text(GetDlgItem(app.window,116)))<<std::endl;
                check(value.size()>7,"external editor received text");
                std::cout<<"TIMING "<<n<<" language "<<k<<" ms "<<(GetTickCount64()-start)<<" transcript "<<toUtf8(value.substr(7))<<std::endl;pump(350);
            }
        }else if (argc>=3 && std::wstring(argv[1])==L"--ui") ui(argv[2]);
        else if (argc>=3 && (std::wstring(argv[1])==L"--download" || std::wstring(argv[1])==L"--download-medium")) {
            std::atomic<bool> cancel{false}; std::atomic<int> progress{0}; std::wstring error;
            check(downloadModel(argv[2],cancel,progress,error,std::wstring(argv[1])==L"--download-medium" ? ModelTier::Medium : ModelTier::Small),"production model downloader size and SHA256 verification");
        } else if (argc>=4 && std::wstring(argv[1])==L"--bulgarian") {
            auto audio = wav(argv[3]); DictationPipeline pipeline;
            std::atomic<bool> cancel{false}; std::atomic<int> progress{0};
            if (argc>4) {
                auto before=pipeline.transcribe(wav(argv[4]),argv[2],"en",cancel,progress);
                check(before.error.empty() && before.text.find(L"country")!=std::wstring::npos,"English before Bulgarian on same model");
            }
            auto result = pipeline.transcribe(audio,argv[2],"bg",cancel,progress);
            std::cout << "Bulgarian transcript: " << toUtf8(result.text) << std::endl;
            check(result.error.empty() && result.text.find(L"\u043f\u0440\u043e\u0435\u043a\u0442") != std::wstring::npos,"Bulgarian speech remains Bulgarian and recognizes project");
            insertion(result.text);
            if (argc>4) {
                auto after=pipeline.transcribe(wav(argv[4]),argv[2],"en",cancel,progress);
                check(after.error.empty() && after.text.find(L"country")!=std::wstring::npos,"English remains English after Bulgarian");
                insertion(after.text);
            }
        } else if (argc>=4 && std::wstring(argv[1])==L"--asr") {
            auto audio = wav(argv[3]); DictationPipeline pipeline;
            std::atomic<bool> cancel{false}; std::atomic<int> progress{0};
            for (const auto& language : {"en","auto"}) {
                auto result = pipeline.transcribe(audio,argv[2],language,cancel,progress);
                std::cout << "Transcript: " << toUtf8(result.text) << std::endl;
                check(result.error.empty() && result.text.find(L"country") != std::wstring::npos,"real Whisper recognizes English fixture");
                insertion(result.text);
            }
            cancel=true;
            check(pipeline.transcribe(audio,argv[2],"en",cancel,progress).cancelled,"cancelled transcription cannot produce pasteable text");
            cancel=false;
            std::thread interrupt([&] { Sleep(150); cancel=true; });
            auto cancelled=pipeline.transcribe(audio,argv[2],"en",cancel,progress);
            interrupt.join();
            check(cancelled.cancelled && cancelled.text.empty(),"in-flight recognition abort discards partial output");
        } else {
            check(fromUtf8(toUtf8(L"English \u0411\u044a\u043b\u0433\u0430\u0440\u0438\u044f"))==L"English \u0411\u044a\u043b\u0433\u0430\u0440\u0438\u044f","Unicode round trip");
            AudioCapture capture;
            for (int i=0;i<20;++i) { std::wstring error; check(capture.start(error,true),"audio callback device start"); Sleep(60); auto samples=capture.stop(); check(!samples.empty(),"audio callback captured 16k samples"); }
            DictationPipeline pipeline; std::atomic<bool> cancel{false}; std::atomic<int> progress{0};
            check(!pipeline.transcribe({},L"missing","en",cancel,progress).error.empty(),"empty audio rejected");
            check(!pipeline.transcribe(std::vector<float>(16000),L"missing","bg",cancel,progress).error.empty(),"silence rejected before recognition");
            check(!pipeline.transcribe(std::vector<float>(16000,0.1f),L"missing","en",cancel,progress).error.empty(),"missing model recoverable error");
            HWND shortcuts=CreateWindowExW(0,L"STATIC",L"Shortcut test",0,0,0,1,1,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
            HotkeyManager hotkeys;
            check(hotkeys.registerRightAlt(shortcuts),"Right Alt hook installs without RegisterHotKey modifier failure");
            hotkeys.unregister(shortcuts);
            check(hotkeys.registerF8(shortcuts),"F8 can be selected after launch");
            hotkeys.unregister(shortcuts);
            check(hotkeys.registerCtrlAltSpace(shortcuts),"Ctrl Alt Space can replace shortcut");
            hotkeys.unregister(shortcuts); DestroyWindow(shortcuts);
            unsupportedPatterns();
            insertion(L"English and \u0411\u044a\u043b\u0433\u0430\u0440\u0438\u044f");
        }
    } catch (const std::exception& e) { std::cerr << "FAIL " << e.what() << std::endl; status=1; }
    CoUninitialize(); return status;
}
