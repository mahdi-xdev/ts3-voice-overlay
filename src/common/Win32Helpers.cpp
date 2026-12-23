#include "common/Win32Helpers.h"

#include "common/Utf8.h"

#include <ShlObj.h>
#include <TlHelp32.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>
#include <unordered_set>

namespace ts3vo::win32 {
namespace {

using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);

constexpr int kMdtEffectiveDpi = 0;

GetDpiForWindowFn LoadGetDpiForWindow() {
    static GetDpiForWindowFn fn = []() -> GetDpiForWindowFn {
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (!user32) {
            return nullptr;
        }
        return reinterpret_cast<GetDpiForWindowFn>(
            reinterpret_cast<void*>(GetProcAddress(user32, "GetDpiForWindow")));
    }();
    return fn;
}

GetDpiForMonitorFn LoadGetDpiForMonitor() {
    static GetDpiForMonitorFn fn = []() -> GetDpiForMonitorFn {
        HMODULE shcore = GetModuleHandleW(L"shcore.dll");
        if (!shcore) {
            shcore = LoadLibraryW(L"shcore.dll");
        }
        if (!shcore) {
            return nullptr;
        }
        return reinterpret_cast<GetDpiForMonitorFn>(
            reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor")));
    }();
    return fn;
}

BOOL CALLBACK MonitorEnumProc(HMONITOR hMonitor, HDC, LPRECT, LPARAM lParam) {
    auto* list = reinterpret_cast<std::vector<MonitorDescriptor>*>(lParam);
    list->push_back(GetMonitorForHandle(hMonitor));
    return TRUE;
}

struct WindowSearchContext {
    std::unordered_set<DWORD> targetPids;
    HWND                      bestHwnd = nullptr;
    LONG                      bestArea = 0;
};

BOOL CALLBACK FindGameWindowProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<WindowSearchContext*>(lParam);
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) {
        return TRUE;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (ctx->targetPids.find(pid) == ctx->targetPids.end()) {
        return TRUE;
    }

    LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TOOLWINDOW) != 0) {
        return TRUE;
    }

    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) {
        return TRUE;
    }
    const LONG w = rc.right - rc.left;
    const LONG h = rc.bottom - rc.top;
    if (w < 200 || h < 150) {
        return TRUE;
    }
    const LONG area = w * h;
    if (area > ctx->bestArea) {
        ctx->bestArea = area;
        ctx->bestHwnd = hwnd;
    }
    return TRUE;
}

std::wstring VirtualKeyToLabel(UINT vk) {
    if (vk == 0) {
        return L"None";
    }
    if (vk >= '0' && vk <= '9') {
        return std::wstring(1, static_cast<wchar_t>(vk));
    }
    if (vk >= 'A' && vk <= 'Z') {
        return std::wstring(1, static_cast<wchar_t>(vk));
    }
    if (vk >= VK_F1 && vk <= VK_F24) {
        return L"F" + std::to_wstring(vk - VK_F1 + 1);
    }

    const UINT scanCode = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    if (scanCode != 0) {
        LONG lParam = static_cast<LONG>(scanCode << 16);
        switch (vk) {
            case VK_LEFT:
            case VK_UP:
            case VK_RIGHT:
            case VK_DOWN:
            case VK_PRIOR:
            case VK_NEXT:
            case VK_END:
            case VK_HOME:
            case VK_INSERT:
            case VK_DELETE:
            case VK_DIVIDE:
            case VK_NUMLOCK:
                lParam |= (1L << 24);
                break;
            default:
                break;
        }
        wchar_t keyName[64]{};
        if (GetKeyNameTextW(lParam, keyName, static_cast<int>(std::size(keyName))) > 0) {
            return std::wstring(keyName);
        }
    }

    wchar_t hexBuf[16]{};
    std::swprintf(hexBuf, std::size(hexBuf), L"VK_0x%02X", vk);
    return std::wstring(hexBuf);
}

} // namespace

std::filesystem::path GetAppDataDirectory() {
    wchar_t overrideBuf[MAX_PATH]{};
    const DWORD overrideLen = GetEnvironmentVariableW(L"TS3VO_DATA_DIR", overrideBuf, MAX_PATH);
    if (overrideLen > 0 && overrideLen < MAX_PATH) {
        return std::filesystem::path(overrideBuf);
    }

    PWSTR rawPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &rawPath)) && rawPath) {
        std::filesystem::path dir(rawPath);
        CoTaskMemFree(rawPath);
        return dir / L"TS3VoiceOverlay";
    }

    wchar_t envBuf[MAX_PATH]{};
    const DWORD len = GetEnvironmentVariableW(L"APPDATA", envBuf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::filesystem::path(envBuf) / L"TS3VoiceOverlay";
    }

    return std::filesystem::current_path() / L"TS3VoiceOverlay";
}

UINT GetDpiForMonitorSafe(HMONITOR monitor) {
    if (monitor) {
        if (auto fn = LoadGetDpiForMonitor()) {
            UINT dpiX = 96;
            UINT dpiY = 96;
            if (SUCCEEDED(fn(monitor, kMdtEffectiveDpi, &dpiX, &dpiY)) && dpiX >= 72) {
                return dpiX;
            }
        }
    }
    HDC screenDc = GetDC(nullptr);
    UINT dpi = 96;
    if (screenDc) {
        const int logPx = GetDeviceCaps(screenDc, LOGPIXELSX);
        if (logPx >= 72) {
            dpi = static_cast<UINT>(logPx);
        }
        ReleaseDC(nullptr, screenDc);
    }
    return dpi;
}

