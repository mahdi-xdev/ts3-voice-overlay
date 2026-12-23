#include "settings/SettingsStore.h"

#include "common/Logger.h"

#include <Windows.h>

#include <cstdio>
#include <fstream>
#include <sstream>

namespace ts3vo {
namespace {

std::filesystem::path BuildCorruptBackupPath(const std::filesystem::path& original) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t suffix[64]{};
    std::swprintf(suffix, std::size(suffix), L".corrupt-%04u%02u%02u-%02u%02u%02u.bak",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return std::filesystem::path(original.wstring() + suffix);
}

} // namespace

SettingsStore::SettingsStore(std::filesystem::path dataDirectory)
    : dataDirectory_(std::move(dataDirectory)),
      filePath_(dataDirectory_ / L"settings.json") {}

SettingsLoadResult SettingsStore::Load() {
    SettingsLoadResult result;
    result.settings = Settings::Defaults();

    std::error_code ec;
    std::filesystem::create_directories(dataDirectory_, ec);
    if (ec) {
        result.errorMessage = "Failed to create settings directory: " + ec.message();
        Logger::Instance().Error("SettingsStore", result.errorMessage);
        SetCurrent(result.settings);
        return result;
    }

    if (!std::filesystem::exists(filePath_, ec) || ec) {
        // First run: save defaults cleanly.
        Save(result.settings);
        SetCurrent(result.settings);
        return result;
    }

    std::ifstream in(filePath_, std::ios::in | std::ios::binary);
    if (!in.is_open()) {
        result.errorMessage = "Unable to open settings.json for reading";
        Logger::Instance().Error("SettingsStore", result.errorMessage);
        SetCurrent(result.settings);
        return result;
    }

    std::ostringstream buffer;
    buffer << in.rdbuf();
    in.close();

    std::string parseError;
    Settings parsed;
    if (ParseSettingsJson(buffer.str(), parsed, parseError)) {
        result.settings       = std::move(parsed);
        result.loadedFromFile = true;
        SetCurrent(result.settings);
        return result;
    }

    // Preserve malformed file for diagnosis and fall back to defaults.
    result.errorMessage     = "Malformed settings.json: " + parseError;
    result.recoveredCorrupt = true;
    result.backupPath       = BuildCorruptBackupPath(filePath_);

    std::filesystem::rename(filePath_, result.backupPath, ec);
    if (ec) {
        Logger::Instance().Error("SettingsStore",
            "Failed to rename corrupt settings.json: " + ec.message());
        result.backupPath.clear();
    } else {
        Logger::Instance().Warn("SettingsStore",
            "Preserved corrupt settings.json and regenerated defaults. Reason: " + parseError);
    }

    Save(result.settings);
    SetCurrent(result.settings);
    return result;
}

bool SettingsStore::Save(const Settings& settings, std::string* outError) {
    Settings validated = settings;
    validated.Validate();

    std::error_code ec;
    std::filesystem::create_directories(dataDirectory_, ec);
    if (ec) {
        const std::string msg = "Failed to create settings directory: " + ec.message();
        Logger::Instance().Error("SettingsStore", msg);
        if (outError) *outError = msg;
        return false;
    }

    const std::string json = SerializeSettingsJson(validated);
    if (!WriteFileAtomically(json, outError)) {
        return false;
    }

    SetCurrent(validated);
    return true;
}

bool SettingsStore::WriteFileAtomically(const std::string& content, std::string* outError) const {
    const std::filesystem::path tempPath = filePath_.wstring() + L".tmp";

    HANDLE file = CreateFileW(
        tempPath.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const std::string msg = "CreateFileW failed for temp settings file (err=" +
                                std::to_string(GetLastError()) + ")";
        Logger::Instance().Error("SettingsStore", msg);
        if (outError) *outError = msg;
        return false;
    }

    DWORD totalWritten = 0;
    const DWORD toWrite = static_cast<DWORD>(content.size());
    bool writeOk = true;
    while (totalWritten < toWrite) {
        DWORD chunkWritten = 0;
        if (!WriteFile(file, content.data() + totalWritten, toWrite - totalWritten, &chunkWritten, nullptr)) {
            writeOk = false;
            break;
        }
        totalWritten += chunkWritten;
    }

    if (writeOk) {
        writeOk = FlushFileBuffers(file) != FALSE;
    }
    const DWORD writeErr = writeOk ? 0 : GetLastError();
    CloseHandle(file);

    if (!writeOk) {
        DeleteFileW(tempPath.c_str());
        const std::string msg = "Write/Flush failed for temp settings file (err=" +
                                std::to_string(writeErr) + ")";
        Logger::Instance().Error("SettingsStore", msg);
        if (outError) *outError = msg;
        return false;
    }

    if (!MoveFileExW(tempPath.c_str(), filePath_.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD moveErr = GetLastError();
        DeleteFileW(tempPath.c_str());
        const std::string msg = "MoveFileExW failed replacing settings.json (err=" +
                                std::to_string(moveErr) + ")";
        Logger::Instance().Error("SettingsStore", msg);
        if (outError) *outError = msg;
        return false;
    }

    return true;
}

Settings SettingsStore::GetCurrent() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return current_;
}

void SettingsStore::SetCurrent(const Settings& settings) {
    std::lock_guard<std::mutex> lock(mutex_);
    current_ = settings;
    current_.Validate();
}

} // namespace ts3vo
