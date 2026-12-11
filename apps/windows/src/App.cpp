#include "App.h"
#include "ModelDownload.h"
#include "WindowsIds.h"
#include <commdlg.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <shlobj.h>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <sstream>
#include <cwctype>
#include <ctime>

namespace {
constexpr int NAV_DICTATION = 101, NAV_HISTORY = 102, NAV_SETTINGS = 103;
constexpr int TITLE = 110, STATUS = 111, LANGUAGE = 112, RECORD = 113, CANCEL = 114, COPY = 115, TEXT = 116, METER = 117, RETRY = 118;
constexpr int HISTORY_LIST = 120, HISTORY_TEXT = 121, HISTORY_COPY = 122, HISTORY_CLEAR = 123;
constexpr int MODEL_LABEL = 130, DOWNLOAD = 131, BROWSE = 132, LANGUAGE_LABEL = 133, HISTORY_SAVE = 134, MIC_SETTINGS = 135, HOTKEY_LABEL = 136, UPDATE = 137;
constexpr int LANGUAGE_EN = 142, LANGUAGE_BG = 143;
constexpr UINT WM_WORK_DONE = WM_APP + 2;
constexpr COLORREF BG = RGB(18,20,23), SURFACE = RGB(29,32,36), INK = RGB(237,239,242), MUTED = RGB(160,166,175), YELLOW = RGB(255,209,64);
struct SetupDialogGuard {
    bool& active;
    explicit SetupDialogGuard(bool& value) : active(value) { active=true; }
    ~SetupDialogGuard() { active=false; }
};
HFONT uiFont(int height,int weight) {
    LOGFONTW spec{}; spec.lfHeight=height; spec.lfWeight=weight;
    spec.lfCharSet=DEFAULT_CHARSET; spec.lfQuality=CLEARTYPE_QUALITY; spec.lfPitchAndFamily=FF_SWISS;
    wcscpy_s(spec.lfFaceName,L"Segoe UI");
    HFONT font=CreateFontIndirectW(&spec);
    HDC dc=GetDC(nullptr); auto previous=SelectObject(dc,font);
    wchar_t face[LF_FACESIZE]{}; GetTextFaceW(dc,LF_FACESIZE,face);
    SelectObject(dc,previous); ReleaseDC(nullptr,dc);
    if (_wcsicmp(face,L"Segoe UI") != 0) {
        DeleteObject(font); wcscpy_s(spec.lfFaceName,L"Arial"); font=CreateFontIndirectW(&spec);
    }
    return font;
}
std::wstring windowText(HWND window) {
    std::wstring result(GetWindowTextLengthW(window) + 1, 0);
    GetWindowTextW(window, result.data(), static_cast<int>(result.size()));
    result.resize(wcslen(result.c_str()));
    return result;
}
}

int App::run(HINSTANCE instance, int showCommand) {
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) return 1;
    dataDir_ = std::filesystem::path(local) / L"Dictator-md";
    CoTaskMemFree(local);
#ifdef DICTATOR_TESTING
    wchar_t testDirectory[32768]{};
    if (!GetEnvironmentVariableW(L"DICTATOR_TEST_DATA",testDirectory,32768)) return 1;
    dataDir_ = testDirectory;
    HotkeyManager::testMarker=0xD1C7;
#endif
    std::filesystem::create_directories(dataDir_ / L"Models");
    settingsPath_ = dataDir_ / L"settings.ini";
    wchar_t model[32768]{};
    GetPrivateProfileStringW(L"Settings", L"Model", L"", model, 32768, settingsPath_.c_str());
    model_ = model;
    if (model_.empty() && std::filesystem::exists(dataDir_ / L"Models/ggml-medium-q5_0.bin"))
        model_ = (dataDir_ / L"Models/ggml-medium-q5_0.bin").wstring();
    if (model_.empty() && std::filesystem::exists(dataDir_ / L"Models/ggml-small-q5_1.bin"))
        model_ = (dataDir_ / L"Models/ggml-small-q5_1.bin").wstring();
    int lang = GetPrivateProfileIntW(L"Settings", L"Language", 0, settingsPath_.c_str());
    language_ = lang == 1 ? "en" : lang == 2 ? "bg" : "auto";
    saveHistory_ = GetPrivateProfileIntW(L"Settings", L"SaveHistory", 0, settingsPath_.c_str()) != 0;
    hotkeyChoice_ = GetPrivateProfileIntW(L"Settings", L"Hotkey", 0, settingsPath_.c_str());
    RECT work{}; SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    dpi_ = std::min(static_cast<int>(GetDpiForSystem()),std::min(MulDiv(work.right-work.left,96,900),MulDiv(work.bottom-work.top,96,580)));
#ifdef DICTATOR_TESTING
    wchar_t testDpi[16]{};
    if (GetEnvironmentVariableW(L"DICTATOR_TEST_DPI",testDpi,16)) dpi_=std::clamp(_wtoi(testDpi),96,192);
#endif
    background_ = CreateSolidBrush(BG); surface_ = CreateSolidBrush(SURFACE);
    font_ = uiFont(-px(17),FW_NORMAL);
    titleFont_ = uiFont(-px(28),FW_BOLD);
    smallFont_ = uiFont(-px(14),FW_NORMAL);
    icon_ = static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(1),IMAGE_ICON,256,256,LR_SHARED));
    WNDCLASSW cls{};
    cls.lpfnWndProc = WindowProc; cls.hInstance = instance; cls.lpszClassName = DICTATOR_WINDOW_CLASS;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW); cls.hbrBackground = background_; cls.hIcon = icon_;
    RegisterClassW(&cls);
    window_ = CreateWindowExW(0, cls.lpszClassName, L"Dictator-md", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, std::min(px(1040),static_cast<int>(work.right-work.left)),
        std::min(px(740),static_cast<int>(work.bottom-work.top)), nullptr, nullptr, instance, this);
    if (!window_) return 1;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(window_, 20, &dark, sizeof(dark));
    cls.lpfnWndProc = OverlayProc; cls.lpszClassName = L"DictatorMDRecordingIndicator";
    RegisterClassW(&cls);
    overlay_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, L"",
        WS_POPUP, 0,0,220,44, nullptr,nullptr,instance,this);
    tray_.create(window_, instance, L"");
    ShowWindow(window_, showCommand == SW_SHOWDEFAULT ? SW_SHOWNORMAL : showCommand);
    UpdateWindow(window_);
    loadHistory();
#ifdef DICTATOR_TESTING
    // Seed a completed transcript only in the isolated UI test executable.
    if (!history_.empty()) latestText_ = history_.front();
#endif
    if (hotkeyChoice_) configureHotkey(hotkeyChoice_);
    SetTimer(window_, 1, 100, nullptr);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if(choosingKey_ && (message.message==WM_KEYDOWN || message.message==WM_SYSKEYDOWN)){
            choosingKey_=false; UINT vk=static_cast<UINT>(message.wParam);
            if(vk==VK_MENU) vk=(message.lParam&(1<<24))?VK_RMENU:VK_LMENU;
            if(vk!=VK_ESCAPE) configureHotkey(41000+vk); else setStatus(L"Shortcut unchanged.");
            continue;
        }
        if (!IsDialogMessageW(window_, &message)) { TranslateMessage(&message); DispatchMessageW(&message); }
    }
    cancel_ = true;
    capture_.stop();
    if (worker_.joinable()) worker_.join();
    hotkey_.unregister(window_); tray_.destroy();
    if (IsWindow(overlay_)) DestroyWindow(overlay_);
    DeleteObject(font_); DeleteObject(titleFont_); DeleteObject(smallFont_);
    DeleteObject(background_); DeleteObject(surface_);
    return static_cast<int>(message.wParam);
}

