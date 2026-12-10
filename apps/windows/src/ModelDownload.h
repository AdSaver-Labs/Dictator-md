#pragma once
#include <atomic>
#include <filesystem>
#include <string>
enum class ModelTier { Small, Medium };
inline const wchar_t* modelFileName(ModelTier tier) {
    return tier == ModelTier::Medium ? L"ggml-medium-q5_0.bin" : L"ggml-small-q5_1.bin";
}
bool downloadModel(const std::filesystem::path& destination, std::atomic<bool>& cancel,
                   std::atomic<int>& progress, std::wstring& error, ModelTier tier = ModelTier::Small);
