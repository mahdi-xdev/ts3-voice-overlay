#pragma once

namespace ts3vo::strings {

// Plugin metadata
inline constexpr const char* kPluginName        = "TS3 Voice Overlay";
inline constexpr const char* kPluginAuthor      = "TS3 Voice Overlay Contributors";
inline constexpr const char* kPluginDescription =
    "Native floating voice-channel status overlay for TeamSpeak 3. "
    "No companion app, no game injection.";

// TeamSpeak menu items
inline constexpr const char* kMenuToggleOverlay   = "Toggle Voice Overlay";
inline constexpr const char* kMenuToggleEditMode  = "Toggle Edit Mode";
inline constexpr const char* kMenuOpenSettings    = "Open Voice Overlay Settings";

// Overlay UI
inline constexpr const wchar_t* kOverlayHeaderTitle     = L"VOICE OVERLAY";
inline constexpr const wchar_t* kOverlayEditBadge       = L"EDIT";
inline constexpr const wchar_t* kOverlayNoServer        = L"Disconnected";
inline constexpr const wchar_t* kOverlayNoChannel       = L"No channel";
inline constexpr const wchar_t* kOverlayEmptyChannel    = L"Empty channel";
inline constexpr const wchar_t* kOverlayStatusSpeaking  = L"Speaking";
inline constexpr const wchar_t* kOverlayStatusMutedTalk = L"Mic muted";
inline constexpr const wchar_t* kOverlayStatusConnected = L"Connected";
inline constexpr const wchar_t* kOverlayStatusMicMuted  = L"Mic muted";
inline constexpr const wchar_t* kOverlayStatusOutMuted  = L"Output muted";
inline constexpr const wchar_t* kOverlayStatusOutOnly   = L"Output-only muted";
inline constexpr const wchar_t* kOverlayStatusUnknown   = L"Status unknown";
inline constexpr const wchar_t* kOverlayMemberSingular  = L"1 Member";
inline constexpr const wchar_t* kOverlayMemberPluralFmt = L"%zu Members";
inline constexpr const wchar_t* kOverlayOverflowFmt     = L"+%zu more";
inline constexpr const wchar_t* kOverlayEditHint        = L"Drag to move · Drag right edge for max width";

// Settings window
inline constexpr const wchar_t* kSettingsWindowTitle    = L"TS3 Voice Overlay — Settings";
inline constexpr const wchar_t* kTabGeneral             = L"General";
inline constexpr const wchar_t* kTabAppearance          = L"Appearance";
inline constexpr const wchar_t* kTabPosition            = L"Position";
inline constexpr const wchar_t* kTabBehavior            = L"Behavior";
inline constexpr const wchar_t* kTabGameDetection       = L"Game Detection";
inline constexpr const wchar_t* kTabAbout               = L"About / Diagnostics";

inline constexpr const wchar_t* kBtnApply               = L"Apply";
inline constexpr const wchar_t* kBtnClose               = L"Close";
inline constexpr const wchar_t* kBtnRestoreDefaults     = L"Restore Defaults";
inline constexpr const wchar_t* kBtnResetPosition       = L"Reset Position";
inline constexpr const wchar_t* kBtnToggleEditMode      = L"Toggle Edit Mode";
inline constexpr const wchar_t* kBtnToggleVisibility    = L"Show / Hide Overlay";
inline constexpr const wchar_t* kBtnAddProcess          = L"Add Executable";
inline constexpr const wchar_t* kBtnRemoveSelected      = L"Remove Selected";
inline constexpr const wchar_t* kBtnRefreshProcesses    = L"Refresh Processes";
inline constexpr const wchar_t* kBtnAddRunningProcess   = L"Add Running Process";
inline constexpr const wchar_t* kBtnCopyDiagnostics     = L"Copy Diagnostic Summary";
inline constexpr const wchar_t* kBtnOpenLogFolder       = L"Open Data Folder";

inline constexpr const wchar_t* kGameNotConfiguredHint =
    L"No games configured yet. Add an executable (e.g. cs2.exe) or pick a running process above.\r\n"
    L"Tip: Use the TeamSpeak Plugins menu or global hotkey to show/hide the overlay manually.";

inline constexpr const wchar_t* kFullscreenNote =
    L"Note: Works over Windowed and Borderless Fullscreen games. True Exclusive Fullscreen games "
    L"are not guaranteed to display a topmost Win32 window without hooks (intentionally unsupported).";

inline constexpr const wchar_t* kRestoreDefaultsConfirm =
    L"Restore all TS3 Voice Overlay settings to their defaults?";

} // namespace ts3vo::strings
