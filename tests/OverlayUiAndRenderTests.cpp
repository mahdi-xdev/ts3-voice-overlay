#include "overlay/OverlayInput.h"
#include "overlay/OverlayLayout.h"
#include "overlay/OverlayRenderer.h"
#include "overlay/OverlayWindow.h"
#include "overlay/SettingsWindow.h"

#include <Windows.h>
#include <CommCtrl.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::cerr << "FAIL at line " << __LINE__ << ": " #expr << "\n"; \
        std::exit(1); \
    } \
} while (0)

namespace {

struct UnpackedPixel {
    int r = 0;
    int g = 0;
    int b = 0;
    int a = 0;
};

UnpackedPixel ReadPixel(const std::uint32_t* pixels, int width, int height, int x, int y) {
    if (!pixels || x < 0 || y < 0 || x >= width || y >= height) {
        return {};
    }
    const std::uint32_t p = pixels[y * width + x];
    return UnpackedPixel{
        static_cast<int>((p >> 16) & 0xFFu),
        static_cast<int>((p >> 8) & 0xFFu),
        static_cast<int>(p & 0xFFu),
        static_cast<int>((p >> 24) & 0xFFu)
    };
}

bool HasVividRedPixelInRect(const std::uint32_t* pixels, int width, int height, const ts3vo::RectF& rect) {
    const int x0 = (std::max)(0, static_cast<int>(std::floor(rect.left)));
    const int y0 = (std::max)(0, static_cast<int>(std::floor(rect.top)));
    const int x1 = (std::min)(width - 1, static_cast<int>(std::ceil(rect.right)));
    const int y1 = (std::min)(height - 1, static_cast<int>(std::ceil(rect.bottom)));
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const auto px = ReadPixel(pixels, width, height, x, y);
            if (px.a >= 230 && px.r >= 210 && px.g <= 95 && px.b <= 95 && (px.r - px.g) >= 120) {
                return true;
            }
        }
    }
    return false;
}

bool HasAmberWarningPixelInRect(const std::uint32_t* pixels, int width, int height, const ts3vo::RectF& rect) {
    const int x0 = (std::max)(0, static_cast<int>(std::floor(rect.left)));
    const int y0 = (std::max)(0, static_cast<int>(std::floor(rect.top)));
    const int x1 = (std::min)(width - 1, static_cast<int>(std::ceil(rect.right)));
    const int y1 = (std::min)(height - 1, static_cast<int>(std::ceil(rect.bottom)));
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const auto px = ReadPixel(pixels, width, height, x, y);
            // #F59E0B => R~245, G~158, B~11
            if (px.a >= 220 && px.r >= 220 && px.g >= 140 && px.g <= 185 && px.b <= 45) {
                return true;
            }
        }
    }
    return false;
}

bool HasOrangeCriticalPixelInRect(const std::uint32_t* pixels, int width, int height, const ts3vo::RectF& rect) {
    const int x0 = (std::max)(0, static_cast<int>(std::floor(rect.left)));
    const int y0 = (std::max)(0, static_cast<int>(std::floor(rect.top)));
    const int x1 = (std::min)(width - 1, static_cast<int>(std::ceil(rect.right)));
    const int y1 = (std::min)(height - 1, static_cast<int>(std::ceil(rect.bottom)));
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const auto px = ReadPixel(pixels, width, height, x, y);
            // #F97316 => R~249, G~115, B~22 (distinct from both #F59E0B amber and #EF4444 red dot B~68)
            if (px.a >= 220 && px.r >= 220 && px.g >= 95 && px.g <= 132 && px.b <= 45) {
                return true;
            }
        }
    }
    return false;
}

bool HasSlateHardwarePixelInRect(const std::uint32_t* pixels, int width, int height, const ts3vo::RectF& rect) {
    const int x0 = (std::max)(0, static_cast<int>(std::floor(rect.left)));
    const int y0 = (std::max)(0, static_cast<int>(std::floor(rect.top)));
    const int x1 = (std::min)(width - 1, static_cast<int>(std::ceil(rect.right)));
    const int y1 = (std::min)(height - 1, static_cast<int>(std::ceil(rect.bottom)));
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const auto px = ReadPixel(pixels, width, height, x, y);
            // #94A3B8 cool slate body (distinct from red/orange/amber mute icons)
            if (px.a >= 180 && px.b > px.r + 12 && px.r >= 100 && px.r <= 175 && px.g >= 115 && px.g <= 190 && px.b >= 135) {
                return true;
            }
        }
    }
    return false;
}