UINT GetDpiForWindowSafe(HWND hwnd) {
    if (hwnd) {
        if (auto fn = LoadGetDpiForWindow()) {
            const UINT dpi = fn(hwnd);
            if (dpi >= 72) {
                return dpi;
            }
        }
        HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        return GetDpiForMonitorSafe(mon);
    }
    return GetDpiForMonitorSafe(nullptr);
}

MonitorDescriptor GetMonitorForHandle(HMONITOR monitor) {
    MonitorDescriptor desc{};
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (monitor && GetMonitorInfoW(monitor, &mi)) {
        desc.deviceName  = utf8::ToUtf8(mi.szDevice);
        desc.monitorRect = mi.rcMonitor;
        desc.workRect    = mi.rcWork;
        desc.isPrimary   = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        desc.dpiX        = GetDpiForMonitorSafe(monitor);
    } else {
        desc.deviceName  = "PRIMARY";
        desc.monitorRect = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &desc.workRect, 0);
        desc.isPrimary   = true;
        desc.dpiX        = GetDpiForMonitorSafe(nullptr);
    }

    const int width  = desc.monitorRect.right - desc.monitorRect.left;
    const int height = desc.monitorRect.bottom - desc.monitorRect.top;
    char label[128]{};
    std::snprintf(label, sizeof(label), "%s (%dx%d%s)",
                  desc.deviceName.c_str(), width, height,
                  desc.isPrimary ? ", Primary" : "");
    desc.friendlyLabel = label;
    return desc;
}

std::vector<MonitorDescriptor> EnumerateMonitors() {
    std::vector<MonitorDescriptor> result;
    EnumDisplayMonitors(nullptr, nullptr, MonitorEnumProc, reinterpret_cast<LPARAM>(&result));
    if (result.empty()) {
        result.push_back(GetMonitorForHandle(MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY)));
    }
    return result;
}

MonitorDescriptor FindMonitorByDeviceName(const std::string& deviceName) {
    auto monitors = EnumerateMonitors();
    if (!deviceName.empty()) {
        for (const auto& mon : monitors) {
            if (_stricmp(mon.deviceName.c_str(), deviceName.c_str()) == 0) {
                return mon;
            }
        }
    }
    for (const auto& mon : monitors) {
        if (mon.isPrimary) {
            return mon;
        }
    }
    return monitors.front();
}

MonitorDescriptor GetMonitorForWindow(HWND hwnd) {
    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    return GetMonitorForHandle(mon);
}

RECT ClampRectToWorkArea(const RECT& rect, const RECT& workArea) {
    const int w     = rect.right - rect.left;
    const int h     = rect.bottom - rect.top;
    const int workW = workArea.right - workArea.left;
    const int workH = workArea.bottom - workArea.top;

    int x = rect.left;
    int y = rect.top;

    if (w >= workW) {
        x = workArea.left;
    } else {
        x = std::clamp(x, static_cast<int>(workArea.left), static_cast<int>(workArea.right) - w);
    }

    if (h >= workH) {
        y = workArea.top;
    } else {
        y = std::clamp(y, static_cast<int>(workArea.top), static_cast<int>(workArea.bottom) - h);
    }

    return RECT{ x, y, x + w, y + h };
}

std::vector<std::string> ListRunningExecutableNames() {
    std::set<std::string> uniqueNames;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return {};
    }

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            std::string name = utf8::ToUtf8(entry.szExeFile);
            if (!name.empty()) {
                uniqueNames.insert(std::move(name));
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);

    std::vector<std::string> result(uniqueNames.begin(), uniqueNames.end());
    std::sort(result.begin(), result.end(), [](const std::string& a, const std::string& b) {
        return _stricmp(a.c_str(), b.c_str()) < 0;
    });
    return result;
}

std::optional<HWND> FindVisibleWindowForExecutables(const std::vector<std::string>& exeNamesLower) {
    if (exeNamesLower.empty()) {
        return std::nullopt;
    }

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return std::nullopt;
    }

    std::unordered_set<std::string> targets(exeNamesLower.begin(), exeNamesLower.end());
    WindowSearchContext ctx{};

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            const std::string lower = utf8::ToLowerAscii(utf8::ToUtf8(entry.szExeFile));
            if (targets.find(lower) != targets.end()) {
                ctx.targetPids.insert(entry.th32ProcessID);
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);

    if (ctx.targetPids.empty()) {
        return std::nullopt;
    }

    EnumWindows(FindGameWindowProc, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.bestHwnd) {
        return ctx.bestHwnd;
    }
    return std::nullopt;
}

std::wstring FormatHotkey(UINT modifiers, UINT virtualKey) {
    if (virtualKey == 0) {
        return L"None";
    }
    std::wstring result;
    if ((modifiers & MOD_CONTROL) != 0) result += L"Ctrl+";
    if ((modifiers & MOD_ALT) != 0)     result += L"Alt+";
    if ((modifiers & MOD_SHIFT) != 0)   result += L"Shift+";
    if ((modifiers & MOD_WIN) != 0)     result += L"Win+";
    result += VirtualKeyToLabel(virtualKey);
    return result;
}

bool CopyTextToClipboard(HWND owner, const std::wstring& text) {
    if (!OpenClipboard(owner)) {
        return false;
    }
    EmptyClipboard();

    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!mem) {
        CloseClipboard();
        return false;
    }
    void* dst = GlobalLock(mem);
    if (!dst) {
        GlobalFree(mem);
        CloseClipboard();
        return false;
    }
    std::memcpy(dst, text.c_str(), bytes);
    GlobalUnlock(mem);

    const bool ok = SetClipboardData(CF_UNICODETEXT, mem) != nullptr;
    if (!ok) {
        GlobalFree(mem);
    }
    CloseClipboard();
    return ok;
}

} // namespace ts3vo::win32
