#include "settings/Settings.h"

#include "common/Utf8.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <unordered_set>

namespace ts3vo {
namespace {

using Json = nlohmann::json;

template <typename T>
T ReadOr(const Json& j, const char* key, const T& fallback) {
    auto it = j.find(key);
    if (it == j.end() || it->is_null()) {
        return fallback;
    }
    try {
        return it->get<T>();
    } catch (...) {
        return fallback;
    }
}

std::string StartPolicyToString(StartPolicy policy) {
    switch (policy) {
        case StartPolicy::HiddenUntilGame: return "hidden_until_game";
        case StartPolicy::ShowOnLoad:      return "show_on_load";
        case StartPolicy::AlwaysHidden:    return "always_hidden";
    }
    return "hidden_until_game";
}

StartPolicy StringToStartPolicy(const std::string& s) {
    const std::string lower = utf8::ToLowerAscii(utf8::Trim(s));
    if (lower == "show_on_load")  return StartPolicy::ShowOnLoad;
    if (lower == "always_hidden") return StartPolicy::AlwaysHidden;
    return StartPolicy::HiddenUntilGame;
}

std::string AnchorToString(OverlayAnchor anchor) {
    switch (anchor) {
        case OverlayAnchor::TopLeft:     return "top_left";
        case OverlayAnchor::TopRight:    return "top_right";
        case OverlayAnchor::BottomLeft:  return "bottom_left";
        case OverlayAnchor::BottomRight: return "bottom_right";
        case OverlayAnchor::Custom:      return "custom";
    }
    return "top_left";
}

OverlayAnchor StringToAnchor(const std::string& s) {
    const std::string lower = utf8::ToLowerAscii(utf8::Trim(s));
    if (lower == "top_right")    return OverlayAnchor::TopRight;
    if (lower == "bottom_left")  return OverlayAnchor::BottomLeft;
    if (lower == "bottom_right") return OverlayAnchor::BottomRight;
    if (lower == "custom")       return OverlayAnchor::Custom;
    return OverlayAnchor::TopLeft;
}

std::string MonitorModeToString(MonitorMode mode) {
    switch (mode) {
        case MonitorMode::Primary:          return "primary";
        case MonitorMode::SpecificMonitor:  return "specific";
        case MonitorMode::FollowGameWindow: return "follow_game";
    }
    return "primary";
}

MonitorMode StringToMonitorMode(const std::string& s) {
    const std::string lower = utf8::ToLowerAscii(utf8::Trim(s));
    if (lower == "specific")    return MonitorMode::SpecificMonitor;
    if (lower == "follow_game") return MonitorMode::FollowGameWindow;
    return MonitorMode::Primary;
}

std::string ThemeToString(ThemePreset theme) {
    switch (theme) {
        case ThemePreset::Obsidian: return "obsidian";
        case ThemePreset::Slate:    return "slate";
        case ThemePreset::Midnight: return "midnight";
    }
    return "obsidian";
}

ThemePreset StringToTheme(const std::string& s) {
    const std::string lower = utf8::ToLowerAscii(utf8::Trim(s));
    if (lower == "slate")    return ThemePreset::Slate;
    if (lower == "midnight") return ThemePreset::Midnight;
    return ThemePreset::Obsidian;
}

Json HotkeyToJson(const HotkeyBinding& hk) {
    return Json{
        { "modifiers", hk.modifiers },
        { "virtual_key", hk.virtualKey }
    };
}

HotkeyBinding HotkeyFromJson(const Json& j, const char* key, const HotkeyBinding& fallback) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_object()) {
        return fallback;
    }
    HotkeyBinding hk = fallback;
    hk.modifiers  = ReadOr<std::uint32_t>(*it, "modifiers", fallback.modifiers) & 0x0Fu;
    hk.virtualKey = ReadOr<std::uint32_t>(*it, "virtual_key", fallback.virtualKey) & 0xFFu;
    return hk;
}

bool IsFiniteInRange(double value) {
    return std::isfinite(value);
}

} // namespace

Settings Settings::Defaults() {
    return Settings{};
}

