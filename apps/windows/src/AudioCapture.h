#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <vector>

// Device callbacks never touch UI, allocate, or run recognition.
class AudioCapture {
public:
    AudioCapture();
    ~AudioCapture();
    bool start(std::wstring& error, bool testDevice = false);
    std::vector<float> stop();
    float level() const;
    bool full() const;
    bool interrupted() const;
    static constexpr size_t maxSamples = 16000 * 600;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
