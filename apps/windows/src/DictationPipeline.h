#pragma once
#include <atomic>
#include <string>
#include <vector>
struct whisper_context;

struct Transcription {
    std::wstring text;
    std::wstring error;
    std::string language;
    bool cancelled = false;
};

// Used only by one joined worker at a time.
class DictationPipeline {
public:
    ~DictationPipeline();
    Transcription transcribe(const std::vector<float>& audio, const std::wstring& model,
                            const std::string& language, std::atomic<bool>& cancel,
                            std::atomic<int>& progress, const std::string& vocabulary = {});
private:
    whisper_context* context_ = nullptr;
    std::wstring loadedModel_;
};

std::wstring fromUtf8(const std::string& value);
std::string toUtf8(const std::wstring& value);