HWND App::add(int id, int page, const wchar_t* type, const wchar_t* text, DWORD style) {
    const bool button = _wcsicmp(type, L"BUTTON") == 0;
    HWND item = CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style |
        (button ? WS_TABSTOP | BS_OWNERDRAW : 0), 0,0,10,10, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(item, WM_SETFONT, reinterpret_cast<WPARAM>(id == TITLE ? titleFont_ : font_), TRUE);
    controls_.push_back({item, page, id});
    return item;
}
HWND App::control(int id) const { for (const auto& c : controls_) if (c.id == id) return c.window; return nullptr; }

void App::createControls() {
    for(int page : {1,3}) {
        HWND picker=add(160+page,page,L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL);
        for(auto name : {L"Today",L"This week",L"Last 7 days",L"This month",L"This year",L"All time"})
            SendMessageW(picker,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        SendMessageW(picker,CB_SETCURSEL,period_,0);
    }
    add(164,1,L"STATIC",L"");
    add(165,3,L"STATIC",L"");
    add(105,-1,L"BUTTON",L"Vocabulary");
    add(150,4,L"STATIC",L"Vocabulary (one term or heard = preferred spelling per line)");
    add(151,4,L"EDIT",L"",WS_TABSTOP|WS_BORDER|ES_MULTILINE|ES_WANTRETURN|ES_AUTOVSCROLL|WS_VSCROLL);
    add(152,4,L"BUTTON",L"Save vocabulary");
    SendMessageW(control(151),EM_SETLIMITTEXT,1024,0);
    { std::ifstream input(dataDir_/L"vocabulary.txt",std::ios::binary);
      std::string bytes((std::istreambuf_iterator<char>(input)),{}); vocabulary_=fromUtf8(bytes);
      SetWindowTextW(control(151),vocabulary_.c_str()); }
    add(104,-1,L"BUTTON",L"Dashboard");
    add(146,3,L"BUTTON",L"Start recording"); add(147,3,L"BUTTON",L"Recent dictations");
    add(145,2,L"BUTTON",L"");
    add(NAV_DICTATION,-1,L"BUTTON",L"Dictation");
    add(NAV_HISTORY,-1,L"BUTTON",L"History");
    add(NAV_SETTINGS,-1,L"BUTTON",L"Settings");
    add(TITLE,-1,L"STATIC",L"Dictation");
    add(STATUS,-1,L"STATIC",L"Ready",SS_LEFT);
    add(LANGUAGE_LABEL,0,L"STATIC",L"Language");
    add(LANGUAGE,0,L"BUTTON",L"Auto");
    add(LANGUAGE_EN,0,L"BUTTON",L"English");
    add(LANGUAGE_BG,0,L"BUTTON",L"Bulgarian");
    add(RECORD,0,L"BUTTON",L"Start recording");
    add(CANCEL,0,L"BUTTON",L"Cancel");
    add(METER,0,PROGRESS_CLASSW,L"",PBS_SMOOTH);
    SetWindowTheme(control(METER),L"",L"");
    SendMessageW(control(METER),PBM_SETBARCOLOR,0,YELLOW);
    SendMessageW(control(METER),PBM_SETBKCOLOR,0,SURFACE);
    add(TEXT,0,L"EDIT",L"",WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL);
    add(COPY,0,L"BUTTON",L"Copy transcript");
    add(RETRY,0,L"BUTTON",L"Retry transcription");
    add(HISTORY_LIST,1,L"LISTBOX",L"",WS_TABSTOP | LBS_NOTIFY | WS_VSCROLL | LBS_NOINTEGRALHEIGHT);
    add(HISTORY_TEXT,1,L"EDIT",L"",WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL);
    add(HISTORY_COPY,1,L"BUTTON",L"Copy selected");
    add(HISTORY_CLEAR,1,L"BUTTON",L"Clear history");
    add(MODEL_LABEL,2,L"STATIC",L"",SS_LEFT);
    add(DOWNLOAD,2,L"BUTTON",L"Download a model...");
    add(BROWSE,2,L"BUTTON",L"Choose local model...");
    add(HOTKEY_LABEL,2,L"STATIC",L"Shortcut: not set");
    add(IDM_DICTATOR_SET_RIGHT_ALT,2,L"BUTTON",L"Right Alt");
    add(IDM_DICTATOR_SET_F8,2,L"BUTTON",L"F8");
    add(IDM_DICTATOR_SET_CTRL_ALT_SPACE,2,L"BUTTON",L"Ctrl+Alt+Space");
    add(IDM_DICTATOR_CLEAR_HOTKEY,2,L"BUTTON",L"Clear shortcut");
    add(HISTORY_SAVE,2,L"BUTTON",L"Save history on this device: Off");
    add(MIC_SETTINGS,2,L"BUTTON",L"Microphone permissions");
    add(173,4,L"BUTTON",L"No suggested terms");
    add(172,1,L"EDIT",L"",WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL);
    SendMessageW(control(172),EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"Search dictations"));
    add(174,2,L"BUTTON",L"Choose key...");
    add(171,-1,L"BUTTON",L"Report a problem");
    add(UPDATE,2,L"BUTTON",L"Check and install update");
    holdMode_=GetPrivateProfileIntW(L"Settings",L"HoldToTalk",0,settingsPath_.c_str())!=0;
    setPage(model_.empty() ? 2 : 3);
    refresh();
    if (model_.empty()) setStatus(L"Download the multilingual model to get started, or choose an existing whisper.cpp model.");
}

void App::layout() {
    RECT r{}; GetClientRect(window_,&r);
    r.right = MulDiv(r.right,96,dpi_); r.bottom = MulDiv(r.bottom,96,dpi_);
    const int left = 220, margin = 28, x = left + margin, width = std::max(320L, r.right - x - margin);
    auto place = [&](int id,int x,int y,int w,int h) { MoveWindow(control(id),px(x),px(y),px(w),px(h),TRUE); };
    place(161,x+width-148,30,148,220); place(163,x+width-148,30,148,220);
    place(164,x,122,width,28); place(165,x,252,width,30);
    place(171,16,408,left-32,36);
    place(105,16,362,left-32,40);
    place(150,x,155,width,32); place(151,x,196,width,r.bottom-284); place(152,x,r.bottom-66,width/2-6,42); place(173,x+width/2+6,r.bottom-66,width/2-6,42);
    place(104,16,170,left-32,40);
    place(146,x,110,(width-12)/2,36); place(147,x+(width-12)/2+12,110,(width-12)/2,36);
    for (int i=0;i<3;++i) place(NAV_DICTATION+i,16,218+i*48,left-32,40);
    place(145,x+(width-12)/2+12,412,(width-12)/2,42);
    place(TITLE,x,30,width,42); place(STATUS,x,82,width,page_==3?24:64);
    place(LANGUAGE_LABEL,x,158,100,26);
    const int languageWidth=(width-104-24)/3;
    place(LANGUAGE,x+104,151,languageWidth,38);
    place(LANGUAGE_EN,x+104+languageWidth+12,151,languageWidth,38);
    place(LANGUAGE_BG,x+104+2*(languageWidth+12),151,languageWidth,38);
    place(RECORD,x,206,(width-12)*2/3,44); place(CANCEL,x+(width-12)*2/3+12,206,(width-12)/3,44);
    place(METER,x,264,width,6);
    place(TEXT,x,292,width,std::max(80L,r.bottom-382));
    place(COPY,x,r.bottom-68,(width-12)/2,42); place(RETRY,x+(width-12)/2+12,r.bottom-68,(width-12)/2,42);
    place(172,x,154,width,28); place(HISTORY_LIST,x,189,width,99);
    place(HISTORY_TEXT,x,304,width,std::max(80L,r.bottom-394));
    place(HISTORY_COPY,x,r.bottom-68,(width-12)/2,42); place(HISTORY_CLEAR,x+(width-12)/2+12,r.bottom-68,(width-12)/2,42);
    place(MODEL_LABEL,x,154,width,70);
    place(DOWNLOAD,x,232,(width-12)/2,44); place(BROWSE,x+(width-12)/2+12,232,(width-12)/2,44);
    place(HOTKEY_LABEL,x,306,width-150,28);place(174,x+width-144,294,144,42);
    place(IDM_DICTATOR_SET_RIGHT_ALT,x,348,(width-36)/4,42);
    place(IDM_DICTATOR_SET_F8,x+(width-36)/4+12,348,(width-36)/4,42);
    place(IDM_DICTATOR_SET_CTRL_ALT_SPACE,x+2*((width-36)/4+12),348,(width-36)/4,42);
    place(IDM_DICTATOR_CLEAR_HOTKEY,x+3*((width-36)/4+12),348,(width-36)/4,42);
    place(HISTORY_SAVE,x,412,(width-12)/2,42);
    place(MIC_SETTINGS,x,476,(width-12)/2,42); place(UPDATE,x+(width-12)/2+12,476,(width-12)/2,42);
    InvalidateRect(window_,nullptr,FALSE);
}