bool HasCrossBadgePixelInBottomRight(const std::uint32_t* pixels, int width, int height, const ts3vo::RectF& rect) {
    const float midX = (rect.left + rect.right) * 0.5f;
    const float midY = (rect.top + rect.bottom) * 0.5f;
    const int x0 = (std::max)(0, static_cast<int>(std::floor(midX)));
    const int y0 = (std::max)(0, static_cast<int>(std::floor(midY)));
    const int x1 = (std::min)(width - 1, static_cast<int>(std::ceil(rect.right)));
    const int y1 = (std::min)(height - 1, static_cast<int>(std::ceil(rect.bottom)));
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const auto px = ReadPixel(pixels, width, height, x, y);
            // #E2E8F0 crisp light steel-white 'X'
            if (px.a >= 220 && px.r >= 195 && px.g >= 200 && px.b >= 210) {
                return true;
            }
        }
    }
    return false;
}

bool HasCrossBadgePixelInRect(const std::uint32_t* pixels, int width, int height, const ts3vo::RectF& rect) {
    if (rect.right <= rect.left || rect.bottom <= rect.top) {
        return false;
    }
    const int x0 = (std::max)(0, static_cast<int>(std::ceil(rect.left)));
    const int y0 = (std::max)(0, static_cast<int>(std::ceil(rect.top)));
    const int x1 = (std::min)(width - 1, static_cast<int>(std::floor(rect.right)));
    const int y1 = (std::min)(height - 1, static_cast<int>(std::floor(rect.bottom)));
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const auto px = ReadPixel(pixels, width, height, x, y);
            if (px.a >= 220 && px.r >= 195 && px.g >= 200 && px.b >= 210) {
                return true;
            }
        }
    }
    return false;
}

bool HasTalkingDisabledAmberPixelInRect(const std::uint32_t* pixels, int width, int height, const ts3vo::RectF& rect) {
    const int x0 = (std::max)(0, static_cast<int>(std::floor(rect.left)));
    const int y0 = (std::max)(0, static_cast<int>(std::floor(rect.top)));
    const int x1 = (std::min)(width - 1, static_cast<int>(std::ceil(rect.right)));
    const int y1 = (std::min)(height - 1, static_cast<int>(std::ceil(rect.bottom)));
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const auto px = ReadPixel(pixels, width, height, x, y);
            // #FBBF24 => R~251, G~191, B~36
            if (px.a >= 200 && px.r >= 210 && px.g >= 165 && px.g <= 215 && px.b <= 75) {
                return true;
            }
        }
    }
    return false;
}

// Writes a tiny valid 4x4 24-bit BMP image to exercise real WIC avatar decoding & caching.
void WriteTinyBmp(const std::filesystem::path& path) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    const unsigned char bmp[54 + 48] = {
        'B', 'M', 102, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,
        40, 0, 0, 0, 4, 0, 0, 0, 4, 0, 0, 0, 1, 0, 24, 0,
        0, 0, 0, 0, 48, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        // 4 rows x 4 pixels x 3 bytes (12 bytes/row, already 4-byte aligned)
        0x20, 0x80, 0xE0, 0x20, 0x80, 0xE0, 0x20, 0x80, 0xE0, 0x20, 0x80, 0xE0,
        0x20, 0x80, 0xE0, 0x20, 0x80, 0xE0, 0x20, 0x80, 0xE0, 0x20, 0x80, 0xE0,
        0x20, 0x80, 0xE0, 0x20, 0x80, 0xE0, 0x20, 0x80, 0xE0, 0x20, 0x80, 0xE0,
        0x20, 0x80, 0xE0, 0x20, 0x80, 0xE0, 0x20, 0x80, 0xE0, 0x20, 0x80, 0xE0
    };
    out.write(reinterpret_cast<const char*>(bmp), sizeof(bmp));
}

