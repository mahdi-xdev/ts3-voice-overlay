# Security Policy

## Security & Privacy Guarantees

**TS3 Voice Overlay** is designed to run safely inside the TeamSpeak 3 Client process alongside modern anti-cheat-protected games:

- **Zero network activity:** The plugin opens no sockets, makes no HTTP requests, and sends no telemetry or analytics.
- **Zero game injection or hooking:** Process detection uses standard non-invasive Win32 `CreateToolhelp32Snapshot` basename matching without administrator privileges. It never injects DLLs, hooks DirectX/OpenGL/Vulkan, reads game memory, or interacts with anti-cheat drivers.
- **Zero credential handling:** Server passwords, TeamSpeak identities, chat messages, voice audio buffers, and process command-line arguments are never read, stored, or logged.
- **ABI & memory safety:** All exported C entry points trap C++ exceptions at the ABI boundary, validate SDK pointers, and free TeamSpeak-allocated buffers immediately after copying.
- **Pinned dependencies:** Third-party dependencies (`nlohmann/json` v3.12.0 and the official TeamSpeak 3 Client Plugin SDK commit SHA) are cryptographically pinned.

## Supported Versions

| Version | TeamSpeak Plugin API | Supported |
| --- | --- | --- |
| `1.4.x` | API 26 (TS3 `3.6.0+`, x64) | Yes |
| `1.3.x` | API 26 (TS3 `3.6.0+`, x64) | Security fixes only |
| `1.2.x` | API 26 (TS3 `3.6.0+`, x64) | Security fixes only |
| `1.1.x` | API 26 (TS3 `3.6.0+`, x64) | Security fixes only |
| `1.0.x` | API 26 (TS3 `3.6.0+`, x64) | Security fixes only |

## Reporting a Vulnerability

Please **do not** open a public GitHub issue for security vulnerabilities.

Instead, use **[GitHub Private Vulnerability Reporting](https://github.com/mahdi-xdev/ts3-voice-overlay/security/advisories/new)** on this repository to report suspected security or crash issues privately. Please include:

1. TeamSpeak 3 Client version and Windows version.
2. Steps to reproduce or a minimal reproduction scenario.
3. Any relevant excerpt from `%APPDATA%\TS3VoiceOverlay\ts3_voice_overlay.log` (ensure no personal paths or sensitive details are included).