void App::setPage(int page) {
    page_ = page;
    if(page==1 || page==3) updatePeriod();
    for (const auto& c : controls_) ShowWindow(c.window,c.page == -1 || c.page == page ? SW_SHOW : SW_HIDE);
    SetWindowTextW(control(TITLE),page==4 ? L"Vocabulary" : page==3 ? L"Dashboard" : page == 0 ? L"Dictation" : page == 1 ? L"History" : L"Settings");
    InvalidateRect(control(104),nullptr,TRUE); InvalidateRect(control(105),nullptr,TRUE);
    layout();
    for (int i=0;i<3;++i) InvalidateRect(control(NAV_DICTATION+i),nullptr,TRUE);
}
void App::setStatus(const std::wstring& text) { SetWindowTextW(control(STATUS),text.c_str()); }

void App::offerReport(const wchar_t* category) {
    reportCategory_=category;
    SetWindowTextW(control(171),L"Report this issue?");
}
void App::refresh() {
    const bool idle = state_ == State::Ready;
    SetWindowTextW(control(146),state_==State::Recording?L"Stop and transcribe":L"Start recording"); EnableWindow(control(146),idle || state_==State::Recording);
    if (idle) SendMessageW(control(METER),PBM_SETPOS,0,0);
    SetWindowTextW(control(RECORD),state_ == State::Recording ? L"Stop and transcribe" : L"Start recording");
    EnableWindow(control(RECORD),idle || state_ == State::Recording);
    EnableWindow(control(CANCEL),!idle);
    EnableWindow(control(RETRY),idle && !audio_.empty());
    EnableWindow(control(LANGUAGE),idle);
    EnableWindow(control(LANGUAGE_EN),idle);
    EnableWindow(control(LANGUAGE_BG),idle);
    for (int id : std::initializer_list<int>{DOWNLOAD,BROWSE,IDM_DICTATOR_SET_RIGHT_ALT,IDM_DICTATOR_SET_F8,IDM_DICTATOR_SET_CTRL_ALT_SPACE,IDM_DICTATOR_CLEAR_HOTKEY})
        EnableWindow(control(id),idle);
    SetWindowTextW(control(DOWNLOAD),state_ == State::Downloading ? L"Cancel download" : L"Download a model...");
    EnableWindow(control(DOWNLOAD),idle || state_ == State::Downloading);
    SetWindowTextW(control(HISTORY_SAVE),saveHistory_ ? L"Save history on this device: On" : L"Save history on this device: Off");
    const std::wstring model = model_.empty() ? L"Local model\r\nNot downloaded" : L"Local model\r\n" + std::filesystem::path(model_).filename().wstring();
    SetWindowTextW(control(MODEL_LABEL),model.c_str());
    SetWindowTextW(control(HOTKEY_LABEL),(L"Shortcut: " + (hotkey_.activeHotkeyLabel().empty() ? std::wstring(L"not set") : hotkey_.activeHotkeyLabel())).c_str());
    SetWindowTextW(control(145),holdMode_ ? L"Shortcut mode: Hold" : L"Shortcut mode: Toggle");
    if (overlay_) {
        if (state_ == State::Recording || state_ == State::Transcribing) {
            MONITORINFO info{sizeof(info)};
            GetMonitorInfoW(MonitorFromWindow(target_.foregroundWindow ? target_.foregroundWindow : window_,MONITOR_DEFAULTTOPRIMARY),&info);
            SetWindowPos(overlay_,HWND_TOPMOST,(info.rcWork.left+info.rcWork.right-px(220))/2,info.rcWork.bottom-px(62),px(220),px(44),SWP_NOACTIVATE|SWP_SHOWWINDOW);
            SetWindowRgn(overlay_,nullptr,FALSE);
            InvalidateRect(overlay_,nullptr,TRUE);
        } else positionNode();
    }
}

