# TS3 Voice Overlay

A tiny, native **TeamSpeak 3** voice overlay plugin for Windows (x64, API 26) — Discord-style clarity as a single C++17 DLL with **no companion app**, **no game injection**, a live red **recording indicator** (`CLIENT_IS_RECORDING`), a slate **unplugged mic/headphone indicator** (`CLIENT_INPUT_HARDWARE` / `CLIENT_OUTPUT_HARDWARE`), and an amber/orange **packet-loss & ping warning badge**.

پلاگین سبک و بومی **TeamSpeak 3** برای نمایش اعضای کانال صوتی روی صفحه بازی؛ یک فایل `DLL` مستقل بدون برنامه جانبی، بدون تزریق کد به بازی‌ها، همراه با **نقطه قرمز نشانگر ضبط صدا**، **نشانگر قطع سخت‌افزاری میکروفون/هدفون** و **نشانگر کهربایی/نارنجی هشدار پکت‌لاس و پینگ**.

---

## Screenshots

| Normal Mode | Normal Mode (In-Game) | Super-Compact (In-Game) |
| :---: | :---: | :---: |
| ![Normal mode](docs/screenshots/normal-mode.png) | ![Normal mode in-game](docs/screenshots/normal-mode-ingame.png) | ![Super-compact mode in-game](docs/screenshots/super-compact-ingame.png) |

---

## Install (3 Steps)

1. Download `ts3_voice_overlay.dll` from the **[Latest Release](https://github.com/mahdi-xdev/ts3-voice-overlay/releases/latest)**.
2. Close **TeamSpeak 3**, copy the DLL into `%APPDATA%\TS3Client\plugins`, then reopen TeamSpeak.
3. Enable **TS3 Voice Overlay** in **Tools → Options → Addons** (`Alt+P`), then open **Plugins → TS3 Voice Overlay → Open Voice Overlay Settings**.

**نصب سریع:**
۱. فایل `ts3_voice_overlay.dll` را از [آخرین ریلیز](https://github.com/mahdi-xdev/ts3-voice-overlay/releases/latest) دانلود کنید.
۲. TeamSpeak 3 را ببندید، فایل را در `%APPDATA%\TS3Client\plugins` کپی کنید و برنامه را باز کنید.
۳. از مسیر `Tools → Options → Addons` (`Alt+P`) پلاگین را فعال کنید.

---

## Hotkeys

| Action | Shortcut |
| --- | --- |
| Show / Hide Overlay | `Ctrl + Alt + Shift + O` |
| Edit Mode (Move / Resize) | `Ctrl + Alt + Shift + E` |
| Toggle Click-Through | `Ctrl + Alt + Shift + T` |

---

## Notes & Docs

- **Full-screen:** Works over **Borderless Fullscreen** and **Windowed** games (Exclusive Fullscreen is intentionally not hooked for anti-cheat safety).
- **Build & Details:** [Building](docs/BUILDING.md) · [Architecture](docs/ARCHITECTURE.md) · [Troubleshooting](docs/INSTALLATION.md) · [Security](SECURITY.md) · [MIT License](LICENSE)
