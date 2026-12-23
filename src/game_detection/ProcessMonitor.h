#pragma once

#include <string>
#include <unordered_set>
#include <vector>

namespace ts3vo {

struct ProcessScanResult {
    bool        matched = false;
    std::string matchedExecutable;
};

class ProcessMonitor {
public:
    void SetConfiguredExecutables(const std::vector<std::string>& executables);
    bool HasConfiguredExecutables() const { return !targetsLower_.empty(); }
    std::vector<std::string> GetTargetExecutablesLower() const;

    // Lightweight snapshot-based process scan (no injection, no admin required, no command lines).
    ProcessScanResult Scan() const;

private:
    std::unordered_set<std::string> targetsLower_;
};

} // namespace ts3vo