void App::positionNode() {
    MONITORINFO mon{sizeof(mon)}; GetMonitorInfoW(MonitorFromWindow(GetForegroundWindow(),MONITOR_DEFAULTTOPRIMARY),&mon);
    int cx=(mon.rcWork.left+mon.rcWork.right)/2, bottom=mon.rcWork.bottom-px(6);
    POINT cursor{}; GetCursorPos(&cursor);
    const int expanded=latestText_.empty()?220:400;
    RECT region{cx-px(nodeExpanded_?expanded/2:32),bottom-px(nodeExpanded_?42:6),cx+px(nodeExpanded_?expanded/2:32),bottom};
    nodeExpanded_=PtInRect(&region,cursor)!=FALSE;
    int w=px(nodeExpanded_?expanded:64),h=px(nodeExpanded_?42:6);
    RECT old{}; GetWindowRect(overlay_,&old);
    if(!IsWindowVisible(overlay_) || old.left!=cx-w/2 || old.top!=bottom-h || old.right-old.left!=w) {
        SetWindowPos(overlay_,HWND_TOPMOST,cx-w/2,bottom-h,w,h,SWP_SHOWWINDOW|SWP_NOACTIVATE);
        SetWindowRgn(overlay_,CreateRoundRectRgn(0,0,w+1,h+1,h,h),TRUE);
        InvalidateRect(overlay_,nullptr,TRUE);
    }
}
static std::wstring dayKey(const tm& day) {
    wchar_t key[16]{}; wcsftime(key,16,L"%Y-%m-%d",&day); return key;
}
void App::suggestTerms(const std::wstring& transcript) {
    // Learning is session-only unless the user chooses to save a term.
    std::wistringstream words(transcript); std::wstring term;
    for(;words>>term;){
        while(!term.empty() && wcschr(L".,;:!?",term.back())) term.pop_back();
        if(term.size()<3 || term.size()>48 || term==suggested_ || vocabulary_.find(term)!=std::wstring::npos) continue;
        WORD kind=0; GetStringTypeW(CT_CTYPE1,term.data(),1,&kind); if(!(kind&C1_UPPER)) continue;
        if(std::any_of(history_.begin(),history_.end(),[&](const std::wstring& prior){
            std::wistringstream tokens(prior); std::wstring t; while(tokens>>t){while(!t.empty() && wcschr(L".,;:!?",t.back()))t.pop_back(); if(t==term)return true;}return false;
        })){suggested_=term; SetWindowTextW(control(173),(L"Review: "+term).c_str()); break;}
    }
}
void App::recordActivity() {
    time_t now=time(nullptr); tm local{}; localtime_s(&local,&now);
    auto section=dayKey(local); int words=0; bool word=false;
    for(wchar_t c:latestText_) { bool next=!iswspace(c); if(next&&!word) ++words; word=next; }
    auto path=dataDir_/L"activity.ini";
    auto add=[&](const wchar_t* key,int n) {
        auto total=GetPrivateProfileIntW(section.c_str(),key,0,path.c_str())+n;
        WritePrivateProfileStringW(section.c_str(),key,std::to_wstring(total).c_str(),path.c_str());
    };
    add(L"Words",words); add(L"Captures",1); add(L"Seconds",static_cast<int>(audio_.size()/16000));
    InvalidateRect(window_,nullptr,FALSE);
}
void App::updatePeriod() {
    time_t now=time(nullptr); tm today{}; localtime_s(&today,&now);
    auto end=dayKey(today); tm first=today; first.tm_hour=12; first.tm_isdst=-1;
    if(period_==1) first.tm_mday-=(first.tm_wday+6)%7;
    if(period_==2) first.tm_mday-=6;
    if(period_==3 || period_==4) first.tm_mday=1;
    if(period_==4) first.tm_mon=0;
    mktime(&first); auto start=period_==5 ? std::wstring{} : dayKey(first);
    auto file=dataDir_/L"activity.ini";
    std::vector<wchar_t> sections(1024);
    while(GetPrivateProfileSectionNamesW(sections.data(),static_cast<DWORD>(sections.size()),file.c_str())==sections.size()-2) sections.resize(sections.size()*2);
    long long words=0,seconds=0,captures=0;
    buckets_.clear();
    tm cursor=first;
    int n=period_==0?1:period_==1||period_==2?7:period_==3?31:period_==4?12:0;
    for(int i=0;i<n;++i){
        if(period_==3 && cursor.tm_mon!=today.tm_mon) break;
        auto k=dayKey(cursor); buckets_.push_back({period_==4?k.substr(0,7):k,0});
        if(period_==4) cursor.tm_mon++; else cursor.tm_mday++;
        cursor.tm_isdst=-1; mktime(&cursor);
    }
    for(auto key=sections.data();*key;key+=wcslen(key)+1) {
        if(start.compare(key)>0 || end.compare(key)<0) continue;
        auto v=GetPrivateProfileIntW(key,L"Words",0,file.c_str()); words+=v;
        auto bucket=std::wstring(key).substr(0,period_==5?4:period_==4?7:10);
        auto it=std::find_if(buckets_.begin(),buckets_.end(),[&](const auto& pair){return pair.first==bucket;});
        if(it!=buckets_.end()) it->second+=v; else if(period_==5) buckets_.push_back({bucket,v});
        seconds+=GetPrivateProfileIntW(key,L"Seconds",0,file.c_str());
        captures+=GetPrivateProfileIntW(key,L"Captures",0,file.c_str());
    }
    auto summary=std::to_wstring(words)+L" words   |   "+std::to_wstring(captures)+L" dictations   |   "+std::to_wstring(seconds?words*60/seconds:0)+L" WPM";
    rangeWords_=words; rangeSeconds_=seconds; rangeCaptures_=captures; std::sort(buckets_.begin(),buckets_.end());
    InvalidateRect(window_,nullptr,TRUE);
    for(int id : {164,165}) SetWindowTextW(control(id),summary.c_str());
    for(int id : {161,163}) SendMessageW(control(id),CB_SETCURSEL,period_,0);
}
void App::paintDashboard(HDC dc) {
    RECT client{}; GetClientRect(window_,&client);
    int x=px(248), width=client.right-x-px(28), gap=px(12);
    // Paint from the same period snapshot used by History.
    auto label=[&](RECT r,const std::wstring& s,HFONT font,COLORREF color){
        SelectObject(dc,font); SetBkMode(dc,TRANSPARENT); SetTextColor(dc,color); DrawTextW(dc,s.c_str(),-1,&r,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS);
    };
    const wchar_t* names[]={L"Today's words",L"Weekly words",L"Average WPM",L"Dictations"};
    names[0]=L"Words"; names[1]=L"Speaking minutes";
    long long values[]={rangeWords_,rangeSeconds_/60,rangeSeconds_?60*rangeWords_/rangeSeconds_:0,rangeCaptures_};
    for(int i=0;i<4;i++){RECT r{x+i*(width+gap)/4,px(155),x+(i+1)*(width+gap)/4-gap,px(246)};
        FillRect(dc,&r,surface_); InflateRect(&r,-px(10),-px(10)); label(r,names[i],smallFont_,MUTED); r.top+=px(26);label(r,std::to_wstring(values[i]),titleFont_,INK);}
    RECT chart{x,px(288),client.right-px(28),client.bottom-px(28)}; FillRect(dc,&chart,surface_);
    InflateRect(&chart,-px(16),-px(16)); label(chart,L"Activity",font_,INK);
    const wchar_t* days[]={L"Mon",L"Tue",L"Wed",L"Thu",L"Fri",L"Sat",L"Sun"};
    if(period_==3 && !buckets_.empty()){
        time_t now=time(nullptr); tm first{}; localtime_s(&first,&now); first.tm_mday=1; first.tm_isdst=-1; mktime(&first);
        int start=(first.tm_wday+6)%7, top=chart.top+px(45), rows=(start+int(buckets_.size())+6)/7;
        int cw=(chart.right-chart.left)/7, ch=(chart.bottom-top)/rows;
        for(int i=0;i<7;i++){RECT r{chart.left+i*cw,top-px(21),chart.left+(i+1)*cw,top};label(r,days[i],smallFont_,MUTED);}
        for(int i=0;i<int(buckets_.size());++i){
            int slot=start+i,x0=chart.left+(slot%7)*cw,y0=top+(slot/7)*ch;
            RECT r{x0,y0,x0+cw-2,y0+ch-2};FillRect(dc,&r,background_);
            r.left+=px(3); label(r,std::to_wstring(i+1),smallFont_,MUTED);
            if(ch>=px(32)) r.top+=px(15); else r.left+=px(23);
            label(r,std::to_wstring(buckets_[i].second),smallFont_,YELLOW);
        }
        return;
    }
    HBRUSH yellow=CreateSolidBrush(YELLOW);
    long long maximum=1; for(const auto& b:buckets_) maximum=std::max(maximum,b.second);
    if(buckets_.empty()){RECT empty=chart;empty.top+=px(46); label(empty,L"No activity yet",smallFont_,MUTED);}
    for(int i=0;i<static_cast<int>(buckets_.size());i++){int step=(chart.right-chart.left)/static_cast<int>(buckets_.size());
        int left=chart.left+i*step,base=chart.bottom-px(25);
        int h=static_cast<int>((base-chart.top-px(55))*buckets_[i].second/maximum);
        RECT bar{left,base-h,left+std::max(1,std::min(px(24),step-2)),base};FillRect(dc,&bar,yellow);
        RECT lab{left,base+px(5),left+step,chart.bottom};
        auto name=buckets_[i].first; if(period_==1) name=days[i]; else if(period_!=5) name=name.substr(name.size()-2);
        if(step>=px(32)||i%3==0) label(lab,name,smallFont_,MUTED);
        if(step>=px(32)){lab.top=base-h-px(20);label(lab,std::to_wstring(buckets_[i].second),smallFont_,INK);}}
    DeleteObject(yellow);
}

