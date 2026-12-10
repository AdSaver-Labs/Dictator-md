#pragma once
#include <windows.h>
#include <objbase.h>
#include <UIAutomationClient.h>
#include <wrl/client.h>
#include <condition_variable>
#include <functional>
#include <future>
#include <mutex>
#include <queue>
#include <thread>

// UI Automation providers must not run on the app's window/message thread.
// Keep their originating MTA alive for the lifetime of captured element references.
class AutomationThread {
public:
    static AutomationThread& shared() { static AutomationThread instance; return instance; }
    template<class F> auto invoke(F function) -> decltype(function()) {
        if (std::this_thread::get_id() == worker_.get_id()) return function();
        using Result = decltype(function());
        auto task = std::make_shared<std::packaged_task<Result()>>(std::move(function));
        auto result = task->get_future();
        { std::lock_guard lock(mutex_); tasks_.push([task] { (*task)(); }); }
        condition_.notify_one();
        // Service nonqueued cross-thread Windows messages (activation/clipboard),
        // but do not reenter queued button/hotkey commands during a delivery.
        while (result.wait_for(std::chrono::milliseconds(10)) != std::future_status::ready) {
            MSG message{}; PeekMessageW(&message,nullptr,WM_NULL,WM_NULL,PM_NOREMOVE);
        }
        return result.get();
    }
private:
    AutomationThread() : worker_([this] {
        const HRESULT com = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        MSG message{}; PeekMessageW(&message,nullptr,WM_USER,WM_USER,PM_NOREMOVE);
        for (;;) {
            std::function<void()> task;
            { std::unique_lock lock(mutex_); condition_.wait(lock,[this] { return stopping_ || !tasks_.empty(); });
              if (stopping_ && tasks_.empty()) break;
              task=std::move(tasks_.front()); tasks_.pop(); }
            task();
        }
        if (SUCCEEDED(com)) CoUninitialize();
    }) {}
    ~AutomationThread() {
        { std::lock_guard lock(mutex_); stopping_=true; }
        condition_.notify_one(); worker_.join();
    }
    std::mutex mutex_;
    std::condition_variable condition_;
    std::queue<std::function<void()>> tasks_;
    bool stopping_=false;
    std::thread worker_;
};

inline Microsoft::WRL::ComPtr<IUIAutomation> createAutomation() {
    Microsoft::WRL::ComPtr<IUIAutomation> automation;
    CoCreateInstance(CLSID_CUIAutomation8,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&automation));
    Microsoft::WRL::ComPtr<IUIAutomation2> timeouts;
    if (automation && SUCCEEDED(automation.As(&timeouts)) && timeouts) {
        timeouts->put_ConnectionTimeout(1500);
        timeouts->put_TransactionTimeout(1500);
    }
    return automation;
}
