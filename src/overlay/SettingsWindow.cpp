#include "overlay/SettingsWindow.h"

#include "common/Strings.h"
#include "common/Utf8.h"
#include "common/Win32Helpers.h"

#include <CommCtrl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace ts3vo {
namespace {

constexpr const wchar_t* kSettingsWindowClass = L"TS3VoiceOverlaySettingsWindowClass";

enum ControlId : int {
    IDC_TAB = 100,
    IDC_BTN_APPLY,
    IDC_BTN_CLOSE,
    IDC_BTN_RESTORE,
    IDC_STATUS_TEXT,

    // General (Tab 0)
    IDC_CHK_ENABLED = 200,
    IDC_CMB_START_POLICY,
    IDC_CHK_SHOW_MEMBER_COUNT,
    IDC_CHK_SHOW_CHANNEL,
    IDC_CHK_SHOW_SERVER,
    IDC_CHK_SHOW_DISCONNECTED,
    IDC_CHK_SORT_SPEAKING,
    IDC_CHK_CONN_WARN,
    IDC_EDT_LOSS_WARN,
    IDC_EDT_PING_WARN,

    // Appearance (Tab 1)
    IDC_SLD_OPACITY = 300,
    IDC_LBL_OPACITY_VAL,
    IDC_CHK_RESPONSIVE_WIDTH,
    IDC_EDT_WIDTH,
    IDC_EDT_MAX_MEMBERS,
    IDC_EDT_ROW_HEIGHT,
    IDC_EDT_AVATAR_SIZE,
    IDC_EDT_FONT_SIZE,
    IDC_CHK_COMPACT,
    IDC_CHK_SUPER_COMPACT,
    IDC_CHK_SPEAKING_HL,
    IDC_CHK_SPEAKING_PULSE,
    IDC_CHK_SHOW_AVATARS,
    IDC_CMB_THEME,
    IDC_EDT_ACCENT,

    // Position (Tab 2)
    IDC_CMB_MONITOR_MODE = 400,
    IDC_CMB_MONITOR,
    IDC_CMB_ANCHOR,
    IDC_LBL_REL_POS,
    IDC_BTN_RESET_POS,
    IDC_BTN_EDIT_MODE,

    // Behavior (Tab 3)
    IDC_CHK_TOPMOST = 500,
    IDC_CHK_CLICK_THROUGH,
    IDC_EDT_HK_VIS,
    IDC_BTN_HK_VIS_CLEAR,
    IDC_EDT_HK_EDIT,
    IDC_BTN_HK_EDIT_CLEAR,
    IDC_EDT_HK_CLICK,
    IDC_BTN_HK_CLICK_CLEAR,
    IDC_LBL_HK_STATUS,
    IDC_BTN_TOGGLE_VIS,

    // Game Detection (Tab 4)
    IDC_CHK_AUTO_SHOW = 600,
    IDC_CHK_AUTO_HIDE,
    IDC_EDT_START_DEBOUNCE,
    IDC_EDT_EXIT_GRACE,
    IDC_LST_GAMES,
    IDC_EDT_ADD_GAME,
    IDC_BTN_ADD_GAME,
    IDC_BTN_REMOVE_GAME,
    IDC_CMB_RUNNING_PROCS,
    IDC_BTN_REFRESH_PROCS,
    IDC_BTN_ADD_RUNNING,
    IDC_LBL_GAME_HINT,

    // About / Diagnostics (Tab 5)
    IDC_EDT_DIAGNOSTICS = 700,
    IDC_BTN_COPY_DIAG,
    IDC_BTN_OPEN_FOLDER,
};

int ParseIntBounded(HWND edit, int fallback, int minVal, int maxVal) {
    wchar_t buf[64]{};
    GetWindowTextW(edit, buf, static_cast<int>(std::size(buf)));
    const wchar_t* p = buf;
    while (*p == L' ' || *p == L'\t') {
        ++p;
    }
    if (*p == L'\0') {
        return fallback;
    }
    wchar_t* end = nullptr;
    const long val = std::wcstol(p, &end, 10);
    if (end == p) {
        return fallback;
    }
    return std::clamp(static_cast<int>(val), minVal, maxVal);
}

// Locale-independent decimal parser: immune to Qt host LC_NUMERIC comma locales and accepts
// either '.' or ',' decimal separator (plus optional trailing '%' and whitespace).
bool ParseLocaleIndependentDouble(std::wstring_view raw, double& outValue) {
    std::size_t i = 0;
    while (i < raw.size() && (raw[i] == L' ' || raw[i] == L'\t')) {
        ++i;
    }
    std::size_t end = raw.size();
    while (end > i && (raw[end - 1] == L' ' || raw[end - 1] == L'\t' || raw[end - 1] == L'%')) {
        --end;
    }
    if (i >= end) {
        return false;
    }

    double intPart  = 0.0;
    double fracPart = 0.0;
    double fracDiv  = 1.0;
    bool   sawDigit = false;
    bool   inFrac   = false;

    for (std::size_t k = i; k < end; ++k) {
        const wchar_t ch = raw[k];
        if (ch >= L'0' && ch <= L'9') {
            sawDigit = true;
            const int d = static_cast<int>(ch - L'0');
            if (!inFrac) {
                intPart = intPart * 10.0 + static_cast<double>(d);
            } else {
                fracDiv *= 10.0;
                fracPart += static_cast<double>(d) / fracDiv;
            }
        } else if (!inFrac && (ch == L'.' || ch == L',' || ch == L'\u066B')) {
            inFrac = true;
        } else {
            return false;
        }
    }
    if (!sawDigit) {
        return false;
    }
    outValue = intPart + fracPart;
    return std::isfinite(outValue);
}

double ParseDoubleBounded(HWND edit, double fallback, double minVal, double maxVal) {
    wchar_t buf[64]{};
    GetWindowTextW(edit, buf, static_cast<int>(std::size(buf)));
    double val = 0.0;
    if (!ParseLocaleIndependentDouble(buf, val)) {
        return fallback;
    }
    return std::clamp(val, minVal, maxVal);
}

std::wstring GetControlText(HWND ctrl) {
    const int len = GetWindowTextLengthW(ctrl);
    if (len <= 0) {
        return {};
    }
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(ctrl, buf.data(), len + 1);
    buf.resize(static_cast<size_t>(len));
    return buf;
}

bool IsModifierKey(WPARAM vk) {
    return vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
           vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
           vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
           vk == VK_LWIN || vk == VK_RWIN;
}

bool IsStandaloneSafeHotkeyKey(WPARAM vk) {
    if (vk >= VK_F1 && vk <= VK_F24) {
        return true;
    }
    switch (vk) {
        case VK_PAUSE:
        case VK_SCROLL:
        case VK_INSERT:
        case VK_HOME:
        case VK_END:
        case VK_PRIOR:
        case VK_NEXT:
            return true;
        default:
            return false;
    }
}

} // namespace

SettingsWindow::~SettingsWindow() {
    Destroy();
}

int SettingsWindow::S(int px) const {
    return MulDiv(px, dpi_, 96);
}