void App::saveSettings() {
    WritePrivateProfileStringW(L"Settings",L"Model",model_.c_str(),settingsPath_.c_str());
    WritePrivateProfileStringW(L"Settings",L"Language",language_ == "en" ? L"1" : language_ == "bg" ? L"2" : L"0",settingsPath_.c_str());
    WritePrivateProfileStringW(L"Settings",L"SaveHistory",saveHistory_ ? L"1" : L"0",settingsPath_.c_str());
    WritePrivateProfileStringW(L"Settings",L"Hotkey",std::to_wstring(hotkeyChoice_).c_str(),settingsPath_.c_str());
}

void App::toggleRecording(FocusTarget target) {
    if (setupDialog_) return;
    if (state_ == State::Recording) {
        audio_ = capture_.stop();
#ifdef DICTATOR_TESTING
        std::ifstream fixture(dataDir_ / L"timing.f32",std::ios::binary|std::ios::ate);
        if(fixture && fixture.tellg()>0 && fixture.tellg()<32000000) {
            audio_.resize(static_cast<size_t>(fixture.tellg())/sizeof(float));
            fixture.seekg(0);fixture.read(reinterpret_cast<char*>(audio_.data()),audio_.size()*sizeof(float));
        }
#endif
        MessageBeep(MB_OK);
        beginTranscription();
        return;
    }
    if (state_ != State::Ready) return;
    if (model_.empty() || !std::filesystem::exists(model_)) {
        setPage(2); setStatus(L"Choose or download a model before recording."); return;
    }
    if (target.password) { setStatus(L"Recording into password fields is disabled."); return; }
    if (target.processId == GetCurrentProcessId()) target = {};
    target_ = target;
    target_.clipboardSequence = GetClipboardSequenceNumber();
    std::wstring error;
#ifdef DICTATOR_TESTING
    constexpr bool nullDevice=true;
#else
    constexpr bool nullDevice=false;
#endif
    try { if (!capture_.start(error,nullDevice)) { setStatus(error); offerReport(L"Microphone"); return; } }
    catch (...) { setStatus(L"Not enough resources to start recording. Close unused apps and try again."); return; }
    audio_.clear();
    state_ = State::Recording; started_ = GetTickCount64();
    setStatus(L"Recording"); refresh(); MessageBeep(MB_OK);
}

static std::wstring vocabularyText(const std::wstring& terms,std::wstring* transcript=nullptr) {
    std::wistringstream lines(terms); std::wstring line,hints;
    while(std::getline(lines,line)) {
        auto trim=[](std::wstring s){auto a=s.find_first_not_of(L" \t\r");return a==s.npos?std::wstring{}:s.substr(a,s.find_last_not_of(L" \t\r")-a+1);};
        auto eq=line.find(L'='); auto preferred=trim(eq==line.npos?line:line.substr(eq+1));
        if(preferred.empty()) continue;
        hints+=preferred+L", ";
        if(!transcript||eq==line.npos) continue;
        auto from=trim(line.substr(0,eq)); if(from.empty()) continue;
        auto word=[](wchar_t c){WORD t=0;GetStringTypeW(CT_CTYPE1,&c,1,&t);return c==L'_' || (t&(C1_ALPHA|C1_DIGIT));};
        size_t pos=0; while((pos=transcript->find(from,pos))!=line.npos){
            size_t end=pos+from.size();
            if((pos && word((*transcript)[pos-1]))||(end<transcript->size() && word((*transcript)[end]))){pos=end;continue;}
            transcript->replace(pos,from.size(),preferred); pos+=preferred.size();
        }
    }
    return hints;
}
void App::beginTranscription() {
    if (worker_.joinable()) worker_.join();
    state_ = State::Transcribing; cancel_ = false; completed_ = false; progress_ = 0;
    const auto model = model_; const auto language = language_;
    refresh(); setStatus(L"Loading local model and transcribing...");
    worker_ = std::thread([this,model,language,vocabulary=toUtf8(vocabularyText(vocabulary_))] {
        try { result_ = pipeline_.transcribe(audio_,model,language,cancel_,progress_,vocabulary); }
        catch (const std::exception&) { result_ = {}; result_.error = L"Transcription could not finish. Check memory and try a smaller model."; }
        catch (...) { result_ = {}; result_.error = L"Unexpected transcription error. Your previous transcripts are still available."; }
        completed_.store(true);
        PostMessageW(window_,WM_WORK_DONE,0,0);
    });
}

void App::download() {
    if (state_ != State::Ready || setupDialog_) return;
    TASKDIALOG_BUTTON choices[] = {
        {1001,L"Small - 190 MB\nFaster, with lower memory use. English and Bulgarian."},
        {1002,L"Medium - 539 MB\nHigher accuracy, recommended for Bulgarian. Slower on older CPUs."}
    };
    TASKDIALOGCONFIG dialog{sizeof(dialog)};
    dialog.hwndParent=window_; dialog.dwFlags=TDF_USE_COMMAND_LINKS|TDF_ALLOW_DIALOG_CANCELLATION;
    dialog.pszWindowTitle=L"Download a local model"; dialog.pszMainInstruction=L"Choose your recognition model";
    dialog.pszContent=L"Downloaded from Hugging Face and SHA-256 verified. Recognition runs offline. No audio is uploaded.";
    dialog.cButtons=2; dialog.pButtons=choices; dialog.nDefaultButton=language_ == "en" ? 1001 : 1002;
    int choice=0;
    {
        SetupDialogGuard guard(setupDialog_);
        if (FAILED(TaskDialogIndirect(&dialog,&choice,nullptr,nullptr)) || (choice != 1001 && choice != 1002)) return;
    }
    const ModelTier tier=choice == 1002 ? ModelTier::Medium : ModelTier::Small;
    if (worker_.joinable()) worker_.join();
    state_ = State::Downloading; cancel_ = false; completed_ = false; progress_ = 0; refresh();
    const auto destination = dataDir_ / L"Models" / modelFileName(tier);
    worker_ = std::thread([this,destination,tier] {
        result_ = {};
        try { if (downloadModel(destination,cancel_,progress_,result_.error,tier)) result_.text = destination.wstring(); }
        catch (...) { result_.error = L"Download failed. Check free disk space and try again."; }
        result_.cancelled = cancel_.load(); completed_.store(true); PostMessageW(window_,WM_WORK_DONE,0,0);
    });
}

void App::finishWork() {
    if (!completed_.exchange(false)) return;
    if (worker_.joinable()) worker_.join();
    const bool downloading = state_ == State::Downloading;
    state_ = State::Ready;
    if (closing_) { DestroyWindow(window_); return; }
    if (result_.cancelled || cancel_) { if (!downloading) audio_.clear(); setStatus(L"Cancelled. Previous transcripts are unchanged."); }
    else if (!result_.error.empty()) {setStatus(result_.error);offerReport(downloading?L"Model-download":L"Transcription");}
    else if (downloading) {
        model_ = result_.text; saveSettings(); setPage(0); setStatus(L"Model ready. Choose a language and start recording.");
    } else if (!result_.text.empty()) {
        latestText_ = result_.text;
        vocabularyText(vocabulary_,&latestText_);
        recordActivity(); updatePeriod();
        SetWindowTextW(control(TEXT),latestText_.c_str());
        suggestTerms(latestText_);
        const bool saved = remember(latestText_);
        std::wstring reason;
        const bool sent = injector_.insertText(target_,latestText_,window_,&reason);
        setStatus(sent ? L"Paste sent to the original field. Your transcript is also available below and in History."
                      : L"Transcript ready. " + reason + L" Use Copy transcript or History.");
        if (!saved) setStatus(L"Transcript retained in this session, but disk history could not be saved. Copy it before closing the app.");
        if(!saved) offerReport(L"History"); else if(!sent && target_.foregroundWindow) offerReport(L"Paste");
        audio_.clear();
        MessageBeep(MB_OK);
    }
    refresh();
}

