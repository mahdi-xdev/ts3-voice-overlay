#include "common/Logger.h"

#include <Windows.h>

#include <chrono>
#include <cstdio>
#include <ctime>
#include <sstream>

namespace ts3vo {
namespace {

const char* LevelToString(LogLevel level) {
    switch (level) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info:  return "INFO";
        case LogLevel::Warn:  return "WARN";
        case LogLevel::Error: return "ERROR";
    }
    return "INFO";
}

std::string FormatTimestamp() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u:%02u.%03u",
                  st.wYear, st.wMonth, st.wDay,
                  st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    return std::string(buf);
}

} // namespace

Logger& Logger::Instance() {
    static Logger instance;
    return instance;
}

bool Logger::Initialize(const std::filesystem::path& logDirectory,
                        std::size_t maxFileBytes,
                        std::size_t maxBackups) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stream_.is_open()) {
        stream_.close();
    }

    logDirectory_ = logDirectory;
    logFilePath_  = logDirectory / L"ts3_voice_overlay.log";
    maxFileBytes_ = (maxFileBytes < 4096) ? 4096 : maxFileBytes;
    maxBackups_   = (maxBackups < 1) ? 1 : maxBackups;
    currentBytes_ = 0;

    std::error_code ec;
    std::filesystem::create_directories(logDirectory_, ec);
    if (ec) {
        initialized_ = false;
        return false;
    }

    if (std::filesystem::exists(logFilePath_, ec) && !ec) {
        currentBytes_ = static_cast<std::size_t>(std::filesystem::file_size(logFilePath_, ec));
        if (ec) {
            currentBytes_ = 0;
        }
    }

    OpenStreamLocked();
    initialized_ = stream_.is_open();
    return initialized_;
}

void Logger::Shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stream_.is_open()) {
        stream_.flush();
        stream_.close();
    }
    initialized_ = false;
}

void Logger::OpenStreamLocked() {
    stream_.open(logFilePath_, std::ios::out | std::ios::app | std::ios::binary);
}

void Logger::RotateIfNeededLocked(std::size_t incomingBytes) {
    if (currentBytes_ + incomingBytes <= maxFileBytes_) {
        return;
    }

    if (stream_.is_open()) {
        stream_.flush();
        stream_.close();
    }

    std::error_code ec;
    for (std::size_t i = maxBackups_; i >= 1; --i) {
        const auto dst = logDirectory_ / (L"ts3_voice_overlay." + std::to_wstring(i) + L".log");
        const auto src = (i == 1)
            ? logFilePath_
            : logDirectory_ / (L"ts3_voice_overlay." + std::to_wstring(i - 1) + L".log");

        if (std::filesystem::exists(dst, ec)) {
            std::filesystem::remove(dst, ec);
            ec.clear();
        }
        if (std::filesystem::exists(src, ec)) {
            std::filesystem::rename(src, dst, ec);
            ec.clear();
        }
        if (i == 1) {
            break;
        }
    }

    currentBytes_ = 0;
    OpenStreamLocked();
}

void Logger::Log(LogLevel level, std::string_view component, std::string_view message) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_ || !stream_.is_open()) {
        return;
    }

    std::string line;
    line.reserve(64 + component.size() + message.size());
    line += '[';
    line += FormatTimestamp();
    line += "] [";
    line += LevelToString(level);
    line += "] [";
    line.append(component.data(), component.size());
    line += "] ";
    line.append(message.data(), message.size());
    line += "\r\n";

    RotateIfNeededLocked(line.size());
    if (!stream_.is_open()) {
        return;
    }

    stream_.write(line.data(), static_cast<std::streamsize>(line.size()));
    stream_.flush();
    currentBytes_ += line.size();
}

void Logger::Debug(std::string_view component, std::string_view message) {
    Log(LogLevel::Debug, component, message);
}

void Logger::Info(std::string_view component, std::string_view message) {
    Log(LogLevel::Info, component, message);
}

void Logger::Warn(std::string_view component, std::string_view message) {
    Log(LogLevel::Warn, component, message);
}

void Logger::Error(std::string_view component, std::string_view message) {
    Log(LogLevel::Error, component, message);
}

std::filesystem::path Logger::GetLogFilePath() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return logFilePath_;
}

std::filesystem::path Logger::GetLogDirectory() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return logDirectory_;
}

} // namespace ts3vo