bool SettingsWindow::ShowOrFocus(HINSTANCE instance,
                                 const Settings& currentSettings,
                                 const HotkeyStatus& hotkeyStatus,
                                 Callbacks callbacks) {
    workingSettings_ = currentSettings;
    hotkeyStatus_    = hotkeyStatus;
    callbacks_       = std::move(callbacks);

    if (hwnd_) {
        RefreshFromSettings(currentSettings, hotkeyStatus);
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
        return true;
    }

    instance_ = instance;

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC  = ICC_TAB_CLASSES | ICC_BAR_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WindowProcSetup;
    wc.hInstance     = instance_;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kSettingsWindowClass;

    if (!RegisterClassExW(&wc)) {
        const DWORD err = GetLastError();
        if (err != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }
    } else {
        classRegistered_ = true;
    }

    dpi_ = static_cast<int>(win32::GetDpiForMonitorSafe(MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY)));
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT winRc{ 0, 0, S(564), S(534) };
    AdjustWindowRectEx(&winRc, style, FALSE, 0);
    const int w = winRc.right - winRc.left;
    const int h = winRc.bottom - winRc.top;

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int x = work.left + ((work.right - work.left) - w) / 2;
    const int y = work.top + ((work.bottom - work.top) - h) / 2;

    hwnd_ = CreateWindowExW(
        0,
        kSettingsWindowClass,
        strings::kSettingsWindowTitle,
        style,
        x, y, w, h,
        nullptr, nullptr, instance_, this);
    if (!hwnd_) {
        return false;
    }

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    SetForegroundWindow(hwnd_);
    return true;
}

void SettingsWindow::ReleaseGdiResources() {
    if (font_) {
        DeleteObject(font_);
        font_ = nullptr;
    }
    if (fontBold_) {
        DeleteObject(fontBold_);
        fontBold_ = nullptr;
    }
    if (bgBrush_) {
        DeleteObject(bgBrush_);
        bgBrush_ = nullptr;
    }
}

void SettingsWindow::Destroy() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    pageControls_.clear();
    tabCtrl_   = nullptr;
    statusBar_ = nullptr;
    ReleaseGdiResources();
    if (classRegistered_ && instance_) {
        UnregisterClassW(kSettingsWindowClass, instance_);
        classRegistered_ = false;
    }
}

void SettingsWindow::RefreshPositionControls(const Settings& s) {
    workingSettings_.widthPx           = s.widthPx;
    workingSettings_.maxHeightPx       = s.maxHeightPx;
    workingSettings_.monitorMode       = s.monitorMode;
    workingSettings_.monitorDeviceName = s.monitorDeviceName;
    workingSettings_.anchor            = s.anchor;
    workingSettings_.relativeX         = s.relativeX;
    workingSettings_.relativeY         = s.relativeY;

    if (!hwnd_) {
        return;
    }
    SetWindowTextW(GetDlgItem(hwnd_, IDC_EDT_WIDTH), std::to_wstring(s.widthPx).c_str());
    SendMessageW(GetDlgItem(hwnd_, IDC_CMB_MONITOR_MODE), CB_SETCURSEL, static_cast<WPARAM>(s.monitorMode), 0);
    int monIdx = 0;
    for (size_t i = 0; i < monitorDevices_.size(); ++i) {
        if (_stricmp(monitorDevices_[i].c_str(), s.monitorDeviceName.c_str()) == 0) {
            monIdx = static_cast<int>(i);
            break;
        }
    }
    SendMessageW(GetDlgItem(hwnd_, IDC_CMB_MONITOR), CB_SETCURSEL, monIdx, 0);
    SendMessageW(GetDlgItem(hwnd_, IDC_CMB_ANCHOR), CB_SETCURSEL, static_cast<WPARAM>(s.anchor), 0);

    wchar_t posBuf[96]{};
    std::swprintf(posBuf, std::size(posBuf), L"Relative work-area position: X = %.1f%%, Y = %.1f%%",
                  s.relativeX * 100.0, s.relativeY * 100.0);
    SetWindowTextW(GetDlgItem(hwnd_, IDC_LBL_REL_POS), posBuf);
}

void SettingsWindow::RefreshClickThroughControl(bool clickThrough) {
    workingSettings_.clickThrough = clickThrough;
    if (!hwnd_) {
        return;
    }
    SendMessageW(GetDlgItem(hwnd_, IDC_CHK_CLICK_THROUGH), BM_SETCHECK,
                 clickThrough ? BST_CHECKED : BST_UNCHECKED, 0);
}

void SettingsWindow::RefreshFromSettings(const Settings& settings, const HotkeyStatus& hotkeyStatus) {
    workingSettings_ = settings;
    hotkeyStatus_    = hotkeyStatus;
    if (!hwnd_) {
        return;
    }
    LoadSettingsIntoControls(settings);
    UpdateHotkeyStatusText();
    RefreshDiagnostics();
}

void SettingsWindow::RefreshDiagnostics() {
    if (!hwnd_ || !callbacks_.onQueryDiagnostics) {
        return;
    }
    const DiagnosticsInfo info = callbacks_.onQueryDiagnostics();
    std::wostringstream ss;
    ss << L"Plugin: TS3 Voice Overlay v" << utf8::ToWide(info.pluginVersion) << L"\r\n";
    ss << L"Plugin API Version: " << info.pluginApiVersion << L"\r\n";
    ss << L"TeamSpeak ClientLib: " << utf8::ToWide(info.clientLibVersion) << L"\r\n";
    ss << L"Overlay Visible: " << (info.overlayVisible ? L"Yes" : L"No")
       << L" | Edit Mode: " << (info.editModeActive ? L"On" : L"Off") << L"\r\n";
    ss << L"Connection Health: " << (info.connectionHealth.empty() ? L"(unknown)" : utf8::ToWide(info.connectionHealth)) << L"\r\n";
    ss << L"Active Game Match: " << (info.activeGame.empty() ? L"(none)" : utf8::ToWide(info.activeGame)) << L"\r\n";
    ss << L"Hotkeys: " << utf8::ToWide(info.hotkeyStatus) << L"\r\n";
    ss << L"Settings File: " << utf8::ToWide(info.settingsPath) << L"\r\n";
    ss << L"Log File: " << utf8::ToWide(info.logPath) << L"\r\n\r\n";
    ss << strings::kFullscreenNote;

    if (HWND edt = GetDlgItem(hwnd_, IDC_EDT_DIAGNOSTICS)) {
        SetWindowTextW(edt, ss.str().c_str());
    }
}

void SettingsWindow::RegisterPageControl(int tabPage, HWND ctrl) {
    if (ctrl) {
        pageControls_.push_back(PageControl{ tabPage, ctrl });
    }
}