void App::cancelWork() {
    if (state_ == State::Recording) { capture_.stop(); audio_.clear(); state_ = State::Ready; setStatus(L"Recording cancelled."); refresh(); }
    else if (state_ != State::Ready) { cancel_ = true; setStatus(L"Cancelling..."); }
}

void App::selectModel() {
    if (state_ != State::Ready || setupDialog_) return;
    wchar_t path[32768]{};
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner = window_; dialog.lpstrFilter = L"Whisper GGML models (*.bin)\0*.bin\0\0";
    dialog.lpstrFile = path; dialog.nMaxFile = 32768; dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    SetupDialogGuard guard(setupDialog_);
    if (GetOpenFileNameW(&dialog)) { model_ = path; saveSettings(); refresh(); setStatus(L"Model selected. It will load on the next transcription."); }
}

void App::configureHotkey(int id) {
    if (state_ != State::Ready || setupDialog_) return;
    bool ok = true;
    if (id == IDM_DICTATOR_CLEAR_HOTKEY) hotkey_.unregister(window_);
    else if(id>41000 && id<=41254){
        UINT vk=id-41000; wchar_t name[64]{}; auto scan=MapVirtualKeyW(vk,MAPVK_VK_TO_VSC_EX);
        GetKeyNameTextW(((scan&255)<<16)|((scan&0xff00)?1<<24:0),name,64);
        ok=hotkey_.registerKey(window_,vk,*name?name:L"Custom key");
    }
    else if (id == IDM_DICTATOR_SET_RIGHT_ALT) ok = hotkey_.registerRightAlt(window_);
    else if (id == IDM_DICTATOR_SET_F8) ok = hotkey_.registerF8(window_);
    else if (id == IDM_DICTATOR_SET_CTRL_ALT_SPACE) ok = hotkey_.registerCtrlAltSpace(window_);
    else return;
    hotkeyChoice_ = ok && id != IDM_DICTATOR_CLEAR_HOTKEY ? id : 0;
    saveSettings(); refresh();
    setStatus(ok ? L"Shortcut updated. Press once to record and again to transcribe."
                 : L"That shortcut is unavailable. The app still works; choose another or use Start recording.");
}

bool App::remember(const std::wstring& text) {
    history_.insert(history_.begin(),text);
    std::wstring preview = text.substr(0,100);
    std::replace(preview.begin(),preview.end(),L'\n',L' ');
    if(windowText(control(172)).empty()) SendMessageW(control(HISTORY_LIST),LB_INSERTSTRING,0,reinterpret_cast<LPARAM>(preview.c_str()));
    else command(172,EN_CHANGE);
    if (saveHistory_) {
        try {
            std::filesystem::create_directories(dataDir_ / L"History");
            FILETIME time{}; GetSystemTimeAsFileTime(&time);
            ULARGE_INTEGER stamp{}; stamp.LowPart = time.dwLowDateTime; stamp.HighPart = time.dwHighDateTime;
            std::ofstream file(dataDir_ / L"History" / (std::to_wstring(stamp.QuadPart) + L".txt"),std::ios::binary);
            file << toUtf8(text);
            if (!file) return false;
        } catch (...) { return false; }
    }
    return true;
}

void App::loadHistory() {
    if (!saveHistory_) return;
    std::error_code error;
    std::vector<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::directory_iterator(dataDir_ / L"History",error))
        if (entry.path().extension() == L".txt") paths.push_back(entry.path());
    std::sort(paths.begin(),paths.end());
    const bool saving = saveHistory_; saveHistory_ = false;
    for (const auto& path : paths) {
        if (std::filesystem::file_size(path,error) > 2 * 1024 * 1024) continue;
        std::ifstream file(path,std::ios::binary);
        std::string bytes((std::istreambuf_iterator<char>(file)),{});
        if (!bytes.empty()) remember(fromUtf8(bytes));
    }
    saveHistory_ = saving;
}

