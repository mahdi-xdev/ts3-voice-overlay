#include "game_detection/ProcessMonitor.h"

#include "common/Utf8.h"
#include "settings/Settings.h"

#include <Windows.h>
#include <TlHelp32.h>

namespace ts3vo {

void ProcessMonitor::SetConfiguredExecutables(const std::vector<std::string>& executables) {
    targetsLower_.clear();
    for (const auto& raw : executables) {
        const std::string norm = NormalizeExecutableName(raw);
        if (!norm.empty()) {
            targetsLower_.insert(utf8::ToLowerAscii(norm));
        }
    }
}

std::vector<std::string> ProcessMonitor::GetTargetExecutablesLower() const {
    return std::vector<std::string>(targetsLower_.begin(), targetsLower_.end());
}

ProcessScanResult ProcessMonitor::Scan() const {
    ProcessScanResult result;
    if (targetsLower_.empty()) {
        return result;
    }

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return result;
    }

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            const std::string exeUtf8  = utf8::ToUtf8(entry.szExeFile);
            const std::string exeLower = utf8::ToLowerAscii(exeUtf8);
            if (targetsLower_.find(exeLower) != targetsLower_.end()) {
                result.matched           = true;
                result.matchedExecutable = exeUtf8;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }

    CloseHandle(snapshot);
    return result;
}

} // namespace ts3vo