HWND SettingsWindow::AddControl(const wchar_t* cls, const wchar_t* text, DWORD style, DWORD exStyle,
                                int x, int y, int w, int h, int id, int tabPage) {
    HWND ctrl = CreateWindowExW(
        exStyle, cls, text, WS_CHILD | WS_VISIBLE | style,
        S(x), S(y), S(w), S(h),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance_, nullptr);
    if (ctrl && font_) {
        SendMessageW(ctrl, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }
    RegisterPageControl(tabPage, ctrl);
    return ctrl;
}

void SettingsWindow::BuildControls() {
    initializing_ = true;

    bgBrush_ = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
    font_ = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    fontBold_ = CreateFontW(-S(13), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    tabCtrl_ = CreateWindowExW(
        0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        S(12), S(12), S(540), S(448),
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TAB)), instance_, nullptr);
    SendMessageW(tabCtrl_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

    const wchar_t* tabNames[] = {
        strings::kTabGeneral,
        strings::kTabAppearance,
        strings::kTabPosition,
        strings::kTabBehavior,
        strings::kTabGameDetection,
        strings::kTabAbout
    };
    for (int i = 0; i < 6; ++i) {
        TCITEMW tie{};
        tie.mask    = TCIF_TEXT;
        tie.pszText = const_cast<LPWSTR>(tabNames[i]);
        TabCtrl_InsertItem(tabCtrl_, i, &tie);
    }

    const int px = 28;
    const int py = 54;

    // ------------------------------------------------------------------ Tab 0: General
    AddControl(L"BUTTON", L"Enable voice overlay", BS_AUTOCHECKBOX, 0, px, py + 8, 300, 22, IDC_CHK_ENABLED, 0);
    AddControl(L"STATIC", L"Startup policy:", 0, 0, px, py + 40, 140, 20, -1, 0);
    HWND startPolicy = AddControl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 0, px + 150, py + 36, 260, 140, IDC_CMB_START_POLICY, 0);
    SendMessageW(startPolicy, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Hidden until a configured game starts"));
    SendMessageW(startPolicy, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Show immediately on load"));
    SendMessageW(startPolicy, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Always hidden until toggled"));

    AddControl(L"BUTTON", L"Show member count in footer", BS_AUTOCHECKBOX, 0, px, py + 72, 340, 22, IDC_CHK_SHOW_MEMBER_COUNT, 0);
    AddControl(L"BUTTON", L"Show current channel name", BS_AUTOCHECKBOX, 0, px, py + 98, 340, 22, IDC_CHK_SHOW_CHANNEL, 0);
    AddControl(L"BUTTON", L"Show server name", BS_AUTOCHECKBOX, 0, px, py + 124, 340, 22, IDC_CHK_SHOW_SERVER, 0);
    AddControl(L"BUTTON", L"Show disconnected / no-channel message", BS_AUTOCHECKBOX, 0, px, py + 150, 360, 22, IDC_CHK_SHOW_DISCONNECTED, 0);
    AddControl(L"BUTTON", L"Sort speaking members first (stable order)", BS_AUTOCHECKBOX, 0, px, py + 176, 380, 22, IDC_CHK_SORT_SPEAKING, 0);
    AddControl(L"BUTTON", L"Show packet-loss / ping warning badge (amber/orange)", BS_AUTOCHECKBOX, 0, px, py + 206, 420, 22, IDC_CHK_CONN_WARN, 0);

    AddControl(L"STATIC", L"Packet loss \u2265 (%):", 0, 0, px + 20, py + 236, 118, 20, -1, 0);
    AddControl(L"EDIT", L"2.0", ES_AUTOHSCROLL | WS_BORDER, 0, px + 142, py + 233, 56, 24, IDC_EDT_LOSS_WARN, 0);
    AddControl(L"STATIC", L"Ping \u2265 (ms):", 0, 0, px + 220, py + 236, 86, 20, -1, 0);
    AddControl(L"EDIT", L"120", ES_NUMBER | ES_AUTOHSCROLL | WS_BORDER, 0, px + 310, py + 233, 64, 24, IDC_EDT_PING_WARN, 0);

    AddControl(L"STATIC", L"Scope: Displays members in your current voice channel only (per server tab).",
               0, 0, px, py + 272, 490, 34, -1, 0);
    AddControl(L"STATIC", strings::kFullscreenNote,
               0, 0, px, py + 314, 490, 62, -1, 0);

    // ------------------------------------------------------------------ Tab 1: Appearance
    AddControl(L"STATIC", L"Opacity:", 0, 0, px, py + 10, 110, 20, -1, 1);
    HWND sldOpacity = AddControl(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_AUTOTICKS, 0, px + 118, py + 4, 260, 28, IDC_SLD_OPACITY, 1);
    SendMessageW(sldOpacity, TBM_SETRANGE, TRUE, MAKELPARAM(15, 100));
    SendMessageW(sldOpacity, TBM_SETTICFREQ, 15, 0);
    AddControl(L"STATIC", L"85%", 0, 0, px + 390, py + 10, 60, 20, IDC_LBL_OPACITY_VAL, 1);

    AddControl(L"STATIC", L"Max width (px, 120-480):", 0, 0, px, py + 46, 165, 20, -1, 1);
    AddControl(L"EDIT", L"210", ES_NUMBER | WS_BORDER, 0, px + 170, py + 43, 80, 24, IDC_EDT_WIDTH, 1);

    AddControl(L"STATIC", L"Max visible users (1-10):", 0, 0, px + 275, py + 46, 165, 20, -1, 1);
    AddControl(L"EDIT", L"10", ES_NUMBER | WS_BORDER, 0, px + 440, py + 43, 70, 24, IDC_EDT_MAX_MEMBERS, 1);

    AddControl(L"STATIC", L"Row height (px, 20-64):", 0, 0, px, py + 80, 165, 20, -1, 1);
    AddControl(L"EDIT", L"26", ES_NUMBER | WS_BORDER, 0, px + 170, py + 77, 80, 24, IDC_EDT_ROW_HEIGHT, 1);

    AddControl(L"STATIC", L"Avatar size (px, 14-48):", 0, 0, px + 275, py + 80, 165, 20, -1, 1);
    AddControl(L"EDIT", L"20", ES_NUMBER | WS_BORDER, 0, px + 440, py + 77, 70, 24, IDC_EDT_AVATAR_SIZE, 1);

    AddControl(L"STATIC", L"Font size (pt, 8-18):", 0, 0, px, py + 114, 165, 20, -1, 1);
    AddControl(L"EDIT", L"11", ES_NUMBER | WS_BORDER, 0, px + 170, py + 111, 80, 24, IDC_EDT_FONT_SIZE, 1);

    AddControl(L"STATIC", L"Accent hex (#RRGGBB):", 0, 0, px + 275, py + 114, 146, 20, -1, 1);
    AddControl(L"EDIT", L"#22C55E", WS_BORDER, 0, px + 425, py + 111, 85, 24, IDC_EDT_ACCENT, 1);

    AddControl(L"STATIC", L"Theme preset:", 0, 0, px, py + 150, 120, 20, -1, 1);
    HWND themeCmb = AddControl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 0, px + 170, py + 146, 180, 120, IDC_CMB_THEME, 1);
    SendMessageW(themeCmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Obsidian (Dark Neutral)"));
    SendMessageW(themeCmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Slate (Cool Dark)"));
    SendMessageW(themeCmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Midnight (Deep Ink)"));

    AddControl(L"BUTTON", L"Auto-size width to usernames (responsive)", BS_AUTOCHECKBOX, 0, px, py + 184, 340, 22, IDC_CHK_RESPONSIVE_WIDTH, 1);
    AddControl(L"BUTTON", L"Ultra-compact mode", BS_AUTOCHECKBOX, 0, px, py + 210, 240, 22, IDC_CHK_COMPACT, 1);
    AddControl(L"BUTTON", L"Super-compact mode (no avatars, no background)", BS_AUTOCHECKBOX, 0, px, py + 236, 360, 22, IDC_CHK_SUPER_COMPACT, 1);
    AddControl(L"BUTTON", L"Show avatars (with initials fallback)", BS_AUTOCHECKBOX, 0, px, py + 262, 300, 22, IDC_CHK_SHOW_AVATARS, 1);
    AddControl(L"BUTTON", L"Highlight speaking members", BS_AUTOCHECKBOX, 0, px, py + 288, 300, 22, IDC_CHK_SPEAKING_HL, 1);
    AddControl(L"BUTTON", L"Subtle pulse animation while speaking", BS_AUTOCHECKBOX, 0, px, py + 314, 320, 22, IDC_CHK_SPEAKING_PULSE, 1);

    // ------------------------------------------------------------------ Tab 2: Position
    AddControl(L"STATIC", L"Monitor selection:", 0, 0, px, py + 14, 140, 20, -1, 2);
    HWND monMode = AddControl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 0, px + 150, py + 10, 280, 140, IDC_CMB_MONITOR_MODE, 2);
    SendMessageW(monMode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Primary monitor"));
    SendMessageW(monMode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Specific monitor"));
    SendMessageW(monMode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Follow configured game window"));

    AddControl(L"STATIC", L"Target monitor:", 0, 0, px, py + 54, 140, 20, -1, 2);
    AddControl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 0, px + 150, py + 50, 340, 160, IDC_CMB_MONITOR, 2);

    AddControl(L"STATIC", L"Anchor:", 0, 0, px, py + 94, 140, 20, -1, 2);
    HWND anchorCmb = AddControl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 0, px + 150, py + 90, 220, 140, IDC_CMB_ANCHOR, 2);
    SendMessageW(anchorCmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Top Left"));
    SendMessageW(anchorCmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Top Right"));
    SendMessageW(anchorCmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Bottom Left"));
    SendMessageW(anchorCmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Bottom Right"));
    SendMessageW(anchorCmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Custom (dragged)"));

    AddControl(L"STATIC", L"Relative position: (0.02, 0.04)", 0, 0, px, py + 136, 400, 20, IDC_LBL_REL_POS, 2);
    AddControl(L"BUTTON", strings::kBtnToggleEditMode, BS_PUSHBUTTON, 0, px, py + 174, 170, 30, IDC_BTN_EDIT_MODE, 2);
    AddControl(L"BUTTON", strings::kBtnResetPosition, BS_PUSHBUTTON, 0, px + 186, py + 174, 150, 30, IDC_BTN_RESET_POS, 2);

    AddControl(L"STATIC",
               L"Tip: Enable Edit Mode to temporarily disable click-through, drag the overlay to any "
               L"monitor, and resize it using the bottom-right handle. Positions are stored relative "
               L"to the monitor work area and clamped automatically if resolution or DPI changes.",
               0, 0, px, py + 224, 490, 72, -1, 2);

    // ------------------------------------------------------------------ Tab 3: Behavior
    AddControl(L"BUTTON", L"Always on top", BS_AUTOCHECKBOX, 0, px, py + 10, 240, 22, IDC_CHK_TOPMOST, 3);
    AddControl(L"BUTTON", L"Click-through mode (mouse passes to game below)", BS_AUTOCHECKBOX, 0, px, py + 40, 380, 22, IDC_CHK_CLICK_THROUGH, 3);

    AddControl(L"STATIC", L"Global hotkeys (click a box and press a key combination):", 0, 0, px, py + 84, 440, 20, -1, 3);

    AddControl(L"STATIC", L"Toggle overlay visibility:", 0, 0, px, py + 118, 170, 20, -1, 3);
    HWND hkVis = AddControl(L"EDIT", L"", ES_READONLY | WS_BORDER, 0, px + 178, py + 114, 210, 24, IDC_EDT_HK_VIS, 3);
    AddControl(L"BUTTON", L"Clear", BS_PUSHBUTTON, 0, px + 398, py + 114, 72, 24, IDC_BTN_HK_VIS_CLEAR, 3);

    AddControl(L"STATIC", L"Toggle Edit Mode:", 0, 0, px, py + 154, 170, 20, -1, 3);
    HWND hkEdit = AddControl(L"EDIT", L"", ES_READONLY | WS_BORDER, 0, px + 178, py + 150, 210, 24, IDC_EDT_HK_EDIT, 3);
    AddControl(L"BUTTON", L"Clear", BS_PUSHBUTTON, 0, px + 398, py + 150, 72, 24, IDC_BTN_HK_EDIT_CLEAR, 3);

    AddControl(L"STATIC", L"Toggle click-through:", 0, 0, px, py + 190, 170, 20, -1, 3);
    HWND hkClick = AddControl(L"EDIT", L"", ES_READONLY | WS_BORDER, 0, px + 178, py + 186, 210, 24, IDC_EDT_HK_CLICK, 3);
    AddControl(L"BUTTON", L"Clear", BS_PUSHBUTTON, 0, px + 398, py + 186, 72, 24, IDC_BTN_HK_CLICK_CLEAR, 3);

    SetWindowSubclass(hkVis,   HotkeyEditProc, 1, reinterpret_cast<DWORD_PTR>(this));
    SetWindowSubclass(hkEdit,  HotkeyEditProc, 2, reinterpret_cast<DWORD_PTR>(this));
    SetWindowSubclass(hkClick, HotkeyEditProc, 3, reinterpret_cast<DWORD_PTR>(this));

    AddControl(L"STATIC", L"", 0, 0, px, py + 230, 490, 38, IDC_LBL_HK_STATUS, 3);
    AddControl(L"BUTTON", strings::kBtnToggleVisibility, BS_PUSHBUTTON, 0, px, py + 278, 170, 30, IDC_BTN_TOGGLE_VIS, 3);

    // ------------------------------------------------------------------ Tab 4: Game Detection
    AddControl(L"BUTTON", L"Auto-show overlay when a configured game starts", BS_AUTOCHECKBOX, 0, px, py + 8, 420, 22, IDC_CHK_AUTO_SHOW, 4);
    AddControl(L"BUTTON", L"Auto-hide overlay after configured games exit", BS_AUTOCHECKBOX, 0, px, py + 34, 420, 22, IDC_CHK_AUTO_HIDE, 4);

    AddControl(L"STATIC", L"Start debounce (s):", 0, 0, px, py + 66, 130, 20, -1, 4);
    AddControl(L"EDIT", L"1", ES_NUMBER | WS_BORDER, 0, px + 132, py + 63, 56, 24, IDC_EDT_START_DEBOUNCE, 4);
    AddControl(L"STATIC", L"Exit grace (s):", 0, 0, px + 216, py + 66, 100, 20, -1, 4);
    AddControl(L"EDIT", L"5", ES_NUMBER | WS_BORDER, 0, px + 318, py + 63, 56, 24, IDC_EDT_EXIT_GRACE, 4);

    AddControl(L"STATIC", L"Configured game executables (basename only, case-insensitive):", 0, 0, px, py + 96, 460, 18, -1, 4);
    AddControl(L"LISTBOX", L"", LBS_NOTIFY | WS_VSCROLL | WS_BORDER, 0, px, py + 116, 360, 112, IDC_LST_GAMES, 4);
    AddControl(L"BUTTON", strings::kBtnRemoveSelected, BS_PUSHBUTTON, 0, px + 372, py + 116, 130, 28, IDC_BTN_REMOVE_GAME, 4);

    AddControl(L"EDIT", L"", WS_BORDER, 0, px, py + 236, 360, 24, IDC_EDT_ADD_GAME, 4);
    AddControl(L"BUTTON", strings::kBtnAddProcess, BS_PUSHBUTTON, 0, px + 372, py + 234, 130, 28, IDC_BTN_ADD_GAME, 4);

    AddControl(L"STATIC", L"Add from currently running processes:", 0, 0, px, py + 270, 320, 18, -1, 4);
    AddControl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 0, px, py + 290, 268, 200, IDC_CMB_RUNNING_PROCS, 4);
    AddControl(L"BUTTON", strings::kBtnRefreshProcesses, BS_PUSHBUTTON, 0, px + 276, py + 289, 110, 26, IDC_BTN_REFRESH_PROCS, 4);
    AddControl(L"BUTTON", L"Add", BS_PUSHBUTTON, 0, px + 394, py + 289, 108, 26, IDC_BTN_ADD_RUNNING, 4);

    AddControl(L"STATIC", strings::kGameNotConfiguredHint, 0, 0, px, py + 322, 502, 76, IDC_LBL_GAME_HINT, 4);

    // ------------------------------------------------------------------ Tab 5: About / Diagnostics
    AddControl(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_BORDER,
               0, px, py + 10, 496, 290, IDC_EDT_DIAGNOSTICS, 5);
    AddControl(L"BUTTON", strings::kBtnCopyDiagnostics, BS_PUSHBUTTON, 0, px, py + 316, 195, 30, IDC_BTN_COPY_DIAG, 5);
    AddControl(L"BUTTON", strings::kBtnOpenLogFolder, BS_PUSHBUTTON, 0, px + 210, py + 316, 160, 30, IDC_BTN_OPEN_FOLDER, 5);

    // ------------------------------------------------------------------ Persistent bottom bar
    AddControl(L"STATIC", L"", 0, 0, 14, 466, 536, 20, IDC_STATUS_TEXT, -1);
    AddControl(L"BUTTON", strings::kBtnRestoreDefaults, BS_PUSHBUTTON, 0, 14, 490, 140, 30, IDC_BTN_RESTORE, -1);
    AddControl(L"BUTTON", strings::kBtnApply, BS_DEFPUSHBUTTON, 0, 362, 490, 90, 30, IDC_BTN_APPLY, -1);
    AddControl(L"BUTTON", strings::kBtnClose, BS_PUSHBUTTON, 0, 462, 490, 90, 30, IDC_BTN_CLOSE, -1);

    statusBar_ = GetDlgItem(hwnd_, IDC_STATUS_TEXT);

    PopulateMonitors();
    PopulateRunningProcesses();
    LoadSettingsIntoControls(workingSettings_);
    UpdateHotkeyStatusText();
    RefreshDiagnostics();
    ShowTabPage(0);

    initializing_ = false;
}

void SettingsWindow::ShowTabPage(int tabIndex) {
    activeTab_ = tabIndex;
    for (const auto& entry : pageControls_) {
        if (entry.tabPage == -1) {
            continue;
        }
        ShowWindow(entry.hwnd, (entry.tabPage == tabIndex) ? SW_SHOW : SW_HIDE);
    }
    if (tabIndex == 4) {
        UpdateGameHintVisibility();
    } else if (tabIndex == 5) {
        RefreshDiagnostics();
    }
}

void SettingsWindow::PopulateMonitors() {
    HWND cmb = GetDlgItem(hwnd_, IDC_CMB_MONITOR);
    if (!cmb) return;
    SendMessageW(cmb, CB_RESETCONTENT, 0, 0);
    monitorDevices_.clear();

    const auto monitors = win32::EnumerateMonitors();
    for (const auto& mon : monitors) {
        monitorDevices_.push_back(mon.deviceName);
        SendMessageW(cmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(utf8::ToWide(mon.friendlyLabel).c_str()));
    }
}

void SettingsWindow::PopulateRunningProcesses() {
    HWND cmb = GetDlgItem(hwnd_, IDC_CMB_RUNNING_PROCS);
    if (!cmb) return;
    SendMessageW(cmb, CB_RESETCONTENT, 0, 0);
    const auto procs = win32::ListRunningExecutableNames();
    for (const auto& name : procs) {
        SendMessageW(cmb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(utf8::ToWide(name).c_str()));
    }
    if (!procs.empty()) {
        SendMessageW(cmb, CB_SETCURSEL, 0, 0);
    }
}

void SettingsWindow::LoadSettingsIntoControls(const Settings& s) {
    auto setChk = [&](int id, bool checked) {
        SendMessageW(GetDlgItem(hwnd_, id), BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
    };
    auto setInt = [&](int id, int value) {
        SetWindowTextW(GetDlgItem(hwnd_, id), std::to_wstring(value).c_str());
    };

    // General
    setChk(IDC_CHK_ENABLED, s.overlayEnabled);
    SendMessageW(GetDlgItem(hwnd_, IDC_CMB_START_POLICY), CB_SETCURSEL, static_cast<WPARAM>(s.startPolicy), 0);
    setChk(IDC_CHK_SHOW_MEMBER_COUNT, s.showMemberCount);
    setChk(IDC_CHK_SHOW_CHANNEL, s.showChannelName);
    setChk(IDC_CHK_SHOW_SERVER, s.showServerName);
    setChk(IDC_CHK_SHOW_DISCONNECTED, s.showDisconnectedUi);
    setChk(IDC_CHK_SORT_SPEAKING, s.sortSpeakingFirst);
    setChk(IDC_CHK_CONN_WARN, s.showConnectionWarning);
    SetWindowTextW(GetDlgItem(hwnd_, IDC_EDT_LOSS_WARN), FormatPacketLossPercentFixed1(s.packetLossWarningPct).c_str());
    setInt(IDC_EDT_PING_WARN, s.pingWarningMs);

    // Appearance
    SendMessageW(GetDlgItem(hwnd_, IDC_SLD_OPACITY), TBM_SETPOS, TRUE, s.opacityPercent);
    UpdateOpacityLabel();
    setChk(IDC_CHK_RESPONSIVE_WIDTH, s.responsiveWidth);
    setInt(IDC_EDT_WIDTH, s.widthPx);
    setInt(IDC_EDT_MAX_MEMBERS, s.maxVisibleMembers);
    setInt(IDC_EDT_ROW_HEIGHT, s.rowHeightPx);
    setInt(IDC_EDT_AVATAR_SIZE, s.avatarSizePx);
    setInt(IDC_EDT_FONT_SIZE, s.fontSizePt);
    SetWindowTextW(GetDlgItem(hwnd_, IDC_EDT_ACCENT), utf8::ToWide(s.accentColorHex).c_str());
    SendMessageW(GetDlgItem(hwnd_, IDC_CMB_THEME), CB_SETCURSEL, static_cast<WPARAM>(s.theme), 0);
    setChk(IDC_CHK_COMPACT, s.compactMode);
    setChk(IDC_CHK_SUPER_COMPACT, s.superCompactMode);
    setChk(IDC_CHK_SHOW_AVATARS, s.showAvatars);
    setChk(IDC_CHK_SPEAKING_HL, s.speakingHighlight);
    setChk(IDC_CHK_SPEAKING_PULSE, s.speakingPulse);

    // Position
    SendMessageW(GetDlgItem(hwnd_, IDC_CMB_MONITOR_MODE), CB_SETCURSEL, static_cast<WPARAM>(s.monitorMode), 0);
    int monIdx = 0;
    for (size_t i = 0; i < monitorDevices_.size(); ++i) {
        if (_stricmp(monitorDevices_[i].c_str(), s.monitorDeviceName.c_str()) == 0) {
            monIdx = static_cast<int>(i);
            break;
        }
    }
    SendMessageW(GetDlgItem(hwnd_, IDC_CMB_MONITOR), CB_SETCURSEL, monIdx, 0);
    SendMessageW(GetDlgItem(hwnd_, IDC_CMB_ANCHOR), CB_SETCURSEL, static_cast<WPARAM>(s.anchor), 0);

    wchar_t posBuf[96]{};
    std::swprintf(posBuf, std::size(posBuf), L"Relative work-area position: X = %.1f%%, Y = %.1f%%",
                  s.relativeX * 100.0, s.relativeY * 100.0);
    SetWindowTextW(GetDlgItem(hwnd_, IDC_LBL_REL_POS), posBuf);

    // Behavior
    setChk(IDC_CHK_TOPMOST, s.alwaysOnTop);
    setChk(IDC_CHK_CLICK_THROUGH, s.clickThrough);
    SetWindowTextW(GetDlgItem(hwnd_, IDC_EDT_HK_VIS),   win32::FormatHotkey(s.hotkeyToggleVis.modifiers, s.hotkeyToggleVis.virtualKey).c_str());
    SetWindowTextW(GetDlgItem(hwnd_, IDC_EDT_HK_EDIT),  win32::FormatHotkey(s.hotkeyEditMode.modifiers, s.hotkeyEditMode.virtualKey).c_str());
    SetWindowTextW(GetDlgItem(hwnd_, IDC_EDT_HK_CLICK), win32::FormatHotkey(s.hotkeyClickThru.modifiers, s.hotkeyClickThru.virtualKey).c_str());

    // Game detection
    setChk(IDC_CHK_AUTO_SHOW, s.autoShowOnGame);
    setChk(IDC_CHK_AUTO_HIDE, s.autoHideWhenNoGame);
    setInt(IDC_EDT_START_DEBOUNCE, s.startDebounceSeconds);
    setInt(IDC_EDT_EXIT_GRACE, s.exitGraceSeconds);

    HWND lst = GetDlgItem(hwnd_, IDC_LST_GAMES);
    SendMessageW(lst, LB_RESETCONTENT, 0, 0);
    for (const auto& exe : s.gameExecutables) {
        SendMessageW(lst, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(utf8::ToWide(exe).c_str()));
    }
    UpdateGameHintVisibility();
}

bool SettingsWindow::ReadControlsIntoSettings(Settings& outSettings, std::wstring& outError) const {
    auto getChk = [&](int id) {
        return SendMessageW(GetDlgItem(hwnd_, id), BM_GETCHECK, 0, 0) == BST_CHECKED;
    };

    Settings s = workingSettings_;

    // General
    s.overlayEnabled     = getChk(IDC_CHK_ENABLED);
    const int policyIdx  = static_cast<int>(SendMessageW(GetDlgItem(hwnd_, IDC_CMB_START_POLICY), CB_GETCURSEL, 0, 0));
    s.startPolicy        = (policyIdx >= 0 && policyIdx <= 2) ? static_cast<StartPolicy>(policyIdx) : StartPolicy::HiddenUntilGame;
    s.showMemberCount    = getChk(IDC_CHK_SHOW_MEMBER_COUNT);
    s.showChannelName    = getChk(IDC_CHK_SHOW_CHANNEL);
    s.showServerName     = getChk(IDC_CHK_SHOW_SERVER);
    s.showDisconnectedUi    = getChk(IDC_CHK_SHOW_DISCONNECTED);
    s.sortSpeakingFirst     = getChk(IDC_CHK_SORT_SPEAKING);
    s.showConnectionWarning = getChk(IDC_CHK_CONN_WARN);
    const double newLossWarn = ParseDoubleBounded(GetDlgItem(hwnd_, IDC_EDT_LOSS_WARN), s.packetLossWarningPct, 0.5, 50.0);
    const int    newPingWarn = ParseIntBounded(GetDlgItem(hwnd_, IDC_EDT_PING_WARN), s.pingWarningMs, 50, 1000);
    if (std::abs(newLossWarn - workingSettings_.packetLossWarningPct) >= 1e-4) {
        s.packetLossCriticalPct = (std::min)(100.0, (std::max)(newLossWarn + 1.0, std::round(newLossWarn * 2.5 * 10.0) / 10.0));
    }
    if (newPingWarn != workingSettings_.pingWarningMs) {
        s.pingCriticalMs = (std::min)(2000, (std::max)(newPingWarn + 40, static_cast<int>(std::lround(newPingWarn * (200.0 / 120.0)))));
    }
    s.packetLossWarningPct = newLossWarn;
    s.pingWarningMs        = newPingWarn;

    // Appearance
    s.opacityPercent     = static_cast<int>(SendMessageW(GetDlgItem(hwnd_, IDC_SLD_OPACITY), TBM_GETPOS, 0, 0));
    s.responsiveWidth    = getChk(IDC_CHK_RESPONSIVE_WIDTH);
    s.widthPx            = ParseIntBounded(GetDlgItem(hwnd_, IDC_EDT_WIDTH), s.widthPx, 120, 480);
    s.maxVisibleMembers  = ParseIntBounded(GetDlgItem(hwnd_, IDC_EDT_MAX_MEMBERS), s.maxVisibleMembers, 1, kMaxAutoSupportedMembers);
    s.rowHeightPx        = ParseIntBounded(GetDlgItem(hwnd_, IDC_EDT_ROW_HEIGHT), s.rowHeightPx, 20, 64);
    s.avatarSizePx       = ParseIntBounded(GetDlgItem(hwnd_, IDC_EDT_AVATAR_SIZE), s.avatarSizePx, 14, 48);
    s.fontSizePt         = ParseIntBounded(GetDlgItem(hwnd_, IDC_EDT_FONT_SIZE), s.fontSizePt, 8, 18);
    s.compactMode        = getChk(IDC_CHK_COMPACT);
    s.superCompactMode   = getChk(IDC_CHK_SUPER_COMPACT);
    s.showAvatars        = getChk(IDC_CHK_SHOW_AVATARS);
    s.speakingHighlight  = getChk(IDC_CHK_SPEAKING_HL);
    s.speakingPulse      = getChk(IDC_CHK_SPEAKING_PULSE);

    const int themeIdx   = static_cast<int>(SendMessageW(GetDlgItem(hwnd_, IDC_CMB_THEME), CB_GETCURSEL, 0, 0));
    s.theme              = (themeIdx >= 0 && themeIdx <= 2) ? static_cast<ThemePreset>(themeIdx) : ThemePreset::Obsidian;

    const std::string accentUtf8 = utf8::ToUtf8(GetControlText(GetDlgItem(hwnd_, IDC_EDT_ACCENT)));
    std::uint32_t dummyRgb = 0;
    if (!ParseHexColor(accentUtf8, dummyRgb)) {
        outError = L"Accent color must be a valid hex color such as #22C55E.";
        return false;
    }
    s.accentColorHex = accentUtf8;

    // Position
    const int monModeIdx = static_cast<int>(SendMessageW(GetDlgItem(hwnd_, IDC_CMB_MONITOR_MODE), CB_GETCURSEL, 0, 0));
    s.monitorMode        = (monModeIdx >= 0 && monModeIdx <= 2) ? static_cast<MonitorMode>(monModeIdx) : MonitorMode::Primary;
    const int monIdx     = static_cast<int>(SendMessageW(GetDlgItem(hwnd_, IDC_CMB_MONITOR), CB_GETCURSEL, 0, 0));
    if (monIdx >= 0 && static_cast<size_t>(monIdx) < monitorDevices_.size()) {
        s.monitorDeviceName = monitorDevices_[static_cast<size_t>(monIdx)];
    }
    const int anchorIdx  = static_cast<int>(SendMessageW(GetDlgItem(hwnd_, IDC_CMB_ANCHOR), CB_GETCURSEL, 0, 0));
    s.anchor             = (anchorIdx >= 0 && anchorIdx <= 4) ? static_cast<OverlayAnchor>(anchorIdx) : OverlayAnchor::TopLeft;

    // Behavior
    s.alwaysOnTop  = getChk(IDC_CHK_TOPMOST);
    s.clickThrough = getChk(IDC_CHK_CLICK_THROUGH);

    const bool dupVisEdit = s.hotkeyToggleVis.IsBound() && (s.hotkeyToggleVis == s.hotkeyEditMode);
    const bool dupVisClk  = s.hotkeyToggleVis.IsBound() && (s.hotkeyToggleVis == s.hotkeyClickThru);
    const bool dupEditClk = s.hotkeyEditMode.IsBound()  && (s.hotkeyEditMode == s.hotkeyClickThru);
    if (dupVisEdit || dupVisClk || dupEditClk) {
        outError = L"Each global hotkey must use a distinct key combination.";
        return false;
    }

    // Game detection
    s.autoShowOnGame       = getChk(IDC_CHK_AUTO_SHOW);
    s.autoHideWhenNoGame   = getChk(IDC_CHK_AUTO_HIDE);
    s.startDebounceSeconds = ParseIntBounded(GetDlgItem(hwnd_, IDC_EDT_START_DEBOUNCE), s.startDebounceSeconds, 0, 30);
    s.exitGraceSeconds     = ParseIntBounded(GetDlgItem(hwnd_, IDC_EDT_EXIT_GRACE), s.exitGraceSeconds, 0, 60);

    HWND lst = GetDlgItem(hwnd_, IDC_LST_GAMES);
    const int count = static_cast<int>(SendMessageW(lst, LB_GETCOUNT, 0, 0));
    s.gameExecutables.clear();
    for (int i = 0; i < count; ++i) {
        const int len = static_cast<int>(SendMessageW(lst, LB_GETTEXTLEN, i, 0));
        if (len <= 0) continue;
        std::wstring item(static_cast<size_t>(len) + 1, L'\0');
        SendMessageW(lst, LB_GETTEXT, i, reinterpret_cast<LPARAM>(item.data()));
        item.resize(static_cast<size_t>(len));
        s.gameExecutables.push_back(utf8::ToUtf8(item));
    }

    s.Validate();
    outSettings = std::move(s);
    return true;
}

void SettingsWindow::UpdateOpacityLabel() {
    const int val = static_cast<int>(SendMessageW(GetDlgItem(hwnd_, IDC_SLD_OPACITY), TBM_GETPOS, 0, 0));
    SetWindowTextW(GetDlgItem(hwnd_, IDC_LBL_OPACITY_VAL), (std::to_wstring(val) + L"%").c_str());
}

void SettingsWindow::UpdateGameHintVisibility() {
    if (activeTab_ != 4) return;
    HWND lst  = GetDlgItem(hwnd_, IDC_LST_GAMES);
    HWND hint = GetDlgItem(hwnd_, IDC_LBL_GAME_HINT);
    if (!lst || !hint) return;
    const int count = static_cast<int>(SendMessageW(lst, LB_GETCOUNT, 0, 0));
    ShowWindow(hint, (count == 0) ? SW_SHOW : SW_HIDE);
}

void SettingsWindow::UpdateHotkeyStatusText() {
    HWND lbl = GetDlgItem(hwnd_, IDC_LBL_HK_STATUS);
    if (!lbl) return;
    SetWindowTextW(lbl, utf8::ToWide(hotkeyStatus_.summary).c_str());
}

void SettingsWindow::HandleHotkeyKeyDown(int controlId, WPARAM vk) {
    if (IsModifierKey(vk)) {
        return;
    }
    if (vk == VK_ESCAPE) {
        SetWindowTextW(statusBar_, L"Hotkey unchanged (press Backspace or Delete to clear).");
        return;
    }

    UINT mods = 0;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) mods |= MOD_CONTROL;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0)    mods |= MOD_ALT;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)   mods |= MOD_SHIFT;
    if ((GetKeyState(VK_LWIN) & 0x8000) != 0 || (GetKeyState(VK_RWIN) & 0x8000) != 0) mods |= MOD_WIN;

    HotkeyBinding binding{ mods, static_cast<std::uint32_t>(vk) };
    if ((vk == VK_BACK || vk == VK_DELETE) && mods == 0) {
        binding = HotkeyBinding{ 0, 0 };
    } else if (mods == 0 && !IsStandaloneSafeHotkeyKey(vk)) {
        SetWindowTextW(statusBar_, L"Include Ctrl, Alt, Shift, or Win (or use F1-F24) for global hotkeys.");
        return;
    }

    if (controlId == IDC_EDT_HK_VIS) {
        workingSettings_.hotkeyToggleVis = binding;
    } else if (controlId == IDC_EDT_HK_EDIT) {
        workingSettings_.hotkeyEditMode = binding;
    } else if (controlId == IDC_EDT_HK_CLICK) {
        workingSettings_.hotkeyClickThru = binding;
    }
    SetWindowTextW(GetDlgItem(hwnd_, controlId), win32::FormatHotkey(binding.modifiers, binding.virtualKey).c_str());
    SetWindowTextW(statusBar_, L"Click Apply to save and register the updated hotkey.");
}

LRESULT CALLBACK SettingsWindow::HotkeyEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                                UINT_PTR subId, DWORD_PTR refData) {
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, HotkeyEditProc, subId);
        return DefSubclassProc(hwnd, msg, wParam, lParam);
    }
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        auto* self = reinterpret_cast<SettingsWindow*>(refData);
        if (self) {
            self->HandleHotkeyKeyDown(GetDlgCtrlID(hwnd), wParam);
            return 0;
        }
    }
    if (msg == WM_CHAR || msg == WM_SYSCHAR) {
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK SettingsWindow::WindowProcSetup(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        auto* self = static_cast<SettingsWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(WindowProcThunk));
        self->hwnd_ = hwnd;
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK SettingsWindow::WindowProcThunk(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return self->HandleMessage(msg, wParam, lParam);
}

LRESULT SettingsWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE:
            BuildControls();
            return 0;

        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetBkMode(hdc, TRANSPARENT);
            return reinterpret_cast<LRESULT>(bgBrush_);
        }

        case WM_HSCROLL:
            if (reinterpret_cast<HWND>(lParam) == GetDlgItem(hwnd_, IDC_SLD_OPACITY)) {
                UpdateOpacityLabel();
            }
            return 0;

        case WM_NOTIFY: {
            auto* hdr = reinterpret_cast<NMHDR*>(lParam);
            if (hdr && hdr->idFrom == IDC_TAB && hdr->code == TCN_SELCHANGE) {
                ShowTabPage(TabCtrl_GetCurSel(tabCtrl_));
            }
            return 0;
        }

        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);
            if (initializing_ || code != BN_CLICKED) {
                return 0;
            }

            switch (id) {
                case IDC_BTN_APPLY: {
                    Settings next;
                    std::wstring err;
                    if (!ReadControlsIntoSettings(next, err)) {
                        MessageBoxW(hwnd_, err.c_str(), strings::kSettingsWindowTitle, MB_OK | MB_ICONWARNING);
                        return 0;
                    }
                    workingSettings_ = next;
                    if (callbacks_.onApplySettings) {
                        callbacks_.onApplySettings(next);
                    }
                    SetWindowTextW(statusBar_, L"Settings applied and saved.");
                    return 0;
                }

                case IDC_BTN_CLOSE:
                    Destroy();
                    return 0;

                case IDC_BTN_RESTORE:
                    if (MessageBoxW(hwnd_, strings::kRestoreDefaultsConfirm, strings::kSettingsWindowTitle,
                                    MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        if (callbacks_.onRestoreDefaults) {
                            callbacks_.onRestoreDefaults();
                        }
                        SetWindowTextW(statusBar_, L"Defaults restored.");
                    }
                    return 0;

                case IDC_BTN_RESET_POS:
                    if (callbacks_.onResetPosition) {
                        callbacks_.onResetPosition();
                    }
                    SetWindowTextW(statusBar_, L"Position reset to Top-Left.");
                    return 0;

                case IDC_BTN_EDIT_MODE:
                    if (callbacks_.onToggleEditMode) {
                        callbacks_.onToggleEditMode();
                    }
                    return 0;

                case IDC_BTN_TOGGLE_VIS:
                    if (callbacks_.onToggleVisibility) {
                        callbacks_.onToggleVisibility();
                    }
                    return 0;

                case IDC_BTN_HK_VIS_CLEAR:
                    workingSettings_.hotkeyToggleVis = { 0, 0 };
                    SetWindowTextW(GetDlgItem(hwnd_, IDC_EDT_HK_VIS), L"None");
                    return 0;
                case IDC_BTN_HK_EDIT_CLEAR:
                    workingSettings_.hotkeyEditMode = { 0, 0 };
                    SetWindowTextW(GetDlgItem(hwnd_, IDC_EDT_HK_EDIT), L"None");
                    return 0;
                case IDC_BTN_HK_CLICK_CLEAR:
                    workingSettings_.hotkeyClickThru = { 0, 0 };
                    SetWindowTextW(GetDlgItem(hwnd_, IDC_EDT_HK_CLICK), L"None");
                    return 0;

                case IDC_BTN_ADD_GAME: {
                    const std::string raw = utf8::ToUtf8(GetControlText(GetDlgItem(hwnd_, IDC_EDT_ADD_GAME)));
                    const std::string norm = NormalizeExecutableName(raw);
                    if (norm.empty()) {
                        MessageBoxW(hwnd_, L"Enter a valid executable name (for example, cs2.exe).",
                                    strings::kSettingsWindowTitle, MB_OK | MB_ICONWARNING);
                        return 0;
                    }
                    HWND lst = GetDlgItem(hwnd_, IDC_LST_GAMES);
                    const std::wstring wNorm = utf8::ToWide(norm);
                    if (SendMessageW(lst, LB_FINDSTRINGEXACT, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(wNorm.c_str())) == LB_ERR) {
                        SendMessageW(lst, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wNorm.c_str()));
                    }
                    SetWindowTextW(GetDlgItem(hwnd_, IDC_EDT_ADD_GAME), L"");
                    UpdateGameHintVisibility();
                    SetWindowTextW(statusBar_, L"Executable added. Click Apply to activate.");
                    return 0;
                }

                case IDC_BTN_REMOVE_GAME: {
                    HWND lst = GetDlgItem(hwnd_, IDC_LST_GAMES);
                    const int sel = static_cast<int>(SendMessageW(lst, LB_GETCURSEL, 0, 0));
                    if (sel != LB_ERR) {
                        SendMessageW(lst, LB_DELETESTRING, sel, 0);
                        UpdateGameHintVisibility();
                        SetWindowTextW(statusBar_, L"Executable removed. Click Apply to save.");
                    }
                    return 0;
                }

                case IDC_BTN_REFRESH_PROCS:
                    PopulateRunningProcesses();
                    return 0;

                case IDC_BTN_ADD_RUNNING: {
                    HWND cmb = GetDlgItem(hwnd_, IDC_CMB_RUNNING_PROCS);
                    const int sel = static_cast<int>(SendMessageW(cmb, CB_GETCURSEL, 0, 0));
                    if (sel == CB_ERR) return 0;
                    const int len = static_cast<int>(SendMessageW(cmb, CB_GETLBTEXTLEN, sel, 0));
                    if (len <= 0) return 0;
                    std::wstring name(static_cast<size_t>(len) + 1, L'\0');
                    SendMessageW(cmb, CB_GETLBTEXT, sel, reinterpret_cast<LPARAM>(name.data()));
                    name.resize(static_cast<size_t>(len));

                    HWND lst = GetDlgItem(hwnd_, IDC_LST_GAMES);
                    if (SendMessageW(lst, LB_FINDSTRINGEXACT, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(name.c_str())) == LB_ERR) {
                        SendMessageW(lst, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
                    }
                    UpdateGameHintVisibility();
                    SetWindowTextW(statusBar_, L"Running process added. Click Apply to activate.");
                    return 0;
                }

                case IDC_BTN_COPY_DIAG: {
                    const std::wstring text = GetControlText(GetDlgItem(hwnd_, IDC_EDT_DIAGNOSTICS));
                    if (win32::CopyTextToClipboard(hwnd_, text)) {
                        SetWindowTextW(statusBar_, L"Diagnostic summary copied to clipboard.");
                    }
                    return 0;
                }

                case IDC_BTN_OPEN_FOLDER:
                    if (callbacks_.onOpenDataFolder) {
                        callbacks_.onOpenDataFolder();
                    }
                    return 0;

                default:
                    break;
            }
            break;
        }

        case WM_CLOSE:
            Destroy();
            return 0;

        case WM_DESTROY:
            hwnd_ = nullptr;
            pageControls_.clear();
            tabCtrl_   = nullptr;
            statusBar_ = nullptr;
            ReleaseGdiResources();
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

bool IsStandaloneSafeHotkeyKey(WPARAM vk) {
    if (vk >= VK_F1 && vk <= VK_F24) {
        return true;
    }
    switch (vk) {
        case VK_PAUSE:
        case VK_SCROLL:
        case VK_INSERT:
        case VK_HOME:
        case VK_END:
        case VK_PRIOR:
        case VK_NEXT:
            return true;
        default:
            return false;
    }
}

} // namespace ts3vo