std::string NormalizeExecutableName(const std::string& raw) {
    std::string trimmed = utf8::Trim(raw);
    if (trimmed.size() >= 2 && trimmed.front() == '"' && trimmed.back() == '"') {
        trimmed = utf8::Trim(trimmed.substr(1, trimmed.size() - 2));
    }
    std::string base = utf8::Trim(utf8::ExtractBasename(trimmed));
    if (base.empty()) {
        return {};
    }
    for (unsigned char ch : base) {
        if (ch < 0x20 || ch == '<' || ch == '>' || ch == ':' || ch == '"' || ch == '|' || ch == '?' || ch == '*') {
            return {};
        }
    }
    return base;
}

bool ParseHexColor(const std::string& hex, std::uint32_t& outRgb) {
    std::string s = utf8::Trim(hex);
    if (s.size() == 7 && s[0] == '#') {
        s = s.substr(1);
    } else if (s.size() != 6) {
        return false;
    }
    std::uint32_t val = 0;
    for (char ch : s) {
        val <<= 4;
        if (ch >= '0' && ch <= '9') {
            val |= static_cast<std::uint32_t>(ch - '0');
        } else if (ch >= 'a' && ch <= 'f') {
            val |= static_cast<std::uint32_t>(ch - 'a' + 10);
        } else if (ch >= 'A' && ch <= 'F') {
            val |= static_cast<std::uint32_t>(ch - 'A' + 10);
        } else {
            return false;
        }
    }
    outRgb = val;
    return true;
}

void Settings::Validate() {
    schemaVersion        = kCurrentSettingsSchemaVersion;
    opacityPercent       = std::clamp(opacityPercent, 15, 100);
    minWidthPx           = std::clamp(minWidthPx, 76, 260);
    widthPx              = std::clamp(widthPx, 120, 480);
    if (minWidthPx > widthPx) {
        minWidthPx = widthPx;
    }
    maxHeightPx          = std::clamp(maxHeightPx, 120, 1400);
    maxVisibleMembers    = std::clamp(maxVisibleMembers, 1, kMaxAutoSupportedMembers);
    rowHeightPx          = std::clamp(rowHeightPx, 20, 64);
    compactRowHeightPx   = std::clamp(compactRowHeightPx, 18, 48);
    avatarSizePx         = std::clamp(avatarSizePx, 14, 48);
    fontSizePt            = std::clamp(fontSizePt, 8, 18);
    pingWarningMs         = std::clamp(pingWarningMs, 50, 1000);
    pingCriticalMs        = std::clamp(pingCriticalMs, (std::min)(2000, pingWarningMs + 20), 2000);
    if (!IsFiniteInRange(packetLossWarningPct))  packetLossWarningPct  = 2.0;
    if (!IsFiniteInRange(packetLossCriticalPct)) packetLossCriticalPct = 5.0;
    packetLossWarningPct  = std::clamp(packetLossWarningPct, 0.5, 50.0);
    packetLossCriticalPct = std::clamp(packetLossCriticalPct, (std::min)(100.0, packetLossWarningPct + 0.5), 100.0);
    startDebounceSeconds  = std::clamp(startDebounceSeconds, 0, 30);
    exitGraceSeconds     = std::clamp(exitGraceSeconds, 0, 60);

    if (!IsFiniteInRange(relativeX)) relativeX = 0.015;
    if (!IsFiniteInRange(relativeY)) relativeY = 0.035;
    relativeX = std::clamp(relativeX, 0.0, 1.0);
    relativeY = std::clamp(relativeY, 0.0, 1.0);

    std::uint32_t parsedRgb = 0;
    if (!ParseHexColor(accentColorHex, parsedRgb)) {
        accentColorHex = "#22C55E";
    } else if (accentColorHex.front() != '#') {
        accentColorHex = "#" + accentColorHex;
    }

    hotkeyToggleVis.modifiers  &= 0x0Fu;
    hotkeyToggleVis.virtualKey &= 0xFFu;
    hotkeyEditMode.modifiers   &= 0x0Fu;
    hotkeyEditMode.virtualKey  &= 0xFFu;
    hotkeyClickThru.modifiers  &= 0x0Fu;
    hotkeyClickThru.virtualKey &= 0xFFu;

    std::vector<std::string> cleaned;
    std::unordered_set<std::string> seenLower;
    cleaned.reserve(gameExecutables.size());
    for (const auto& entry : gameExecutables) {
        std::string norm = NormalizeExecutableName(entry);
        if (norm.empty()) {
            continue;
        }
        std::string lower = utf8::ToLowerAscii(norm);
        if (seenLower.insert(lower).second) {
            cleaned.push_back(std::move(norm));
        }
    }
    gameExecutables = std::move(cleaned);
}

