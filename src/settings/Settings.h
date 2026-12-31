#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ts3vo {

inline constexpr int kCurrentSettingsSchemaVersion = 2;
inline constexpr int kMaxAutoSupportedMembers      = 10;

enum class StartPolicy {
    HiddenUntilGame = 0,
    ShowOnLoad      = 1,
    AlwaysHidden    = 2
};

enum class OverlayAnchor {
    TopLeft = 0,
    TopRight,
    BottomLeft,
    BottomRight,
    Custom
};

enum class MonitorMode {
    Primary = 0,
    SpecificMonitor,
    FollowGameWindow
};

enum class ThemePreset {
    Obsidian = 0,
    Slate,
    Midnight
};

struct HotkeyBinding {
    // Win32 MOD_ALT (1), MOD_CONTROL (2), MOD_SHIFT (4), MOD_WIN (8)
    std::uint32_t modifiers  = 0;
    std::uint32_t virtualKey = 0;

    bool IsBound() const { return virtualKey != 0; }
    bool operator==(const HotkeyBinding& other) const {
        return modifiers == other.modifiers && virtualKey == other.virtualKey;
    }
    bool operator!=(const HotkeyBinding& other) const { return !(*this == other); }
};

struct Settings {
    int schemaVersion = kCurrentSettingsSchemaVersion;

    // General (compact Discord-style defaults: minimal chrome, focus on live voice members)
    bool        overlayEnabled      = true;
    StartPolicy startPolicy         = StartPolicy::HiddenUntilGame;
    bool        showMemberCount     = false;
    bool        showChannelName     = false;
    bool        showServerName      = false;
    bool        showDisconnectedUi     = true;
    bool        sortSpeakingFirst      = true;
    bool        showConnectionWarning  = true; // Shows signal/PL/ping badge only when degraded
    int         pingWarningMs          = 120;
    int         pingCriticalMs         = 200;
    double      packetLossWarningPct   = 2.0;
    double      packetLossCriticalPct  = 5.0;

    // Appearance (compact, responsive auto-sizing up to 10 visible members)
    int         opacityPercent      = 85;
    bool        responsiveWidth     = true;
    int         minWidthPx          = 96;
    int         widthPx             = 210; // Max width cap when responsiveWidth is true
    int         maxHeightPx         = 520;
    int         maxVisibleMembers   = 10;  // Auto-sizes 1..10 rows
    int         rowHeightPx         = 26;
    int         compactRowHeightPx  = 22;
    int         avatarSizePx        = 20;
    int         fontSizePt          = 11;
    bool        compactMode         = false;
    bool        superCompactMode    = false; // No avatars, no tinted background card, crisp floating text
    bool        speakingHighlight   = true;
    bool        speakingPulse       = true;
    bool        showAvatars         = true;
    ThemePreset theme               = ThemePreset::Obsidian;
    std::string accentColorHex      = "#22C55E";

    // Position
    MonitorMode   monitorMode       = MonitorMode::Primary;
    std::string   monitorDeviceName;
    OverlayAnchor anchor            = OverlayAnchor::TopLeft;
    double        relativeX         = 0.015;
    double        relativeY         = 0.035;

    // Behavior
    bool          alwaysOnTop       = true;
    bool          clickThrough      = true;
    HotkeyBinding hotkeyToggleVis   = { 0x0002 | 0x0001 | 0x0004, 'O' }; // Ctrl+Alt+Shift+O
    HotkeyBinding hotkeyEditMode    = { 0x0002 | 0x0001 | 0x0004, 'E' }; // Ctrl+Alt+Shift+E
    HotkeyBinding hotkeyClickThru   = { 0x0002 | 0x0001 | 0x0004, 'T' }; // Ctrl+Alt+Shift+T

    // Game Detection
    bool                     autoShowOnGame       = true;
    bool                     autoHideWhenNoGame   = true;
    int                      startDebounceSeconds = 1;
    int                      exitGraceSeconds     = 5;
    std::vector<std::string> gameExecutables;

    static Settings Defaults();
    void Validate();

    bool operator==(const Settings& other) const;
    bool operator!=(const Settings& other) const { return !(*this == other); }
};

std::string NormalizeExecutableName(const std::string& raw);
std::string SerializeSettingsJson(const Settings& settings);
bool ParseSettingsJson(const std::string& jsonText, Settings& outSettings, std::string& outError);
bool ParseHexColor(const std::string& hex, std::uint32_t& outRgb);

} // namespace ts3vo