void App::command(int id, int notification) {
    if (id >= NAV_DICTATION && id <= NAV_SETTINGS) { setPage(id - NAV_DICTATION); return; }
    switch (id) {
    case 161: case 163:
        if(notification==CBN_SELCHANGE) { auto selected=SendMessageW(control(id),CB_GETCURSEL,0,0);
            if(selected>=0 && selected<=5) {period_=static_cast<int>(selected); updatePeriod();} }
        break;
    case 173: if(!suggested_.empty()){
        auto draft=windowText(control(151)); auto next=draft+(draft.empty()?L"":L"\r\n")+suggested_;
        if(next.size()>1024){setStatus(L"Vocabulary is full. Remove a term before adding another.");break;}
        SetWindowTextW(control(151),next.c_str()); suggested_.clear();SetWindowTextW(control(173),L"No suggested terms");
        setStatus(L"Term added to draft. Select Save vocabulary to use it.");
    } break;
    case 174: if(state_==State::Ready){choosingKey_=true;setStatus(L"Press a key, or Escape to cancel.");}break;
    case 171: {
        const auto category=reportCategory_.empty()?std::wstring(L"General"):reportCategory_;
        auto preview=L"Open a public GitHub issue draft?\n\nIncluded: Windows / "+category+
            L"\n\nNo audio, transcript, clipboard, logs or device identifiers are included. Review the draft on GitHub before submitting.";
        if(MessageBoxW(window_,preview.c_str(),L"Report a problem",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES) {
            auto url=L"https://github.com/AdSaver-Labs/Dictator-md/issues/new?title=Windows%20-%20"+category;
            if(reinterpret_cast<INT_PTR>(ShellExecuteW(window_,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
                setStatus(L"Browser unavailable. Open the Dictator-md GitHub Issues page to report this problem.");
        }
        break;
    }
    case 105: setPage(4); break;
    case 152: {
        auto updated=windowText(control(151)); auto tmp=dataDir_/L"vocabulary.tmp";
        std::ofstream out(tmp,std::ios::binary); out<<toUtf8(updated); out.close();
        if(!out || !MoveFileExW(tmp.c_str(),(dataDir_/L"vocabulary.txt").c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
            setStatus(L"Vocabulary could not be saved."); break;
        }
        vocabulary_=updated; setStatus(L"Vocabulary saved for your next transcription."); break;
    }
    case 104: setPage(3); break;
    case 146: toggleRecording({}); break;
    case 147: setPage(1); break;
    case 145: if(state_==State::Ready){holdMode_=!holdMode_; WritePrivateProfileStringW(L"Settings",L"HoldToTalk",holdMode_?L"1":L"0",settingsPath_.c_str()); refresh();} break;
    case RECORD: toggleRecording({}); break;
    case IDM_DICTATOR_TEST_INSERT: toggleRecording(trayTarget_); break;
    case CANCEL: cancelWork(); break;
    case COPY: setStatus(TextInjector::putUnicodeTextOnClipboard(windowText(control(TEXT)),window_) ? L"Transcript copied." : L"Clipboard is busy or transcript is empty. Try again."); break;
    case RETRY: if (state_ == State::Ready && !audio_.empty()) { target_ = {}; target_.clipboardSequence = GetClipboardSequenceNumber(); beginTranscription(); } break;
    case LANGUAGE: case LANGUAGE_EN: case LANGUAGE_BG:
        if (state_ == State::Ready) {
            language_ = id == LANGUAGE_EN ? "en" : id == LANGUAGE_BG ? "bg" : "auto"; saveSettings();
            for (int language : {LANGUAGE,LANGUAGE_EN,LANGUAGE_BG}) InvalidateRect(control(language),nullptr,TRUE);
        } break;
    case DOWNLOAD: if (state_ == State::Downloading) cancelWork(); else download(); break;
    case BROWSE: selectModel(); break;
    case HISTORY_SAVE: saveHistory_ = !saveHistory_; saveSettings(); refresh(); break;
    case 172: if(notification==EN_CHANGE) {
        auto query=windowText(control(172)); HWND list=control(HISTORY_LIST);
        SendMessageW(list,LB_RESETCONTENT,0,0); SetWindowTextW(control(HISTORY_TEXT),L"");
        for(size_t i=0;i<history_.size();++i){
            auto& entry=history_[i];
            if(!query.empty() && FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,entry.c_str(),-1,query.c_str(),-1,nullptr,nullptr,nullptr,0)<0) continue;
            auto preview=entry.substr(0,100); auto row=SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(preview.c_str()));
            SendMessageW(list,LB_SETITEMDATA,row,i);
        }
    } break;
    case HISTORY_LIST: if (notification == LBN_SELCHANGE) {
        const auto index = static_cast<size_t>(SendMessageW(control(HISTORY_LIST),LB_GETCURSEL,0,0));
        auto source=windowText(control(172)).empty()?index:static_cast<size_t>(SendMessageW(control(HISTORY_LIST),LB_GETITEMDATA,index,0));
        if (source < history_.size()) SetWindowTextW(control(HISTORY_TEXT),history_[source].c_str());
    } break;
    case HISTORY_COPY: setStatus(TextInjector::putUnicodeTextOnClipboard(windowText(control(HISTORY_TEXT)),window_) ? L"Copied." : L"Select a transcript first, or retry if the clipboard is busy."); break;
    case HISTORY_CLEAR:
        if (MessageBoxW(window_,L"Delete this app's saved and session transcript history?",L"Clear history",MB_YESNO|MB_ICONQUESTION) == IDYES) {
            std::error_code e; std::filesystem::remove_all(dataDir_ / L"History",e);
            suggested_.clear(); SetWindowTextW(control(173),L"No suggested terms");
            history_.clear(); SendMessageW(control(HISTORY_LIST),LB_RESETCONTENT,0,0); SetWindowTextW(control(HISTORY_TEXT),L"");
            setStatus(e ? L"Session history cleared, but saved files could not be deleted." : L"History cleared.");
        } break;
    case MIC_SETTINGS: ShellExecuteW(window_,L"open",L"ms-settings:privacy-microphone",nullptr,nullptr,SW_SHOWNORMAL); break;
    case UPDATE: {
        if(state_!=State::Ready){setStatus(L"Finish recording or downloading before updating.");break;}
        wchar_t exe[32768]{},system[MAX_PATH]{}; GetModuleFileNameW(nullptr,exe,32768); GetSystemDirectoryW(system,MAX_PATH);
        auto script=std::filesystem::path(exe).parent_path()/L"Update.ps1";
        if(!std::filesystem::exists(script)){setStatus(L"Update helper missing. Extract the entire release zip.");offerReport(L"Update");break;}
        auto powershell=std::filesystem::path(system)/L"WindowsPowerShell/v1.0/powershell.exe";
        auto args=L"-NoProfile -File \""+script.wstring()+L"\" -AppPid "+std::to_wstring(GetCurrentProcessId());
        if(reinterpret_cast<INT_PTR>(ShellExecuteW(window_,L"open",powershell.c_str(),args.c_str(),nullptr,SW_SHOWNORMAL))<=32){setStatus(L"Windows could not start the updater.");offerReport(L"Update");}
        break;
    }
    case IDM_DICTATOR_SHOW_STATUS: ShowWindow(window_,SW_RESTORE); SetForegroundWindow(window_); break;
    case IDM_DICTATOR_EXIT: PostMessageW(window_,WM_CLOSE,0,0); break;
    default: configureHotkey(id); break;
    }
}

void App::drawButton(const DRAWITEMSTRUCT& item) {
    RECT r = item.rcItem;
    const int id = static_cast<int>(item.CtlID);
    FillRect(item.hDC,&r,id >= NAV_DICTATION && id <= NAV_SETTINGS ? surface_ : background_);
    const bool accent = id == RECORD || id==146 || id == DOWNLOAD || id == NAV_DICTATION + page_ ||
        (id == LANGUAGE && language_ == "auto") || (id == LANGUAGE_EN && language_ == "en") || (id == LANGUAGE_BG && language_ == "bg");
    const bool enabled = !(item.itemState & ODS_DISABLED);
    COLORREF color = accent && enabled ? YELLOW : SURFACE;
    if (item.itemState & ODS_SELECTED) color = accent ? RGB(220,177,44) : RGB(45,49,56);
    HBRUSH brush = CreateSolidBrush(color); HPEN pen = CreatePen(PS_SOLID,1,accent ? color : RGB(53,57,64));
    auto oldBrush = SelectObject(item.hDC,brush); auto oldPen = SelectObject(item.hDC,pen);
    RoundRect(item.hDC,r.left,r.top,r.right,r.bottom,12,12);
    SelectObject(item.hDC,oldBrush); SelectObject(item.hDC,oldPen); DeleteObject(brush); DeleteObject(pen);
    SetBkMode(item.hDC,TRANSPARENT); SetTextColor(item.hDC,!enabled ? MUTED : accent ? BG : INK);
    SelectObject(item.hDC,font_);
    auto text = windowText(item.hwndItem);
    InflateRect(&r,-8,-4);
    DrawTextW(item.hDC,text.c_str(),-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    if (item.itemState & ODS_FOCUS) { InflateRect(&r,-2,-2); DrawFocusRect(item.hDC,&r); }
}

LRESULT CALLBACK App::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        app->window_ = window; SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(app));
    }
    if (!app) return DefWindowProcW(window,message,wParam,lParam);
    switch (message) {
    case WM_CREATE: app->createControls(); return 0;
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lParam); info->ptMinTrackSize = {app->px(900),app->px(580)}; return 0;
    }
    case WM_SIZE: app->layout(); return 0;
    case WM_COMMAND: app->command(LOWORD(wParam),HIWORD(wParam)); return 0;
    case WM_HOTKEY:
        if(wParam==ID_DICTATOR_HOTKEY && !app->setupDialog_ && !app->held_) {
            if(app->choosingKey_ || (app->holdMode_ && (app->hotkeyChoice_==IDM_DICTATOR_SET_RIGHT_ALT || app->hotkeyChoice_>41000))) return 0;
            const bool start=app->state_==State::Ready;
            app->toggleRecording(start ? app->focus_.captureCurrentTarget() : FocusTarget{});
            app->held_=start && app->holdMode_ && app->state_==State::Recording;
        } return 0;
    case WM_APP+7:
        if(app->choosingKey_)return 0;
        if(app->holdMode_ && app->state_==State::Recording && app->latched_) {
            app->latched_=false; app->toggleRecording({}); return 0;
        }
        if(app->holdMode_ && app->state_==State::Recording && matchesDoubleTap(app->pendingRelease_,GetTickCount64())) {
            app->pendingRelease_=0; app->latched_=true; return 0;
        }
        if(app->holdMode_ && !app->held_ && app->state_==State::Ready && !app->setupDialog_) {
            app->toggleRecording(app->focus_.captureCurrentTarget()); app->held_=app->state_==State::Recording;
        } return 0;
    case WM_APP+8:
        if(app->holdMode_ && app->held_ && app->state_==State::Recording){
            app->held_=false;
            if(wParam) app->cancelWork();
            else if(GetTickCount64()-app->started_<220) app->pendingRelease_=GetTickCount64()+GetDoubleClickTime();
            else app->toggleRecording({});
        } return 0;
    case WM_WORK_DONE: app->finishWork(); return 0;
    case WM_TIMER:
        if(app->state_!=State::Recording){app->held_=false;app->latched_=false;app->pendingRelease_=0;}
        if(app->pendingRelease_ && GetTickCount64()>=app->pendingRelease_){app->pendingRelease_=0;app->toggleRecording({});}
        if(app->held_ && app->hotkeyChoice_!=IDM_DICTATOR_SET_RIGHT_ALT && app->hotkeyChoice_<41000) {
            int key=app->hotkeyChoice_==IDM_DICTATOR_SET_F8 ? VK_F8 : app->hotkeyChoice_==IDM_DICTATOR_SET_RIGHT_ALT ? VK_RMENU : VK_SPACE;
            if(!(GetAsyncKeyState(key)&0x8000) || app->state_!=State::Recording) {
                app->held_=false; if(app->state_==State::Recording) app->toggleRecording({});
            }
        }
        if(app->state_==State::Ready) app->positionNode();
        if (app->completed_) app->finishWork();
        if (app->state_ == State::Recording) {
            const auto seconds = (GetTickCount64()-app->started_)/1000;
            app->setStatus(L"Recording  " + std::to_wstring(seconds/60) + L":" + (seconds%60 < 10 ? L"0" : L"") + std::to_wstring(seconds%60));
            SendMessageW(app->control(METER),PBM_SETPOS,static_cast<int>(std::min(1.0f,app->capture_.level()*4)*100),0);
            if (app->capture_.full() || app->capture_.interrupted()) app->toggleRecording({});
        } else if (app->state_ == State::Transcribing || app->state_ == State::Downloading) {
            if (!app->cancel_) app->setStatus((app->state_ == State::Transcribing ? L"Transcribing locally  " : L"Downloading verified model  ") + std::to_wstring(app->progress_.load()) + L"%");
            SendMessageW(app->control(METER),PBM_SETPOS,app->progress_.load(),0);
            InvalidateRect(app->overlay_,nullptr,FALSE);
        }
        return 0;
    case WM_DICTATOR_TRAY:
        if (LOWORD(lParam) == WM_RBUTTONUP || LOWORD(lParam) == WM_LBUTTONUP) {
            app->trayTarget_ = app->focus_.captureCurrentTarget(); app->tray_.showMenu(window);
        } return 0;
    case WM_DRAWITEM: app->drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lParam)); return TRUE;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        const HWND child = reinterpret_cast<HWND>(lParam);
        const bool field = child == app->control(TEXT) || child == app->control(HISTORY_TEXT) || message != WM_CTLCOLORSTATIC;
        SetTextColor(dc,INK); SetBkColor(dc,field ? SURFACE : BG);
        return reinterpret_cast<LRESULT>(field ? app->surface_ : app->background_);
    }
    case WM_PAINT: {
        PAINTSTRUCT paint{}; HDC dc = BeginPaint(window,&paint);
        RECT r{}; GetClientRect(window,&r); RECT sidebar{0,0,app->px(220),r.bottom}; FillRect(dc,&sidebar,app->surface_);
        DrawIconEx(dc,app->px(30),app->px(30),app->icon_,app->px(64),app->px(64),0,nullptr,DI_NORMAL);
        SetBkMode(dc,TRANSPARENT); SetTextColor(dc,INK); SelectObject(dc,app->font_);
        RECT label{app->px(28),app->px(112),app->px(208),app->px(142)}; DrawTextW(dc,L"Dictator-md",-1,&label,DT_LEFT);
        SelectObject(dc,app->smallFont_); SetTextColor(dc,MUTED); label.top=app->px(140); label.bottom=app->px(164);
        DrawTextW(dc,L"Local voice workspace",-1,&label,DT_LEFT);
        label = {app->px(28),r.bottom-app->px(90),app->px(205),r.bottom-app->px(20)};
        DrawTextW(dc,L"Offline recognition\nYour audio stays here",-1,&label,DT_LEFT|DT_WORDBREAK);
        if(app->page_==3) app->paintDashboard(dc);
        EndPaint(window,&paint); return 0;
    }
    case WM_CLOSE:
        if (app->setupDialog_) return 0;
        if (app->state_ != State::Ready && MessageBoxW(window,L"Cancel the current operation and quit?",L"Dictator-md",MB_YESNO|MB_ICONQUESTION) != IDYES) return 0;
        app->closing_ = true; app->cancelWork();
        if (app->state_ == State::Ready) DestroyWindow(window);
        return 0;
    case WM_DESTROY: KillTimer(window,1); PostQuitMessage(0); return 0;
    default: return DefWindowProcW(window,message,wParam,lParam);
    }
}