bool Settings::operator==(const Settings& other) const {
    return schemaVersion == other.schemaVersion &&
           overlayEnabled == other.overlayEnabled &&
           startPolicy == other.startPolicy &&
           showMemberCount == other.showMemberCount &&
           showChannelName == other.showChannelName &&
           showServerName == other.showServerName &&
           showDisconnectedUi == other.showDisconnectedUi &&
           sortSpeakingFirst == other.sortSpeakingFirst &&
           showConnectionWarning == other.showConnectionWarning &&
           pingWarningMs == other.pingWarningMs &&
           pingCriticalMs == other.pingCriticalMs &&
           std::abs(packetLossWarningPct - other.packetLossWarningPct) < 1e-4 &&
           std::abs(packetLossCriticalPct - other.packetLossCriticalPct) < 1e-4 &&
           opacityPercent == other.opacityPercent &&
           responsiveWidth == other.responsiveWidth &&
           minWidthPx == other.minWidthPx &&
           widthPx == other.widthPx &&
           maxHeightPx == other.maxHeightPx &&
           maxVisibleMembers == other.maxVisibleMembers &&
           rowHeightPx == other.rowHeightPx &&
           compactRowHeightPx == other.compactRowHeightPx &&
           avatarSizePx == other.avatarSizePx &&
           fontSizePt == other.fontSizePt &&
           compactMode == other.compactMode &&
           superCompactMode == other.superCompactMode &&
           speakingHighlight == other.speakingHighlight &&
           speakingPulse == other.speakingPulse &&
           showAvatars == other.showAvatars &&
           theme == other.theme &&
           accentColorHex == other.accentColorHex &&
           monitorMode == other.monitorMode &&
           monitorDeviceName == other.monitorDeviceName &&
           anchor == other.anchor &&
           std::abs(relativeX - other.relativeX) < 1e-6 &&
           std::abs(relativeY - other.relativeY) < 1e-6 &&
           alwaysOnTop == other.alwaysOnTop &&
           clickThrough == other.clickThrough &&
           hotkeyToggleVis == other.hotkeyToggleVis &&
           hotkeyEditMode == other.hotkeyEditMode &&
           hotkeyClickThru == other.hotkeyClickThru &&
           autoShowOnGame == other.autoShowOnGame &&
           autoHideWhenNoGame == other.autoHideWhenNoGame &&
           startDebounceSeconds == other.startDebounceSeconds &&
           exitGraceSeconds == other.exitGraceSeconds &&
           gameExecutables == other.gameExecutables;
}

