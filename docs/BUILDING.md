# Building from Source

## Prerequisites

- Windows 10 or Windows 11 (x64).
- Visual Studio 2022 or Visual Studio 2022 Build Tools with **Desktop development with C++** (MSVC + Windows 10/11 SDK).
- CMake 3.20 or newer (if not on `PATH`, Visual Studio 2022 Build Tools includes CMake at `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`).
- Vendored dependencies (already included under `external/`):
  - `external/teamspeak-plugin-sdk` — official TeamSpeak 3 Client Plugin SDK (API 26).
  - `external/json/nlohmann/json.hpp` — `nlohmann/json` `v3.12.0` (MIT License).

## Build Commands (x64)

### Release Build

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Output plugin DLL:
`build\Release\ts3_voice_overlay.dll`

### Debug Build

```powershell
cmake --build build --config Debug
```

Output plugin DLL:
`build\Debug\ts3_voice_overlay.dll`

### Run Unit Tests

```powershell
ctest --test-dir build -C Release --output-on-failure
```

Unit tests cover:
- `StateModelTests` — multi-server isolation, channel resets, speaking sort stability, local-only `STATUS_TALKING_WHILE_DISABLED`, initials/color fallbacks.
- `SettingsTests` — spec defaults, executable basename normalization, JSON round-trip, validation clamping, atomic save, corrupt JSON backup recovery.
- `GameDetectionTests` — empty-list behavior, start debounce, exit grace period, manual override lifecycle.

## Runtime Dependencies

The plugin links the MSVC C/C++ runtime statically (`/MT` for Release, `/MTd` for Debug), so no separate Visual C++ Redistributable installer is required. Only standard Windows system libraries (`d2d1.dll`, `dwrite.dll`, `windowscodecs.dll`, `user32.dll`, etc.) are referenced.