void TestOverlayInputAndDrag() {
    using namespace ts3vo;

    OverlaySnapshot snap;
    snap.connected = true;
    snap.inChannel = true;
    snap.members   = { MemberState{ 1, "PlayerOne", "", 1, true, false, false,
                                    TriState::False, TriState::False, TriState::False, TriState::True } };
    Settings s = Settings::Defaults();
    const OverlayLayout editLayout = ComputeOverlayLayout(snap, s, 96, true);

    // Outside edit mode -> strictly None everywhere.
    CHECK(HitTestOverlay(editLayout, 10, 10, false) == OverlayHitZone::None);

    // Inside edit mode -> buttons, resize grip, edges, body, and out-of-bounds.
    const int setX = static_cast<int>((editLayout.settingsBtnRect.left + editLayout.settingsBtnRect.right) * 0.5f);
    const int setY = static_cast<int>((editLayout.settingsBtnRect.top + editLayout.settingsBtnRect.bottom) * 0.5f);
    CHECK(HitTestOverlay(editLayout, setX, setY, true) == OverlayHitZone::SettingsButton);

    const int doneX = static_cast<int>((editLayout.editBtnRect.left + editLayout.editBtnRect.right) * 0.5f);
    const int doneY = static_cast<int>((editLayout.editBtnRect.top + editLayout.editBtnRect.bottom) * 0.5f);
    CHECK(HitTestOverlay(editLayout, doneX, doneY, true) == OverlayHitZone::EditDoneButton);

    const int gripX = static_cast<int>((editLayout.resizeGripRect.left + editLayout.resizeGripRect.right) * 0.5f);
    const int gripY = static_cast<int>((editLayout.resizeGripRect.top + editLayout.resizeGripRect.bottom) * 0.5f);
    CHECK(HitTestOverlay(editLayout, gripX, gripY, true) == OverlayHitZone::ResizeCorner);
    CHECK(HitTestOverlay(editLayout, static_cast<int>(editLayout.width) - 2, static_cast<int>(editLayout.height * 0.5f), true) == OverlayHitZone::ResizeRight);
    CHECK(HitTestOverlay(editLayout, static_cast<int>(editLayout.width * 0.5f), static_cast<int>(editLayout.height) - 2, true) == OverlayHitZone::ResizeBottom);
    CHECK(HitTestOverlay(editLayout, 20, static_cast<int>(editLayout.height * 0.5f), true) == OverlayHitZone::DragBody);
    CHECK(HitTestOverlay(editLayout, -5, -5, true) == OverlayHitZone::None);

    OverlayDragController drag;
    drag.Begin(OverlayHitZone::ResizeRight, POINT{ 100, 100 }, RECT{ 20, 30, 230, 100 }, 210, 520, 1.5f);
    int nx = 0, ny = 0, nw = 0, nh = 0;
    CHECK(drag.Update(POINT{ 160, 100 }, nx, ny, nw, nh));
    CHECK(nx == 20 && ny == 30);
    CHECK(nw == 250); // +60 screen px / 1.5 DPI scale = +40 DIP
    CHECK(drag.Update(POINT{ -900, 100 }, nx, ny, nw, nh));
    CHECK(nw == 120); // Clamped to min 120
    drag.End();
    CHECK(!drag.IsActive());
}

