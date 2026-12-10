#include "ModelDownload.h"
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <fstream>
#include <array>
#include <iomanip>
#include <sstream>

namespace {
struct Internet { HINTERNET value = nullptr; ~Internet() { if (value) WinHttpCloseHandle(value); } };
struct Hash {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    ~Hash() { if (hash) BCryptDestroyHash(hash); if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0); }
};
}

bool downloadModel(const std::filesystem::path& destination, std::atomic<bool>& cancel,
        std::atomic<int>& progress, std::wstring& error, ModelTier tier) {
    const size_t expectedSize = tier == ModelTier::Medium ? 539212467 : 190085487;
    const char* expectedHash = tier == ModelTier::Medium
        ? "19fea4b380c3a618ec4723c3eef2eb785ffba0d0538cf43f8f235e7b3b34220f"
        : "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb";
    const auto part = std::filesystem::path(destination.wstring() + L".part");
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code e; std::filesystem::remove(path, e); } } cleanup{part};
    error = L"Download failed. Check your connection, disk space and proxy settings, then retry.";
    Internet session{WinHttpOpen(L"Dictator-md/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!session.value) return false;
    WinHttpSetTimeouts(session.value, 10000, 10000, 15000, 15000);
    Internet connection{WinHttpConnect(session.value, L"huggingface.co", INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!connection.value) return false;
    const std::wstring url = std::wstring(L"/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/") + modelFileName(tier);
    Internet request{WinHttpOpenRequest(connection.value, L"GET", url.c_str(),
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!request.value || cancel) return false;
    if (!WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.value, nullptr)) return false;
    DWORD status = 0, statusBytes = sizeof(status);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            nullptr, &status, &statusBytes, nullptr) || status != 200) return false;
    Hash hash;
    if (BCryptOpenAlgorithmProvider(&hash.algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0 ||
        BCryptCreateHash(hash.algorithm, &hash.hash, nullptr, 0, nullptr, 0, 0) < 0) return false;
    std::ofstream output(part, std::ios::binary | std::ios::trunc);
    if (!output) return false;
    std::array<unsigned char, 65536> buffer{};
    size_t total = 0;
    for (;;) {
        if (cancel) return false;
        DWORD read = 0;
        if (!WinHttpReadData(request.value, buffer.data(), static_cast<DWORD>(buffer.size()), &read)) return false;
        if (!read) break;
        total += read;
        if (total > expectedSize) return false;
        output.write(reinterpret_cast<char*>(buffer.data()), read);
        if (!output || BCryptHashData(hash.hash, buffer.data(), read, 0) < 0) return false;
        progress = static_cast<int>(total * 100 / expectedSize);
    }
    output.close();
    std::array<unsigned char, 32> digest{};
    if (!output || total != expectedSize || BCryptFinishHash(hash.hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0) return false;
    std::ostringstream hex;
    for (unsigned char byte : digest) hex << std::hex << std::setfill('0') << std::setw(2) << static_cast<int>(byte);
    if (hex.str() != expectedHash) { error = L"Model checksum mismatch. The download was discarded; please retry."; return false; }
    if (cancel) return false;
    if (!MoveFileExW(part.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
    error.clear();
    return true;
}
