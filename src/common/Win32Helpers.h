#pragma once

#include <Windows.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ts3vo::win32 {

struct MonitorDescriptor {
    std::string deviceName;     // e.g. \\.\DISPLAY1 (UTF-8)
    std::string friendlyLabel;  // e.g. Display 1 (Primary) 1920x1080
    RECT        monitorRect{};
    RECT        workRect{};
    bool        isPrimary = false;
    UINT        dpiX      = 96;
};

std::filesystem::path GetAppDataDirectory();
std::vector<MonitorDescriptor> EnumerateMonitors();
MonitorDescriptor FindMonitorByDeviceName(const std::string& deviceName);
MonitorDescriptor GetMonitorForHandle(HMONITOR monitor);
MonitorDescriptor GetMonitorForWindow(HWND hwnd);
UINT GetDpiForWindowSafe(HWND hwnd);
UINT GetDpiForMonitorSafe(HMONITOR monitor);
RECT ClampRectToWorkArea(const RECT& rect, const RECT& workArea);

std::vector<std::string> ListRunningExecutableNames();
std::optional<HWND> FindVisibleWindowForExecutables(const std::vector<std::string>& exeNamesLower);

std::wstring FormatHotkey(UINT modifiers, UINT virtualKey);
bool CopyTextToClipboard(HWND owner, const std::wstring& text);

} // namespace ts3vo::win32