void TestDirect2DPixelRendering() {
    using namespace ts3vo;

    const HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = DefWindowProcW;
    wc.hInstance     = hInst;
    wc.lpszClassName = L"TS3VORenderPixelTestLayeredWnd";
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"TS3VORenderPixelTestLayeredWnd",
        L"",
        WS_POPUP,
        40, 40, 200, 80,
        nullptr, nullptr, hInst, nullptr);
    CHECK(hwnd != nullptr);

    const auto tempDir = std::filesystem::temp_directory_path() / L"ts3vo_render_pixel_test";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir, ec);
    const auto validBmpPath  = tempDir / L"valid_avatar.bmp";
    const auto brokenBmpPath = tempDir / L"corrupt_avatar.png";
    WriteTinyBmp(validBmpPath);
    {
        std::ofstream bad(brokenBmpPath, std::ios::binary | std::ios::trunc);
        bad << "not_an_image_header";
    }

    OverlayRenderer renderer;
    CHECK(renderer.Initialize());

    const auto measureFn = [&renderer](std::wstring_view text, float fontPx, bool semiBold) {
        return renderer.MeasureTextWidth(text, fontPx, semiBold);
    };

    OverlaySnapshot snap;
    snap.connected   = true;
    snap.inChannel   = true;
    snap.serverName  = "TestServer";
    snap.channelName = "Squad";
    snap.members = {
        MemberState{ 1, "کاربر_تست", validBmpPath.u8string(), 1, true, true, false,
                     TriState::False, TriState::False, TriState::False, TriState::True },
        MemberState{ 2, "DeafMutedRec", brokenBmpPath.u8string(), 2, false, false, false,
                     TriState::True, TriState::True, TriState::False, TriState::False }
    };

    // 1. Normal mode: card background is translucent dark (alpha > 180) and row 0 has vivid #EF4444 recording dot,
    // while row 1 (isRecording == False) has NO red dot in the rightmost recording slot!
    Settings normalCfg = Settings::Defaults();
    OverlayLayout normalLayout = ComputeOverlayLayout(snap, normalCfg, 96, false, false, measureFn);
    CHECK(renderer.Render(hwnd, snap, normalLayout, normalCfg, 40, 40, false, 0.5f, 0));

    int surfW = 0, surfH = 0;
    const std::uint32_t* pixels = renderer.GetSurfacePixels(surfW, surfH);
    CHECK(pixels != nullptr);
    CHECK(surfW == static_cast<int>(std::lround(normalLayout.width)));
    CHECK(surfH == static_cast<int>(std::lround(normalLayout.height)));

    const auto cardBgPx = ReadPixel(pixels, surfW, surfH, surfW / 2, 3);
    CHECK(cardBgPx.a >= 180); // Card background present in Normal mode

    CHECK(normalLayout.rows[0].isRecording);
    CHECK(HasVividRedPixelInRect(pixels, surfW, surfH, normalLayout.rows[0].recordingDotRect));

    // Row 1 is NOT recording (only deafened + mic muted). Verify its rightmost 7px edge (where recording dot would sit)
    // does NOT match row 0's recording dot X when unmuted!
    snap.members[1].inputMuted  = TriState::False;
    snap.members[1].outputMuted = TriState::False;
    normalLayout = ComputeOverlayLayout(snap, normalCfg, 96, false, false, measureFn);
    CHECK(renderer.Render(hwnd, snap, normalLayout, normalCfg, 40, 40, false, 0.5f, 0));
    pixels = renderer.GetSurfacePixels(surfW, surfH);
    const RectF row1RightSlot{
        normalLayout.rows[0].recordingDotRect.left,
        normalLayout.rows[1].rowRect.top,
        normalLayout.rows[0].recordingDotRect.right,
        normalLayout.rows[1].rowRect.bottom
    };
    CHECK(!HasVividRedPixelInRect(pixels, surfW, surfH, row1RightSlot));

    // 2. Super-Compact mode (outside Edit Mode): background card is omitted (top-right empty pixel alpha == 0!)
    // while recording red dot is STILL rendered crisply with dark halo!
    Settings superCfg = Settings::Defaults();
    superCfg.superCompactMode = true;
    const OverlayLayout superLayout = ComputeOverlayLayout(snap, superCfg, 96, false, false, measureFn);
    CHECK(renderer.Render(hwnd, snap, superLayout, superCfg, 40, 40, false, 0.5f, 0));
    pixels = renderer.GetSurfacePixels(surfW, surfH);
    const auto cornerPx = ReadPixel(pixels, surfW, surfH, 1, 1);
    CHECK(cornerPx.a == 0); // 100% transparent background in Super-Compact gameplay mode!
    CHECK(HasVividRedPixelInRect(pixels, surfW, surfH, superLayout.rows[0].recordingDotRect));

    // 3. Super-Compact mode IN Edit Mode: faint drag card backdrop appears (alpha > 80) + Edit header bar.
    const OverlayLayout superEditLayout = ComputeOverlayLayout(snap, superCfg, 96, true, false, measureFn);
    CHECK(renderer.Render(hwnd, snap, superEditLayout, superCfg, 40, 40, true, 0.0f, 0));
    pixels = renderer.GetSurfacePixels(surfW, surfH);
    const auto editBackdropPx = ReadPixel(pixels, surfW, surfH, surfW / 2, 4);
    CHECK(editBackdropPx.a >= 80);
    CHECK(HasVividRedPixelInRect(pixels, surfW, surfH, superEditLayout.rows[0].recordingDotRect));

    // 4. Device-loss recovery simulation: ReleaseDeviceResources() followed by Render() recreates everything cleanly.
    renderer.ReleaseDeviceResources();
    CHECK(renderer.Render(hwnd, snap, normalLayout, normalCfg, 40, 40, false, 0.0f, 0));
    pixels = renderer.GetSurfacePixels(surfW, surfH);
    CHECK(HasVividRedPixelInRect(pixels, surfW, surfH, normalLayout.rows[0].recordingDotRect));

    // 5. Connection health badge rendering (amber Warning & orange Critical signal bars):
    // Must NEVER render vivid red recording-dot pixels inside the network alert strip,
    // and Super-Compact mode keeps transparent background corner (alpha == 0).
    snap.connectionHealth = EvaluateConnectionHealth(
        true, 45, true, 3.6, ConnectionHealthThresholds{ 120, 200, 2.0, 5.0 });
    const OverlayLayout warnAlertLayout = ComputeOverlayLayout(snap, normalCfg, 96, false, false, measureFn);
    CHECK(warnAlertLayout.showConnectionAlert);
    CHECK(renderer.Render(hwnd, snap, warnAlertLayout, normalCfg, 40, 40, false, 0.0f, 0));
    pixels = renderer.GetSurfacePixels(surfW, surfH);
    CHECK(HasAmberWarningPixelInRect(pixels, surfW, surfH, warnAlertLayout.connectionAlertIconRect));
    CHECK(!HasOrangeCriticalPixelInRect(pixels, surfW, surfH, warnAlertLayout.connectionAlertIconRect));
    CHECK(!HasVividRedPixelInRect(pixels, surfW, surfH, warnAlertLayout.connectionAlertRect));
    CHECK(HasVividRedPixelInRect(pixels, surfW, surfH, warnAlertLayout.rows[0].recordingDotRect));

    snap.connectionHealth = EvaluateConnectionHealth(
        true, 240, true, 8.4, ConnectionHealthThresholds{ 120, 200, 2.0, 5.0 });
    const OverlayLayout superCritLayout = ComputeOverlayLayout(snap, superCfg, 96, false, false, measureFn);
    CHECK(superCritLayout.showConnectionAlert);
    CHECK(renderer.Render(hwnd, snap, superCritLayout, superCfg, 40, 40, false, 0.0f, 0));
    pixels = renderer.GetSurfacePixels(surfW, surfH);
    CHECK(ReadPixel(pixels, surfW, surfH, 1, 1).a == 0);
    CHECK(HasOrangeCriticalPixelInRect(pixels, surfW, surfH, superCritLayout.connectionAlertIconRect));
    CHECK(!HasAmberWarningPixelInRect(pixels, surfW, surfH, superCritLayout.connectionAlertIconRect));
    CHECK(!HasVividRedPixelInRect(pixels, surfW, surfH, superCritLayout.connectionAlertRect));
    CHECK(HasVividRedPixelInRect(pixels, surfW, surfH, superCritLayout.rows[0].recordingDotRect));

    // Large 18pt font + Super-Compact + Critical alert renders cleanly without failure.
    Settings bigSuperCfg = superCfg;
    bigSuperCfg.fontSizePt = 18;
    const OverlayLayout bigSuperCritLayout = ComputeOverlayLayout(snap, bigSuperCfg, 144, false, false, measureFn);
    CHECK(renderer.Render(hwnd, snap, bigSuperCritLayout, bigSuperCfg, 40, 40, false, 0.0f, 0));

    // 6. Hardware-disabled icons (CLIENT_INPUT_HARDWARE == 0, CLIENT_OUTPUT_HARDWARE == 0):
    // Slate-gray (#94A3B8) body + crisp #E2E8F0 corner 'X' badge, with ZERO red/orange soft-mute confusion,
    // sitting cleanly alongside the red recording dot in both Normal and Super-Compact modes.
    OverlaySnapshot hwSnap;
    hwSnap.connected = true;
    hwSnap.inChannel = true;
    hwSnap.members   = {
        MemberState{ 50, "UnpluggedUser", "", 1, true, false, false,
                     TriState::True, TriState::True, TriState::False, TriState::True,
                     TriState::False, TriState::False }
    };
    const OverlayLayout hwNormLay = ComputeOverlayLayout(hwSnap, normalCfg, 96, false, false, measureFn);
    CHECK(hwNormLay.rows[0].iconCount == 2);
    CHECK(hwNormLay.rows[0].isRecording);
    CHECK(renderer.Render(hwnd, hwSnap, hwNormLay, normalCfg, 40, 40, false, 0.0f, 0));
    pixels = renderer.GetSurfacePixels(surfW, surfH);
    CHECK(HasSlateHardwarePixelInRect(pixels, surfW, surfH, hwNormLay.rows[0].statusIconRect));
    CHECK(HasCrossBadgePixelInBottomRight(pixels, surfW, surfH, hwNormLay.rows[0].statusIconRect));
    CHECK(!HasVividRedPixelInRect(pixels, surfW, surfH, hwNormLay.rows[0].statusIconRect));
    CHECK(!HasOrangeCriticalPixelInRect(pixels, surfW, surfH, hwNormLay.rows[0].statusIconRect));
    CHECK(HasSlateHardwarePixelInRect(pixels, surfW, surfH, hwNormLay.rows[0].secondaryIconRect));
    CHECK(HasCrossBadgePixelInBottomRight(pixels, surfW, surfH, hwNormLay.rows[0].secondaryIconRect));
    CHECK(!HasVividRedPixelInRect(pixels, surfW, surfH, hwNormLay.rows[0].secondaryIconRect));
    CHECK(HasVividRedPixelInRect(pixels, surfW, surfH, hwNormLay.rows[0].recordingDotRect));

    const OverlayLayout hwSuperLay = ComputeOverlayLayout(hwSnap, superCfg, 96, false, false, measureFn);
    CHECK(renderer.Render(hwnd, hwSnap, hwSuperLay, superCfg, 40, 40, false, 0.0f, 0));
    pixels = renderer.GetSurfacePixels(surfW, surfH);
    CHECK(ReadPixel(pixels, surfW, surfH, 1, 1).a == 0);
    CHECK(HasSlateHardwarePixelInRect(pixels, surfW, surfH, hwSuperLay.rows[0].statusIconRect));
    CHECK(HasCrossBadgePixelInBottomRight(pixels, surfW, surfH, hwSuperLay.rows[0].statusIconRect));
    CHECK(HasSlateHardwarePixelInRect(pixels, surfW, surfH, hwSuperLay.rows[0].secondaryIconRect));
    CHECK(HasCrossBadgePixelInBottomRight(pixels, surfW, surfH, hwSuperLay.rows[0].secondaryIconRect));
    CHECK(HasVividRedPixelInRect(pixels, surfW, surfH, hwSuperLay.rows[0].recordingDotRect));

    // Verify strict box containment in 11px Super-Compact icons: zero 'X' badge bleed into inter-icon gap!
    const RectF interIconGap{
        hwSuperLay.rows[0].secondaryIconRect.right + 0.6f,
        hwSuperLay.rows[0].rowRect.top,
        hwSuperLay.rows[0].statusIconRect.left - 0.6f,
        hwSuperLay.rows[0].rowRect.bottom
    };
    CHECK(!HasCrossBadgePixelInRect(pixels, surfW, surfH, interIconGap));

    // 7. Local PTT attempt while mic hardware is unplugged (talkingWhileDisabled == true):
    // MicHardwareOff (secondaryIconRect) lights in amber (#FBBF24) WITH the hardware 'X' badge,
    // while OutputHardwareOff (statusIconRect) stays cool slate (#94A3B8)!
    hwSnap.members[0].talkingWhileDisabled = true;
    CHECK(renderer.Render(hwnd, hwSnap, hwNormLay, normalCfg, 40, 40, false, 0.0f, 0));
    pixels = renderer.GetSurfacePixels(surfW, surfH);
    CHECK(HasTalkingDisabledAmberPixelInRect(pixels, surfW, surfH, hwNormLay.rows[0].secondaryIconRect));
    CHECK(HasCrossBadgePixelInBottomRight(pixels, surfW, surfH, hwNormLay.rows[0].secondaryIconRect));
    CHECK(HasSlateHardwarePixelInRect(pixels, surfW, surfH, hwNormLay.rows[0].statusIconRect));
    CHECK(HasCrossBadgePixelInBottomRight(pixels, surfW, surfH, hwNormLay.rows[0].statusIconRect));

    // 8. Unknown icon in Super-Compact mode renders cleanly with dark backdrop shadow and transparent corner.
    OverlaySnapshot unkSnap;
    unkSnap.connected = true;
    unkSnap.inChannel = true;
    unkSnap.members   = { MemberState{ 60, "UnknownPeer" } };
    const OverlayLayout unkSuperLay = ComputeOverlayLayout(unkSnap, superCfg, 96, false, false, measureFn);
    CHECK(unkSuperLay.rows[0].iconCount == 1);
    CHECK(renderer.Render(hwnd, unkSnap, unkSuperLay, superCfg, 40, 40, false, 0.0f, 0));
    pixels = renderer.GetSurfacePixels(surfW, surfH);
    CHECK(ReadPixel(pixels, surfW, surfH, 1, 1).a == 0);
    const int ucx = static_cast<int>((unkSuperLay.rows[0].statusIconRect.left + unkSuperLay.rows[0].statusIconRect.right) * 0.5f);
    const int ucy = static_cast<int>((unkSuperLay.rows[0].statusIconRect.top + unkSuperLay.rows[0].statusIconRect.bottom) * 0.5f);
    CHECK(ReadPixel(pixels, surfW, surfH, ucx, ucy).a >= 140);

    renderer.Shutdown();
    DestroyWindow(hwnd);
    UnregisterClassW(L"TS3VORenderPixelTestLayeredWnd", hInst);
    std::filesystem::remove_all(tempDir, ec);
}

