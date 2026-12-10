#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#include "miniaudio.h"
#include "AudioCapture.h"
#include <algorithm>
#include <cmath>

struct AudioCapture::Impl {
    ma_context context{};
    ma_device device{};
    bool contextReady = false;
    bool deviceReady = false;
    std::vector<float> samples;
    std::atomic<float> peak{0};
    std::atomic<bool> limit{false};
    std::atomic<bool> lost{false};
};

AudioCapture::AudioCapture() : impl_(std::make_unique<Impl>()) {}
AudioCapture::~AudioCapture() { stop(); }
float AudioCapture::level() const { return impl_->peak.load(); }
bool AudioCapture::full() const { return impl_->limit.load(); }
bool AudioCapture::interrupted() const { return impl_->lost.load(); }

bool AudioCapture::start(std::wstring& error, bool testDevice) {
    stop();
    auto& p = *impl_;
    p.samples.clear();
    p.samples.reserve(maxSamples);
    p.peak = 0;
    p.limit = false;
    p.lost = false;
    const ma_backend backend = testDevice ? ma_backend_null : ma_backend_wasapi;
    if (ma_context_init(&backend, 1, nullptr, &p.context) != MA_SUCCESS) {
        error = L"Windows audio is unavailable. Check your sound device and restart the app.";
        return false;
    }
    p.contextReady = true;
    auto config = ma_device_config_init(ma_device_type_capture);
    config.capture.format = ma_format_f32;
    config.capture.channels = 1;
    config.sampleRate = 16000;
    config.pUserData = &p;
    config.dataCallback = [](ma_device* device, void*, const void* input, ma_uint32 frames) {
        auto& self = *static_cast<Impl*>(device->pUserData);
        if (!input) return;
        const auto* values = static_cast<const float*>(input);
        const size_t count = std::min<size_t>(frames, maxSamples - self.samples.size());
        self.samples.insert(self.samples.end(), values, values + count);
        float peak = 0;
        for (size_t i = 0; i < count; ++i) peak = std::max(peak, std::abs(values[i]));
        self.peak.store(peak);
        self.limit.store(self.samples.size() == maxSamples);
    };
    config.notificationCallback = [](const ma_device_notification* note) {
        if (note->type == ma_device_notification_type_stopped)
            static_cast<Impl*>(note->pDevice->pUserData)->lost = true;
    };
    if (ma_device_init(&p.context, &config, &p.device) != MA_SUCCESS) {
        stop();
        error = L"Cannot open your microphone. In Windows Settings > Privacy & security > Microphone, allow desktop apps. Check the default input device in Sound settings.";
        return false;
    }
    p.deviceReady = true;
    if (ma_device_start(&p.device) != MA_SUCCESS) {
        stop();
        error = L"Microphone could not start. Check whether another app has exclusive access.";
        return false;
    }
    return true;
}

std::vector<float> AudioCapture::stop() {
    auto& p = *impl_;
    if (p.deviceReady) { ma_device_uninit(&p.device); p.deviceReady = false; }
    if (p.contextReady) { ma_context_uninit(&p.context); p.contextReady = false; }
    p.peak = 0;
    return std::move(p.samples);
}