std::string SerializeSettingsJson(const Settings& input) {
    Settings s = input;
    s.Validate();

    Json j;
    j["schema_version"] = s.schemaVersion;
    j["general"] = {
        { "overlay_enabled", s.overlayEnabled },
        { "start_policy", StartPolicyToString(s.startPolicy) },
        { "show_member_count", s.showMemberCount },
        { "show_channel_name", s.showChannelName },
        { "show_server_name", s.showServerName },
        { "show_disconnected_ui", s.showDisconnectedUi },
        { "sort_speaking_first", s.sortSpeakingFirst },
        { "show_connection_warning", s.showConnectionWarning },
        { "ping_warning_ms", s.pingWarningMs },
        { "ping_critical_ms", s.pingCriticalMs },
        { "packet_loss_warning_pct", s.packetLossWarningPct },
        { "packet_loss_critical_pct", s.packetLossCriticalPct }
    };
    j["appearance"] = {
        { "opacity_percent", s.opacityPercent },
        { "responsive_width", s.responsiveWidth },
        { "min_width_px", s.minWidthPx },
        { "width_px", s.widthPx },
        { "max_height_px", s.maxHeightPx },
        { "max_visible_members", s.maxVisibleMembers },
        { "row_height_px", s.rowHeightPx },
        { "compact_row_height_px", s.compactRowHeightPx },
        { "avatar_size_px", s.avatarSizePx },
        { "font_size_pt", s.fontSizePt },
        { "compact_mode", s.compactMode },
        { "super_compact_mode", s.superCompactMode },
        { "speaking_highlight", s.speakingHighlight },
        { "speaking_pulse", s.speakingPulse },
        { "show_avatars", s.showAvatars },
        { "theme", ThemeToString(s.theme) },
        { "accent_color", s.accentColorHex }
    };
    j["position"] = {
        { "monitor_mode", MonitorModeToString(s.monitorMode) },
        { "monitor_device_name", s.monitorDeviceName },
        { "anchor", AnchorToString(s.anchor) },
        { "relative_x", s.relativeX },
        { "relative_y", s.relativeY }
    };
    j["behavior"] = {
        { "always_on_top", s.alwaysOnTop },
        { "click_through", s.clickThrough },
        { "hotkey_toggle_visibility", HotkeyToJson(s.hotkeyToggleVis) },
        { "hotkey_toggle_edit_mode", HotkeyToJson(s.hotkeyEditMode) },
        { "hotkey_toggle_click_through", HotkeyToJson(s.hotkeyClickThru) }
    };
    j["game_detection"] = {
        { "auto_show_on_game", s.autoShowOnGame },
        { "auto_hide_when_no_game", s.autoHideWhenNoGame },
        { "start_debounce_seconds", s.startDebounceSeconds },
        { "exit_grace_seconds", s.exitGraceSeconds },
        { "executables", s.gameExecutables }
    };

    return j.dump(2);
}