void TestSettingsWindowAllTabsNoClippingOrOverlap() {
    using namespace ts3vo;

    const HINSTANCE hInst = GetModuleHandleW(nullptr);
    Settings s = Settings::Defaults();
    s.hotkeyToggleVis = { 0, 0 };
    s.hotkeyEditMode  = { 0, 0 };
    s.hotkeyClickThru = { 0, 0 };

    HotkeyStatus hkStatus;
    hkStatus.summary = "All configured hotkeys registered.";

    Settings applied{};
    int applyCount = 0;
    SettingsWindow::Callbacks cb;
    cb.onApplySettings = [&](const Settings& next) {
        applied = next;
        ++applyCount;
    };
    cb.onQueryDiagnostics = []() {
        DiagnosticsInfo d;
        d.pluginVersion    = "1.4.0";
        d.clientLibVersion = "3.6.2";
        d.connectionHealth = "Warning (Loss 3.2%, Ping 145 ms)";
        d.hotkeyStatus     = "OK";
        d.settingsPath     = "C:\\test\\settings.json";
        d.logPath          = "C:\\test\\ts3_voice_overlay.log";
        return d;
    };

    SettingsWindow settingsWnd;
    CHECK(settingsWnd.ShowOrFocus(hInst, s, hkStatus, cb));
    HWND hwnd = settingsWnd.GetHwnd();
    CHECK(hwnd != nullptr);

    RECT clientRc{};
    CHECK(GetClientRect(hwnd, &clientRc) != FALSE);
    CHECK(clientRc.right >= 560);
    CHECK(clientRc.bottom >= 530);

    HWND tabHwnd = GetDlgItem(hwnd, 100); // IDC_TAB
    CHECK(tabHwnd != nullptr);
    CHECK(TabCtrl_GetItemCount(tabHwnd) == 6);

    // Check every single tab (0..5):
    // 1) Every visible child control must lie completely inside clientRc (zero bottom/right window clipping!).
    // 2) No two visible non-tab sibling controls on the same tab may overlap each other!
    // 3) Every visible STATIC label's text measured via DrawTextW(DT_CALCRECT | DT_WORDBREAK) must fit inside its HWND!
    for (int tab = 0; tab < 6; ++tab) {
        TabCtrl_SetCurSel(tabHwnd, tab);
        NMHDR nm{};
        nm.hwndFrom = tabHwnd;
        nm.idFrom   = 100;
        nm.code     = TCN_SELCHANGE;
        SendMessageW(hwnd, WM_NOTIFY, 100, reinterpret_cast<LPARAM>(&nm));

        struct ChildInfo {
            HWND         ctrl;
            int          id;
            std::wstring cls;
            std::wstring text;
            RECT         rcClient;
        };
        std::vector<ChildInfo> visibleChildren;

        for (HWND child = GetWindow(hwnd, GW_CHILD); child != nullptr; child = GetWindow(child, GW_HWNDNEXT)) {
            if (!IsWindowVisible(child)) {
                continue;
            }
            wchar_t clsBuf[64]{};
            GetClassNameW(child, clsBuf, 64);

            const int textLen = GetWindowTextLengthW(child);
            std::wstring txt(static_cast<std::size_t>((std::max)(0, textLen)) + 1, L'\0');
            if (textLen > 0) {
                GetWindowTextW(child, txt.data(), textLen + 1);
                txt.resize(static_cast<std::size_t>(textLen));
            } else {
                txt.clear();
            }

            RECT screenRc{};
            GetWindowRect(child, &screenRc);
            POINT tl{ screenRc.left, screenRc.top };
            POINT br{ screenRc.right, screenRc.bottom };
            ScreenToClient(hwnd, &tl);
            ScreenToClient(hwnd, &br);
            RECT rc{ tl.x, tl.y, br.x, br.y };

            // 1) Must fit strictly inside SettingsWindow client area!
            CHECK(rc.left >= 0);
            CHECK(rc.top >= 0);
            CHECK(rc.right <= clientRc.right);
            CHECK(rc.bottom <= clientRc.bottom);

            visibleChildren.push_back(ChildInfo{ child, GetDlgCtrlID(child), clsBuf, txt, rc });
        }

        // Verify Game Detection hint specifically is visible on Tab 4 (when gameExecutables is empty) and hidden elsewhere.
        bool sawGameHint = false;
        for (std::size_t i = 0; i < visibleChildren.size(); ++i) {
            const auto& a = visibleChildren[i];
            if (a.text.find(L"No games configured yet.") != std::wstring::npos) {
                sawGameHint = true;
            }

            // 2) Pairwise non-overlap among non-container controls.
            if (a.id != 100) {
                for (std::size_t j = i + 1; j < visibleChildren.size(); ++j) {
                    const auto& b = visibleChildren[j];
                    if (b.id == 100) continue;
                    RECT inter{};
                    if (IntersectRect(&inter, &a.rcClient, &b.rcClient)) {
                        std::wcerr << L"OVERLAP on tab " << tab << L" between [" << a.cls << L":" << a.text
                                   << L"] and [" << b.cls << L":" << b.text << L"]\n";
                        CHECK(false);
                    }
                }
            }

            // 3) Measure every STATIC label's rendered text bounds with its actual HFONT.
            if (_wcsicmp(a.cls.c_str(), L"STATIC") == 0 && !a.text.empty()) {
                HDC hdc = GetDC(a.ctrl);
                HFONT font = reinterpret_cast<HFONT>(SendMessageW(a.ctrl, WM_GETFONT, 0, 0));
                HGDIOBJ oldFont = font ? SelectObject(hdc, font) : nullptr;

                const int ctrlW = a.rcClient.right - a.rcClient.left;
                const int ctrlH = a.rcClient.bottom - a.rcClient.top;
                RECT calc{ 0, 0, ctrlW, 0 };
                DrawTextW(hdc, a.text.c_str(), -1, &calc, DT_CALCRECT | DT_WORDBREAK);

                if (oldFont) SelectObject(hdc, oldFont);
                ReleaseDC(a.ctrl, hdc);

                const int neededW = calc.right - calc.left;
                const int neededH = calc.bottom - calc.top;
                if (neededW > ctrlW + 2 || neededH > ctrlH + 2) {
                    std::wcerr << L"CLIPPED STATIC on tab " << tab << L": \"" << a.text
                               << L"\" needed=" << neededW << L"x" << neededH
                               << L" have=" << ctrlW << L"x" << ctrlH << L"\n";
                    CHECK(false);
                }
            }
        }
        CHECK(sawGameHint == (tab == 4));
    }

    // Verify Diagnostics tab includes live Connection Health summary.
    HWND diagEdit = GetDlgItem(hwnd, 700);
    CHECK(diagEdit != nullptr);
    const int diagLen = GetWindowTextLengthW(diagEdit);
    std::wstring diagText(static_cast<std::size_t>((std::max)(0, diagLen)) + 1, L'\0');
    GetWindowTextW(diagEdit, diagText.data(), diagLen + 1);
    CHECK(diagText.find(L"Connection Health: Warning (Loss 3.2%, Ping 145 ms)") != std::wstring::npos);

    // Verify comma-decimal + '%' parsing AND reversible Critical threshold scaling on Apply!
    HWND edtLoss  = GetDlgItem(hwnd, 208); // IDC_EDT_LOSS_WARN
    HWND edtPing  = GetDlgItem(hwnd, 209); // IDC_EDT_PING_WARN
    HWND btnApply = GetDlgItem(hwnd, 101); // IDC_BTN_APPLY
    CHECK(edtLoss != nullptr && edtPing != nullptr && btnApply != nullptr);

    SetWindowTextW(edtLoss, L" 10,0% ");
    SetWindowTextW(edtPing, L"300");
    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(101, BN_CLICKED), reinterpret_cast<LPARAM>(btnApply));
    CHECK(applyCount == 1);
    CHECK(std::abs(applied.packetLossWarningPct - 10.0) < 1e-4);
    CHECK(std::abs(applied.packetLossCriticalPct - 25.0) < 1e-4);
    CHECK(applied.pingWarningMs == 300);
    CHECK(applied.pingCriticalMs == 500);

    // Lower back to defaults ("2.0" and "120") -> Critical thresholds MUST scale back down to 5.0% and 200ms!
    SetWindowTextW(edtLoss, L"2.0");
    SetWindowTextW(edtPing, L"120");
    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(101, BN_CLICKED), reinterpret_cast<LPARAM>(btnApply));
    CHECK(applyCount == 2);
    CHECK(std::abs(applied.packetLossWarningPct - 2.0) < 1e-4);
    CHECK(std::abs(applied.packetLossCriticalPct - 5.0) < 1e-4);
    CHECK(applied.pingWarningMs == 120);
    CHECK(applied.pingCriticalMs == 200);

    settingsWnd.Destroy();
    CHECK(!settingsWnd.IsOpen());
}

