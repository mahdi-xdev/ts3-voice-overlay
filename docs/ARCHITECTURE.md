# Architecture

TS3 Voice Overlay runs completely inside the TeamSpeak 3 Client host process as a single native C++17 DLL (`ts3_voice_overlay.dll`).

## Threading & Ownership Model

```text
TeamSpeak 3 Host Process
├── TeamSpeak Callback Thread(s)
│   ├── PluginExports.cpp (C ABI boundary, try/catch around every export)
│   ├── TeamSpeakApiAdapter (RAII memory copy + TS3 error handling)
│   ├── ConnectionEvents / ClientEvents / TalkEvents / AvatarProvider
│   └── Writes copied UTF-8 data into StateStore -> PostMessageW(overlayHwnd, kMsgStateChanged)
│
└── Dedicated Overlay UI Thread (OverlayThread)
    ├── Owns COM apartment (STA)
    ├── Owns OverlayWindow HWND (WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)
    ├── Owns SettingsWindow HWND (native Win32 tabbed UI)
    ├── Owns OverlayRenderer (Direct2D DCRenderTarget + DirectWrite + WIC + 32-bit BGRA DIB)
    ├── Owns global RegisterHotKey registrations
    └── Runs 1s lightweight ProcessMonitor timer and on-demand 20fps speaking pulse timer
```

### Thread-Safety Rules

- TeamSpeak SDK functions are only called inside TeamSpeak plugin lifecycle/event callbacks; the UI thread reads copied immutable `OverlaySnapshot` structs.
- `ClientLib` version is queried once during `ts3plugin_init()` and cached as a string for diagnostics.
- No locks are held while rendering or while calling TeamSpeak functions.
- Avatar decoding (`IWICImagingFactory`) runs exclusively on the UI thread, cached by path + modification timestamp.
- All windows, timers, hotkeys, and Direct2D resources are destroyed on the UI thread and joined before `ts3plugin_shutdown()` returns.

## Data & State Policy

- **Channel scoping:** `ConnectionStateManager` stores state keyed by `serverConnectionHandlerID`.
- **Active handler policy:** (1) pinned handler if connected, (2) TeamSpeak's current active tab if connected, (3) lowest connected `serverConnectionHandlerID`.
- **Whispers:** `ts3plugin_onTalkStatusChangeEvent` ignores events with `isReceivedWhisper != 0`.
- **Local-only flag:** `STATUS_TALKING_WHILE_DISABLED` is only honored when `clientID == localClientId`.
- **Mute accuracy:** `CLIENT_INPUT_MUTED`, `CLIENT_OUTPUT_MUTED`, and `CLIENT_OUTPUTONLY_MUTED` are represented as `TriState { Unknown, False, True }`. `CLIENT_IS_MUTED` (local ignore) is never used.

## Game Detection Policy

- Stores normalized executable basenames (case-insensitive, e.g., `cs2.exe`).
- Default start debounce: `1 s`. Default exit grace period: `5 s`.
- Manual toggle applies `ForceShow` or `ForceHide` until the next debounced game start/exit transition resets the override back to `None`.
- If no executables are configured, the overlay stays hidden under the default `HiddenUntilGame` policy and remains accessible via the TeamSpeak Plugins menu and global hotkeys.

## Persistence & Logging

- Settings: `%APPDATA%\TS3VoiceOverlay\settings.json` (written atomically via `.tmp` + `FlushFileBuffers` + `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`).
- Malformed JSON files are renamed to `settings.json.corrupt-YYYYMMDD-HHMMSS.bak` and defaults are restored safely.
- Logs: `%APPDATA%\TS3VoiceOverlay\ts3_voice_overlay.log` with bounded size rotation (512 KB × 3 backups).
