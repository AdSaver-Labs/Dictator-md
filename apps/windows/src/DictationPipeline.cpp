#include "DictationPipeline.h"
#include "whisper.h"
#include "ggml-backend.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <thread>
#include <filesystem>
#include <mutex>

std::wstring fromUtf8(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(n, 0);
    if (n) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}
std::string toUtf8(const std::wstring& s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(n, 0);
    if (n) WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

DictationPipeline::~DictationPipeline() { if (context_) whisper_free(context_); }

Transcription DictationPipeline::transcribe(const std::vector<float>& audio, const std::wstring& model,
        const std::string& language, std::atomic<bool>& cancel, std::atomic<int>& progress, const std::string& vocabulary) {
    Transcription result;
    if (cancel) { result.cancelled = true; return result; }
    if (language != "auto" && language != "en" && language != "bg") {
        result.error = L"Choose Auto, English or Bulgarian."; return result;
    }
    if (audio.size() < 4000 || audio.size() > 16000 * 600) {
        result.error = L"Record between a quarter second and ten minutes."; return result;
    }
    double energy = 0;
    for (float sample : audio) {
        if (!std::isfinite(sample)) { result.error = L"Invalid microphone audio."; return result; }
        energy += double(sample) * sample;
    }
    if (std::sqrt(energy / audio.size()) < 0.00005) {
        result.error = L"No microphone signal detected. Check the input meter and your default microphone."; return result;
    }
    if (!context_ || loadedModel_ != model) {
        static std::once_flag backends;
        std::call_once(backends,[] {
            wchar_t executable[32768]{};
            GetModuleFileNameW(nullptr,executable,32768);
            const auto directory=toUtf8(std::filesystem::path(executable).parent_path().wstring());
            ggml_backend_load_all_from_path(directory.c_str());
        });
        if (ggml_backend_dev_count() == 0) {
            result.error = L"Recognition libraries are missing. Extract all files from the Windows zip into the same folder."; return result;
        }
        if (context_) { whisper_free(context_); context_ = nullptr; }
        FILE* file = _wfopen(model.c_str(), L"rb");
        if (!file) { result.error = L"Model not found. Download a model or select a local .bin file in Settings."; return result; }
        whisper_model_loader loader{};
        loader.context = file;
        loader.read = [](void* f, void* output, size_t size) { return fread(output, 1, size, static_cast<FILE*>(f)); };
        loader.eof = [](void* f) { return feof(static_cast<FILE*>(f)) != 0; };
        loader.close = [](void* f) { fclose(static_cast<FILE*>(f)); };
        auto params = whisper_context_default_params();
        params.use_gpu = false;
        context_ = whisper_init_with_params(&loader, params);
        if (!context_) { result.error = L"Unable to load this model. Select a valid whisper.cpp GGML model and check available memory."; return result; }
        loadedModel_ = model;
    }
    if (cancel) { result.cancelled = true; return result; }
    if (!whisper_is_multilingual(context_) && language != "en") {
        result.error = L"This is an English-only model. Choose English or download the multilingual model for Bulgarian/Auto."; return result;
    }
    auto params = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    params.n_threads = std::clamp<int>(static_cast<int>(std::thread::hardware_concurrency()) - 1, 1, 8);
    params.initial_prompt = vocabulary.empty() ? nullptr : vocabulary.c_str();
    params.translate = false;
    params.no_context = true;
    params.no_timestamps = true;
    params.print_progress = params.print_realtime = params.print_timestamps = params.print_special = false;
    params.language = language.c_str();
    params.detect_language = false;
    params.temperature = 0;
    params.temperature_inc = 0;
    params.suppress_nst = true;
    params.abort_callback = [](void* p) { return static_cast<std::atomic<bool>*>(p)->load(); };
    params.abort_callback_user_data = &cancel;
    params.encoder_begin_callback = [](whisper_context*, whisper_state*, void* p) { return !static_cast<std::atomic<bool>*>(p)->load(); };
    params.encoder_begin_callback_user_data = &cancel;
    params.progress_callback = [](whisper_context*, whisper_state*, int value, void* p) { static_cast<std::atomic<int>*>(p)->store(value); };
    params.progress_callback_user_data = &progress;
    const int status = whisper_full(context_, params, audio.data(), static_cast<int>(audio.size()));
    if (cancel) { result.cancelled = true; return result; }
    if (status != 0) { result.error = L"Transcription failed. Try a smaller model or record again."; return result; }
    std::string text;
    for (int i = 0; i < whisper_full_n_segments(context_); ++i) text += whisper_full_get_segment_text(context_, i);
    result.text = fromUtf8(text);
    const auto first = result.text.find_first_not_of(L" \r\n\t");
    if (first == std::wstring::npos) result.text.clear();
    else result.text = result.text.substr(first, result.text.find_last_not_of(L" \r\n\t") - first + 1);
    const char* detected = whisper_lang_str(whisper_full_lang_id(context_));
    result.language = detected ? detected : language;
    if (result.text.empty()) result.error = L"No speech recognized. Check your microphone and language, then try again.";
    return result;
}