void TestOverlayWindowStylesAndLifecycle() {
    using namespace ts3vo;

    const HINSTANCE hInst = GetModuleHandleW(nullptr);
    OverlayWindow win;
    CHECK(win.Create(hInst, OverlayWindow::Callbacks{}));
    CHECK(win.GetHwnd() != nullptr);

    Settings s = Settings::Defaults();
    s.hotkeyToggleVis = { 0, 0 };
    s.hotkeyEditMode  = { 0, 0 };
    s.hotkeyClickThru = { 0, 0 };

    win.ApplyWindowStyles(s, false);
    const LONG_PTR gameplayStyle = GetWindowLongPtrW(win.GetHwnd(), GWL_EXSTYLE);
    CHECK((gameplayStyle & WS_EX_TRANSPARENT) != 0);
    CHECK((gameplayStyle & WS_EX_TOPMOST) != 0);
    CHECK((gameplayStyle & WS_EX_NOACTIVATE) != 0);

    win.ApplyWindowStyles(s, true);
    const LONG_PTR editStyle = GetWindowLongPtrW(win.GetHwnd(), GWL_EXSTYLE);
    CHECK((editStyle & WS_EX_TRANSPARENT) == 0);

    win.ApplyWindowStyles(s, false);
    const LONG_PTR restoredStyle = GetWindowLongPtrW(win.GetHwnd(), GWL_EXSTYLE);
    CHECK((restoredStyle & WS_EX_TRANSPARENT) != 0);

    OverlaySnapshot snap;
    snap.connected = true;
    snap.inChannel = true;
    snap.members   = { MemberState{ 1, "OverlayWinUser", "", 1, true, false, false,
                                    TriState::False, TriState::False, TriState::False, TriState::True } };
    win.RenderNow(snap, s, false, nullptr, 0.0f);
    win.SetVisible(true);
    CHECK(win.IsVisible());
    win.SetVisible(false);
    CHECK(!win.IsVisible());

    win.Destroy();
    CHECK(win.GetHwnd() == nullptr);
}

} // namespace

int main() {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comOk = SUCCEEDED(hr);

    TestOverlayInputAndDrag();
    TestDirect2DPixelRendering();
    TestSettingsWindowAllTabsNoClippingOrOverlap();
    TestOverlayWindowStylesAndLifecycle();

    if (comOk) {
        CoUninitialize();
    }
    std::cout << "OverlayUiAndRenderTests passed.\n";
    return 0;
}
