#pragma once
#include <atomic>
#include <filesystem>
#include <string>
bool downloadModel(const std::filesystem::path& destination, std::atomic<bool>& cancel,
                   std::atomic<int>& progress, std::wstring& error);
