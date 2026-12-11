#pragma once
#include "AudioCapture.h"
#include "DictationPipeline.h"
#include "FocusTracker.h"
#include "HotkeyManager.h"
#include "TextInjector.h"
#include "TrayIcon.h"
#include <atomic>
#include <filesystem>
#include <thread>
#include <vector>

class App {
public:
    int run(HINSTANCE instance, int showCommand);
private:
    enum class State { Ready, Recording, Transcribing, Downloading };
    struct Control { HWND window; int page; int id; };
    static LRESULT CALLBACK WindowProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK OverlayProc(HWND, UINT, WPARAM, LPARAM);
    void createControls();
    HWND add(int id, int page, const wchar_t* type, const wchar_t* text, DWORD style = 0);
    void layout();
    void setPage(int page);
    void command(int id, int notification = 0);
    void toggleRecording(FocusTarget target);
    void beginTranscription();
    void finishWork();
    void cancelWork();
    void download();
    void selectModel();
    void configureHotkey(int id);
    void setStatus(const std::wstring& text);
    void refresh();
    void paintDashboard(HDC dc);
    void positionNode();
    void recordActivity();
    void suggestTerms(const std::wstring& transcript);
    std::wstring suggested_;
    void offerReport(const wchar_t* category);
    std::wstring reportCategory_;
    void updatePeriod();
    int period_=1;
    long long rangeWords_=0,rangeSeconds_=0,rangeCaptures_=0;
    std::vector<std::pair<std::wstring,long long>> buckets_;
    bool nodeExpanded_=false, held_=false, holdMode_=false;
    void saveSettings();
    bool remember(const std::wstring& text);
    void loadHistory();
    HWND control(int id) const;
    void drawButton(const DRAWITEMSTRUCT& item);

    HWND window_ = nullptr, overlay_ = nullptr;
    HFONT font_ = nullptr, titleFont_ = nullptr, smallFont_ = nullptr;
    HBRUSH background_ = nullptr, surface_ = nullptr;
    HICON icon_ = nullptr;
    std::vector<Control> controls_;
    std::vector<std::wstring> history_;
    std::filesystem::path dataDir_, settingsPath_;
    std::wstring model_, latestText_, vocabulary_;
    std::vector<float> audio_;
    std::string language_ = "auto";
    State state_ = State::Ready;
    int page_ = 0, hotkeyChoice_ = 0;
    int dpi_ = 96;
    int px(int value) const { return MulDiv(value,dpi_,96); }
    bool saveHistory_ = false, closing_ = false;
    bool setupDialog_ = false, choosingKey_=false;
    bool latched_=false;
    ULONGLONG pendingRelease_=0;
    ULONGLONG started_ = 0;
    std::thread worker_;
    std::atomic<bool> cancel_{false};
    std::atomic<int> progress_{0};
    std::atomic<bool> completed_{false};
    Transcription result_;
    FocusTarget target_, trayTarget_;
    AudioCapture capture_;
    DictationPipeline pipeline_;
    HotkeyManager hotkey_;
    TrayIcon tray_;
    FocusTracker focus_;
    TextInjector injector_;
};
