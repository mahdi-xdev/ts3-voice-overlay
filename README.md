# TS3 Voice Overlay

> **English:** Lightweight, compact, Discord-style floating voice overlay plugin for **TeamSpeak 3** on Windows — built as a single native C++17 DLL with Direct2D, responsive auto-sizing (up to 10 members), click-through gameplay mode, and zero game injection.
>
> **فارسی:** پلاگین سبک، کم‌حجم و بومی **TeamSpeak 3** برای ویندوز با ظاهر کامپکت به سبک دیسکورد؛ پیاده‌سازی‌شده در قالب یک فایل `DLL` مستقل با `C++17` و `Direct2D`، تنظیم خودکار و ریسپانسیو ابعاد بر اساس طول نام و تعداد اعضا (تا ۱۰ نفر)، حالت Click-Through برای بازی و **بدون هیچ‌گونه تزریق کد یا تداخل با آنتی‌چیت**.

---

## Highlights / ویژگی‌های کلیدی

- **Compact & Responsive Layout** — Automatically fits width to live DirectWrite username metrics (zero speaking width jitter) and scales height dynamically from `1` up to `10` active members (`+N more` indicator for larger channels). Includes **Super-Compact mode** (no avatars, no background card — just crisp floating text with subtle shadow and a tiny speaking dot).
- **Single Native DLL (`ts3_voice_overlay.dll`)** — No companion `.exe`, no background service, no Electron/CEF/WebView, and no VC++ Redistributable required (statically linked runtime).
- **Anti-Cheat Safe by Design** — Uses a standard layered Win32 topmost window (`WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE`) and non-invasive `CreateToolhelp32Snapshot` process basename checks. Never hooks DirectX/OpenGL/Vulkan or reads game memory.
- **Accurate TeamSpeak 3 State (API 26)** — Live talk highlight, avatar cache support (`getAvatar` / `onAvatarUpdated`) with deterministic colored initials fallback, and real `CLIENT_INPUT_MUTED` / `CLIENT_OUTPUT_MUTED` / `CLIENT_OUTPUTONLY_MUTED` indicators with explicit `Unknown` fallback.
- **In-Game Ergonomics** — Click-through by default, instant **Edit Mode** to drag across monitors or adjust max width, global hotkeys with conflict detection, per-monitor DPI awareness, and a native 6-tab Win32 Settings window.

---

## Quick Start (English)

### Installation
1. Close **TeamSpeak 3** completely.
2. Copy `ts3_voice_overlay.dll` (x64) to `%APPDATA%\TS3Client\plugins`.
3. Launch TeamSpeak 3 → **Tools → Options → Addons** (`Alt+P`) → enable **TS3 Voice Overlay** (API 26).
4. Configure games, opacity, theme, and hotkeys via **Plugins → TS3 Voice Overlay → Open Voice Overlay Settings**.

### Default Global Hotkeys
| Action | Default Shortcut |
| --- | --- |
| Show / Hide Overlay | `Ctrl + Alt + Shift + O` |
| Toggle Edit Mode (Move / Resize) | `Ctrl + Alt + Shift + E` |
| Toggle Click-Through | `Ctrl + Alt + Shift + T` |

### Build from Source (Windows x64, MSVC + CMake)
```powershell
git clone --recurse-submodules https://github.com/mahdi-xdev/ts3-voice-overlay.git
cd ts3-voice-overlay
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Output DLL: `build\Release\ts3_voice_overlay.dll`

---

## راهنمای سریع (فارسی)

1. برنامه **TeamSpeak 3** (نسخه ۶۴ بیتی `3.6.0+` / API 26) را ببندید.
2. فایل `ts3_voice_overlay.dll` را در مسیر `%APPDATA%\TS3Client\plugins` کپی کنید.
3. وارد `Tools → Options → Addons` (`Alt+P`) شوید و پلاگین **TS3 Voice Overlay** را فعال کنید.
4. از منوی `Plugins → TS3 Voice Overlay → Open Voice Overlay Settings` نام فایل اجرایی بازی‌ها (مثل `cs2.exe`) را اضافه کنید یا با کلید `Ctrl+Alt+Shift+O` کادر را نمایش/مخفی کنید و با `Ctrl+Alt+Shift+E` جای آن را روی صفحه تنظیم کنید.

---

## Known Limitations / محدودیت‌ها

- **Exclusive Fullscreen:** Works reliably over **Borderless Fullscreen** and **Windowed** games. True **Exclusive Fullscreen** games may bypass Windows desktop composition; graphics API hooking is intentionally omitted to guarantee stability and anti-cheat safety.

## Documentation & Security

- [Architecture](docs/ARCHITECTURE.md) · [Building](docs/BUILDING.md) · [Installation & Troubleshooting](docs/INSTALLATION.md)
- [Security Policy](SECURITY.md) · [MIT License](LICENSE)