LRESULT CALLBACK App::OverlayProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if (message == WM_NCCREATE) { app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams); SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(app)); }
    if (!app) return DefWindowProcW(window,message,wParam,lParam);
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (message == WM_LBUTTONUP) {
        if(app->state_==State::Recording) app->toggleRecording({});
        else if(app->state_==State::Ready && app->nodeExpanded_) {
            int x=LOWORD(lParam);
            if(x<app->px(62)) app->command(app->language_=="auto"?LANGUAGE_EN:app->language_=="en"?LANGUAGE_BG:LANGUAGE);
            else if(!app->latestText_.empty() && x>=app->px(152) && x<app->px(332)){
                auto field=app->focus_.captureCurrentTarget(); std::wstring reason;
                if(!field.password && field.foregroundWindow && field.processId!=GetCurrentProcessId()){
                    bool sent=app->injector_.insertText(field,app->latestText_,app->window_,&reason);
                    app->setStatus(sent?L"Paste sent. Check the selected field.":L"Transcript retained in History. "+reason);
                }
            }
            else if(x>=app->px(152)) app->command(IDM_DICTATOR_SHOW_STATUS);
            else app->toggleRecording(app->focus_.captureCurrentTarget());
        } return 0;
    }
    if (message == WM_PAINT) {
        PAINTSTRUCT p{}; HDC dc = BeginPaint(window,&p); RECT r{}; GetClientRect(window,&r);
        FillRect(dc,&r,app->surface_); SetBkMode(dc,TRANSPARENT); SelectObject(dc,app->font_);
        SetTextColor(dc,app->state_ == State::Recording ? RGB(255,112,105) : RGB(105,199,255));
        const auto text = app->state_ == State::Recording ? std::wstring(L"Recording  /  Stop") : L"Transcribing  " + std::to_wstring(app->progress_.load()) + L"%";
        if(app->state_==State::Ready) {
            if(!app->nodeExpanded_) { HBRUSH b=CreateSolidBrush(YELLOW); FillRect(dc,&r,b); DeleteObject(b); }
            else {SetTextColor(dc,YELLOW); auto item=[&](int a,int b,const wchar_t* t){RECT box{app->px(a),0,app->px(b),r.bottom}; DrawTextW(dc,t,-1,&box,DT_CENTER|DT_VCENTER|DT_SINGLELINE);};
                item(0,62,app->language_=="auto"?L"Auto":app->language_=="en"?L"EN":L"BG");item(62,152,L"Record");
                int end=152;if(!app->latestText_.empty()){item(152,332,L"Paste last transcript");end=332;}item(end,end+68,L"Open");}
        } else DrawTextW(dc,text.c_str(),-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        EndPaint(window,&p); return 0;
    }
    return DefWindowProcW(window,message,wParam,lParam);
}
