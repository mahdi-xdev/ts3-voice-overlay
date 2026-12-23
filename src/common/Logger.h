#pragma once

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>

namespace ts3vo {

enum class LogLevel {
    Debug = 0,
    Info,
    Warn,
    Error
};

class Logger {
public:
    static Logger& Instance();

    bool Initialize(const std::filesystem::path& logDirectory,
                    std::size_t maxFileBytes = 512 * 1024,
                    std::size_t maxBackups   = 3);
    void Shutdown();

    void Log(LogLevel level, std::string_view component, std::string_view message);
    void Debug(std::string_view component, std::string_view message);
    void Info(std::string_view component, std::string_view message);
    void Warn(std::string_view component, std::string_view message);
    void Error(std::string_view component, std::string_view message);

    std::filesystem::path GetLogFilePath() const;
    std::filesystem::path GetLogDirectory() const;

private:
    Logger() = default;
    void RotateIfNeededLocked(std::size_t incomingBytes);
    void OpenStreamLocked();

    mutable std::mutex    mutex_;
    std::filesystem::path logDirectory_;
    std::filesystem::path logFilePath_;
    std::ofstream         stream_;
    std::size_t           currentBytes_ = 0;
    std::size_t           maxFileBytes_ = 512 * 1024;
    std::size_t           maxBackups_   = 3;
    bool                  initialized_  = false;
};

} // namespace ts3vo
