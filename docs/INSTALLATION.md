# Installation & Uninstallation

## Verify TeamSpeak 3 Architecture

Match the built DLL architecture (`x64`) to your TeamSpeak 3 Client binary:
- `ts3client_win64.exe` → requires `x64` DLL (default build).
- TeamSpeak 3 Client `3.6.0`–`3.6.2+` uses **Plugin API 26**.

## Install

1. Close TeamSpeak 3 completely.
2. Locate your TeamSpeak 3 user plugins folder:
   - `%APPDATA%\TS3Client\plugins`
   (Or, if using a portable install, `<TS3 install dir>\plugins`.)
3. If an older `ts3_voice_overlay.dll` already exists there, back it up or confirm before replacing it.
4. Copy `build\Release\ts3_voice_overlay.dll` into the plugins folder.
5. Start TeamSpeak 3.
6. Open **Tools → Options → Addons** (or press `Alt+P`).
7. Confirm **TS3 Voice Overlay** appears with API Version **26** and enable its toggle.
8. Open **Plugins → TS3 Voice Overlay → Open Voice Overlay Settings** to configure opacity, position, hotkeys, and game executable names.

## Default Global Hotkeys

- `Ctrl+Alt+Shift+O` — Toggle overlay visibility
- `Ctrl+Alt+Shift+E` — Toggle Edit Mode (drag to move, drag edges/corner to resize)
- `Ctrl+Alt+Shift+T` — Toggle click-through mode

If another application already owns a hotkey, the conflict is reported in the **Behavior** and **About / Diagnostics** tabs and logged; the plugin remains usable through the TeamSpeak **Plugins** menu.

## Uninstall

1. Close TeamSpeak 3.
2. Delete `ts3_voice_overlay.dll` from `%APPDATA%\TS3Client\plugins`.
3. (Optional) Remove saved settings and logs by deleting `%APPDATA%\TS3VoiceOverlay\`.

## Troubleshooting

- **Overlay does not appear automatically:** Check the **Game Detection** tab. By default, the plugin starts hidden until a configured executable name (e.g., `cs2.exe`) starts. Use `Ctrl+Alt+Shift+O` or **Plugins → TS3 Voice Overlay → Toggle Voice Overlay** to test immediately.
- **Overlay is invisible inside a game:** Switch the game from **Exclusive Fullscreen** to **Borderless Fullscreen** or **Windowed**. Exclusive Fullscreen bypasses normal Win32 desktop composition and is intentionally not hooked by this plugin.
- **Plugin fails to load in TeamSpeak:** Verify you copied the `x64` DLL matching `ts3client_win64.exe`, check `%APPDATA%\TS3VoiceOverlay\ts3_voice_overlay.log`, and confirm your TeamSpeak client uses Plugin API **26**.
- **Corrupted settings:** Delete or inspect `%APPDATA%\TS3VoiceOverlay\settings.json`; backups of malformed files are preserved as `settings.json.corrupt-*.bak`.