bool ParseSettingsJson(const std::string& jsonText, Settings& outSettings, std::string& outError) {
    Json root;
    try {
        root = Json::parse(jsonText);
    } catch (const std::exception& ex) {
        outError = ex.what();
        return false;
    }

    if (!root.is_object()) {
        outError = "Root JSON value must be an object";
        return false;
    }

    const int fileSchema = ReadOr<int>(root, "schema_version", 1);
    Settings s = Settings::Defaults();

    if (auto it = root.find("general"); it != root.end() && it->is_object()) {
        s.overlayEnabled     = ReadOr<bool>(*it, "overlay_enabled", s.overlayEnabled);
        s.startPolicy        = StringToStartPolicy(ReadOr<std::string>(*it, "start_policy", StartPolicyToString(s.startPolicy)));
        s.showDisconnectedUi    = ReadOr<bool>(*it, "show_disconnected_ui", s.showDisconnectedUi);
        s.sortSpeakingFirst     = ReadOr<bool>(*it, "sort_speaking_first", s.sortSpeakingFirst);
        s.showConnectionWarning = ReadOr<bool>(*it, "show_connection_warning", s.showConnectionWarning);
        s.pingWarningMs         = ReadOr<int>(*it, "ping_warning_ms", s.pingWarningMs);
        s.pingCriticalMs        = ReadOr<int>(*it, "ping_critical_ms", s.pingCriticalMs);
        s.packetLossWarningPct  = ReadOr<double>(*it, "packet_loss_warning_pct", s.packetLossWarningPct);
        s.packetLossCriticalPct = ReadOr<double>(*it, "packet_loss_critical_pct", s.packetLossCriticalPct);
        if (fileSchema >= 2) {
            s.showMemberCount = ReadOr<bool>(*it, "show_member_count", s.showMemberCount);
            s.showChannelName = ReadOr<bool>(*it, "show_channel_name", s.showChannelName);
            s.showServerName  = ReadOr<bool>(*it, "show_server_name", s.showServerName);
        }
    }

    if (auto it = root.find("appearance"); it != root.end() && it->is_object()) {
        s.opacityPercent    = ReadOr<int>(*it, "opacity_percent", s.opacityPercent);
        s.speakingHighlight = ReadOr<bool>(*it, "speaking_highlight", s.speakingHighlight);
        s.speakingPulse     = ReadOr<bool>(*it, "speaking_pulse", s.speakingPulse);
        s.showAvatars       = ReadOr<bool>(*it, "show_avatars", s.showAvatars);
        s.theme             = StringToTheme(ReadOr<std::string>(*it, "theme", ThemeToString(s.theme)));
        s.accentColorHex    = ReadOr<std::string>(*it, "accent_color", s.accentColorHex);

        if (fileSchema >= 2) {
            s.responsiveWidth    = ReadOr<bool>(*it, "responsive_width", s.responsiveWidth);
            s.minWidthPx         = ReadOr<int>(*it, "min_width_px", s.minWidthPx);
            s.widthPx            = ReadOr<int>(*it, "width_px", s.widthPx);
            s.maxHeightPx        = ReadOr<int>(*it, "max_height_px", s.maxHeightPx);
            s.maxVisibleMembers  = ReadOr<int>(*it, "max_visible_members", s.maxVisibleMembers);
            s.rowHeightPx        = ReadOr<int>(*it, "row_height_px", s.rowHeightPx);
            s.compactRowHeightPx = ReadOr<int>(*it, "compact_row_height_px", s.compactRowHeightPx);
            s.avatarSizePx       = ReadOr<int>(*it, "avatar_size_px", s.avatarSizePx);
            s.fontSizePt         = ReadOr<int>(*it, "font_size_pt", s.fontSizePt);
            s.compactMode        = ReadOr<bool>(*it, "compact_mode", s.compactMode);
            s.superCompactMode   = ReadOr<bool>(*it, "super_compact_mode", s.superCompactMode);
        }
    }

    if (auto it = root.find("position"); it != root.end() && it->is_object()) {
        s.monitorMode       = StringToMonitorMode(ReadOr<std::string>(*it, "monitor_mode", MonitorModeToString(s.monitorMode)));
        s.monitorDeviceName = ReadOr<std::string>(*it, "monitor_device_name", s.monitorDeviceName);
        s.anchor            = StringToAnchor(ReadOr<std::string>(*it, "anchor", AnchorToString(s.anchor)));
        s.relativeX         = ReadOr<double>(*it, "relative_x", s.relativeX);
        s.relativeY         = ReadOr<double>(*it, "relative_y", s.relativeY);
    }

    if (auto it = root.find("behavior"); it != root.end() && it->is_object()) {
        s.alwaysOnTop     = ReadOr<bool>(*it, "always_on_top", s.alwaysOnTop);
        s.clickThrough    = ReadOr<bool>(*it, "click_through", s.clickThrough);
        s.hotkeyToggleVis = HotkeyFromJson(*it, "hotkey_toggle_visibility", s.hotkeyToggleVis);
        s.hotkeyEditMode  = HotkeyFromJson(*it, "hotkey_toggle_edit_mode", s.hotkeyEditMode);
        s.hotkeyClickThru = HotkeyFromJson(*it, "hotkey_toggle_click_through", s.hotkeyClickThru);
    }

    if (auto it = root.find("game_detection"); it != root.end() && it->is_object()) {
        s.autoShowOnGame       = ReadOr<bool>(*it, "auto_show_on_game", s.autoShowOnGame);
        s.autoHideWhenNoGame   = ReadOr<bool>(*it, "auto_hide_when_no_game", s.autoHideWhenNoGame);
        s.startDebounceSeconds = ReadOr<int>(*it, "start_debounce_seconds", s.startDebounceSeconds);
        s.exitGraceSeconds     = ReadOr<int>(*it, "exit_grace_seconds", s.exitGraceSeconds);
        if (auto exeIt = it->find("executables"); exeIt != it->end() && exeIt->is_array()) {
            s.gameExecutables.clear();
            for (const auto& item : *exeIt) {
                if (item.is_string()) {
                    s.gameExecutables.push_back(item.get<std::string>());
                }
            }
        }
    }

    s.Validate();
    outSettings = std::move(s);
    outError.clear();
    return true;
}

} // namespace ts3vo
