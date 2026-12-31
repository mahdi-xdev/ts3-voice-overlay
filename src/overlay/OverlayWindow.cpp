#include "overlay/OverlayWindow.h"

#include "common/Logger.h"
#include "common/Win32Helpers.h"

#include <Windowsx.h>

#include <algorithm>
#include <cmath>

namespace ts3vo {
namespace {

constexpr const wchar_t* kOverlayWindowClass = L"TS3VoiceOverlayWindowClass";

} // namespace

OverlayWindow::~OverlayWindow() {
    Destroy();
}

bool OverlayWindow::Create(HINSTANCE instance, Callbacks callbacks) {
    if (hwnd_) {
        return true;
    }
    instance_  = instance;
    callbacks_ = std::move(callbacks);

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WindowProcSetup;
    wc.hInstance     = instance_;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kOverlayWindowClass;

    if (!RegisterClassExW(&wc)) {
        const DWORD err = GetLastError();
        if (err != ERROR_CLASS_ALREADY_EXISTS) {
            Logger::Instance().Error("OverlayWindow",
                "RegisterClassExW failed (err=" + std::to_string(err) + ")");
            return false;
        }
    } else {
        classRegistered_ = true;
    }

    const DWORD exStyle = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TRANSPARENT;
    hwnd_ = CreateWindowExW(
        exStyle,
        kOverlayWindowClass,
        L"TS3 Voice Overlay",
        WS_POPUP,
        24, 24, 140, 38,
        nullptr, nullptr, instance_, this);
    if (!hwnd_) {
        Logger::Instance().Error("OverlayWindow",
            "CreateWindowExW failed (err=" + std::to_string(GetLastError()) + ")");
        return false;
    }

    currentDpi_ = win32::GetDpiForWindowSafe(hwnd_);
    if (!renderer_.Initialize()) {
        Logger::Instance().Error("OverlayWindow", "OverlayRenderer initialization failed");
        Destroy();
        return false;
    }
    return true;
}

void OverlayWindow::Destroy() {
    CancelActiveDrag();
    UnregisterAllHotkeys();
    renderer_.Shutdown();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (classRegistered_ && instance_) {
        UnregisterClassW(kOverlayWindowClass, instance_);
        classRegistered_ = false;
    }
    visible_ = false;
}

void OverlayWindow::CancelActiveDrag() {
    if (isDragging_) {
        isDragging_ = false;
        drag_.End();
        if (hwnd_ && GetCapture() == hwnd_) {
            ReleaseCapture();
        }
    }
    hoverZone_ = OverlayHitZone::None;
}

void OverlayWindow::ApplyWindowStyles(const Settings& settings, bool editMode) {
    if (!hwnd_) {
        return;
    }
    if (!editMode) {
        CancelActiveDrag();
    }

    LONG_PTR exStyle = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    exStyle |= (WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);

    if (settings.clickThrough && !editMode) {
        exStyle |= WS_EX_TRANSPARENT;
    } else {
        exStyle &= ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT);
    }

    if (settings.alwaysOnTop) {
        exStyle |= WS_EX_TOPMOST;
    } else {
        exStyle &= ~static_cast<LONG_PTR>(WS_EX_TOPMOST);
    }

    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, exStyle);
    SetWindowPos(
        hwnd_,
        settings.alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
        0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void OverlayWindow::SetVisible(bool show) {
    if (!hwnd_) {
        return;
    }
    if (!show) {
        CancelActiveDrag();
    }
    visible_ = show;
    ShowWindow(hwnd_, show ? SW_SHOWNOACTIVATE : SW_HIDE);
}

HotkeyStatus OverlayWindow::RegisterConfiguredHotkeys(const Settings& settings) {
    UnregisterAllHotkeys();
    HotkeyStatus status;
    if (!hwnd_) {
        return status;
    }

    auto tryReg = [&](int id, const HotkeyBinding& hk, const char* name, bool& okFlag) {
        if (!hk.IsBound()) {
            okFlag = true;
            return;
        }
        const BOOL regOk = RegisterHotKey(hwnd_, id, hk.modifiers | MOD_NOREPEAT, hk.virtualKey);
        if (!regOk) {
            const DWORD err = GetLastError();
            okFlag = false;
            std::string msg = std::string(name) + " hotkey conflict";
            if (err == ERROR_HOTKEY_ALREADY_REGISTERED) {
                msg += " (already in use by another application)";
            } else {
                msg += " (err=" + std::to_string(err) + ")";
            }
            Logger::Instance().Warn("Hotkeys", msg);
            if (!status.summary.empty()) status.summary += "; ";
            status.summary += msg;
        }
    };

    tryReg(kHotkeyIdToggleVisibility, settings.hotkeyToggleVis, "Toggle visibility", status.toggleVisibilityOk);
    tryReg(kHotkeyIdToggleEditMode,   settings.hotkeyEditMode,  "Edit mode",         status.toggleEditModeOk);
    tryReg(kHotkeyIdToggleClickThru,  settings.hotkeyClickThru, "Click-through",     status.toggleClickThruOk);

    if (status.summary.empty()) {
        status.summary = "All configured hotkeys registered.";
    }
    return status;
}

void OverlayWindow::UnregisterAllHotkeys() {
    if (!hwnd_) {
        return;
    }
    UnregisterHotKey(hwnd_, kHotkeyIdToggleVisibility);
    UnregisterHotKey(hwnd_, kHotkeyIdToggleEditMode);
    UnregisterHotKey(hwnd_, kHotkeyIdToggleClickThru);
}

RECT OverlayWindow::ComputeTargetRect(const OverlaySnapshot& snapshot,
                                      const Settings& settings,
                                      bool editMode,
                                      HWND optionalGameWindow,
                                      OverlayLayout& outLayout) {
    win32::MonitorDescriptor targetMon;
    if (settings.monitorMode == MonitorMode::FollowGameWindow && optionalGameWindow && IsWindow(optionalGameWindow)) {
        targetMon = win32::GetMonitorForWindow(optionalGameWindow);
    } else if (settings.monitorMode == MonitorMode::SpecificMonitor) {
        targetMon = win32::FindMonitorByDeviceName(settings.monitorDeviceName);
    } else {
        targetMon = win32::FindMonitorByDeviceName({});
    }

    currentDpi_          = (targetMon.dpiX >= 72) ? targetMon.dpiX : win32::GetDpiForWindowSafe(hwnd_);
    activeMonitorDevice_ = targetMon.deviceName;
    activeMonitorWork_   = targetMon.workRect;

    const auto measureFn = [this](std::wstring_view text, float fontPx, bool semiBold) {
        return renderer_.MeasureTextWidth(text, fontPx, semiBold);
    };
    outLayout = ComputeOverlayLayout(snapshot, settings, currentDpi_, editMode, false, measureFn);
    const int w = (std::max)(1, static_cast<int>(std::lround(outLayout.width)));
    const int h = (std::max)(1, static_cast<int>(std::lround(outLayout.height)));

    const RECT work = targetMon.workRect;
    const int workW = work.right - work.left;
    const int workH = work.bottom - work.top;
    const int margin = static_cast<int>(std::lround(12.0f * outLayout.scale));

    int x = work.left + margin;
    int y = work.top + margin;

    switch (settings.anchor) {
        case OverlayAnchor::TopLeft:
            x = work.left + margin;
            y = work.top + margin;
            break;
        case OverlayAnchor::TopRight:
            x = work.right - w - margin;
            y = work.top + margin;
            break;
        case OverlayAnchor::BottomLeft:
            x = work.left + margin;
            y = work.bottom - h - margin;
            break;
        case OverlayAnchor::BottomRight:
            x = work.right - w - margin;
            y = work.bottom - h - margin;
            break;
        case OverlayAnchor::Custom: {
            const int availX = (std::max)(0, workW - w);
            const int availY = (std::max)(0, workH - h);
            x = work.left + static_cast<int>(std::lround(settings.relativeX * availX));
            y = work.top  + static_cast<int>(std::lround(settings.relativeY * availY));
            break;
        }
    }

    return win32::ClampRectToWorkArea(RECT{ x, y, x + w, y + h }, work);
}

void OverlayWindow::RenderNow(const OverlaySnapshot& snapshot,
                              const Settings& settings,
                              bool editMode,
                              HWND optionalGameWindow,
                              float pulsePhase) {
    if (!hwnd_) {
        return;
    }

    lastSnapshot_   = snapshot;
    scratchSettings_ = settings;
    activeEditMode_ = editMode;

    OverlayLayout layout;
    const RECT target = ComputeTargetRect(snapshot, settings, editMode, optionalGameWindow, layout);
    lastLayout_  = layout;
    currentRect_ = target;

    renderer_.Render(
        hwnd_,
        snapshot,
        layout,
        settings,
        target.left,
        target.top,
        editMode,
        pulsePhase,
        static_cast<int>(hoverZone_));
}

void OverlayWindow::UpdateHoverFeedback(LPARAM lParam) {
    const int x = GET_X_LPARAM(lParam);
    const int y = GET_Y_LPARAM(lParam);
    const OverlayHitZone zone = HitTestOverlay(lastLayout_, x, y, activeEditMode_);
    UpdateCursorForZone(zone);

    if (zone != hoverZone_) {
        hoverZone_ = zone;
        if (visible_ && activeEditMode_) {
            renderer_.Render(hwnd_, lastSnapshot_, lastLayout_, scratchSettings_,
                             currentRect_.left, currentRect_.top, activeEditMode_, 0.0f,
                             static_cast<int>(hoverZone_));
        }
    }
}

void OverlayWindow::HandleDisplayChange() {
    if (!hwnd_) {
        return;
    }
    currentDpi_ = win32::GetDpiForWindowSafe(hwnd_);
    if (callbacks_.onDisplayChanged) {
        callbacks_.onDisplayChanged();
    }
}

void OverlayWindow::UpdateCursorForZone(OverlayHitZone zone) const {
    LPCWSTR cursorId = IDC_ARROW;
    switch (zone) {
        case OverlayHitZone::DragBody:       cursorId = IDC_SIZEALL; break;
        case OverlayHitZone::ResizeRight:    cursorId = IDC_SIZEWE; break;
        case OverlayHitZone::ResizeBottom:   cursorId = IDC_SIZENS; break;
        case OverlayHitZone::ResizeCorner:   cursorId = IDC_SIZENWSE; break;
        case OverlayHitZone::SettingsButton:
        case OverlayHitZone::EditDoneButton: cursorId = IDC_HAND; break;
        default:                             cursorId = IDC_ARROW; break;
    }
    SetCursor(LoadCursorW(nullptr, cursorId));
}

void OverlayWindow::CommitDragOrResize(bool finalCommit) {
    POINT cursor{};
    GetCursorPos(&cursor);

    int newX = currentRect_.left;
    int newY = currentRect_.top;
    int newW = scratchSettings_.widthPx;
    int newH = scratchSettings_.maxHeightPx;

    if (!drag_.Update(cursor, newX, newY, newW, newH)) {
        return;
    }

    scratchSettings_.widthPx     = newW;
    scratchSettings_.maxHeightPx = newH;

    const bool resizingWidth = !finalCommit &&
        (drag_.Zone() == OverlayHitZone::ResizeRight || drag_.Zone() == OverlayHitZone::ResizeCorner);
    const auto measureFn = [this](std::wstring_view text, float fontPx, bool semiBold) {
        return renderer_.MeasureTextWidth(text, fontPx, semiBold);
    };

    // Initial layout estimate to locate the monitor under the dragged window center.
    lastLayout_ = ComputeOverlayLayout(lastSnapshot_, scratchSettings_, currentDpi_, activeEditMode_, resizingWidth, measureFn);
    int pxW = (std::max)(1, static_cast<int>(std::lround(lastLayout_.width)));
    int pxH = (std::max)(1, static_cast<int>(std::lround(lastLayout_.height)));

    const POINT center{ newX + pxW / 2, newY + pxH / 2 };
    HMONITOR mon = MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST);
    const auto monDesc = win32::GetMonitorForHandle(mon);
    activeMonitorDevice_ = monDesc.deviceName;
    activeMonitorWork_   = monDesc.workRect;

    const UINT newDpi = (monDesc.dpiX >= 72) ? monDesc.dpiX : currentDpi_;
    if (newDpi != currentDpi_) {
        currentDpi_ = newDpi;
        lastLayout_ = ComputeOverlayLayout(lastSnapshot_, scratchSettings_, currentDpi_, activeEditMode_, resizingWidth, measureFn);
        pxW = (std::max)(1, static_cast<int>(std::lround(lastLayout_.width)));
        pxH = (std::max)(1, static_cast<int>(std::lround(lastLayout_.height)));
    }

    const bool isMoveDrag = (drag_.Zone() == OverlayHitZone::DragBody);
    int targetX = newX;
    int targetY = newY;
    if (!isMoveDrag && scratchSettings_.anchor != OverlayAnchor::Custom) {
        const RECT work   = monDesc.workRect;
        const int  margin = static_cast<int>(std::lround(12.0f * lastLayout_.scale));
        switch (scratchSettings_.anchor) {
            case OverlayAnchor::TopLeft:
                targetX = work.left + margin;
                targetY = work.top + margin;
                break;
            case OverlayAnchor::TopRight:
                targetX = work.right - pxW - margin;
                targetY = work.top + margin;
                break;
            case OverlayAnchor::BottomLeft:
                targetX = work.left + margin;
                targetY = work.bottom - pxH - margin;
                break;
            case OverlayAnchor::BottomRight:
                targetX = work.right - pxW - margin;
                targetY = work.bottom - pxH - margin;
                break;
            case OverlayAnchor::Custom:
                break;
        }
    }

    const RECT clamped = win32::ClampRectToWorkArea(RECT{ targetX, targetY, targetX + pxW, targetY + pxH }, monDesc.workRect);
    currentRect_ = clamped;

    if (isMoveDrag || scratchSettings_.anchor == OverlayAnchor::Custom) {
        const int availX = (std::max)(1, static_cast<int>((monDesc.workRect.right - monDesc.workRect.left) - pxW));
        const int availY = (std::max)(1, static_cast<int>((monDesc.workRect.bottom - monDesc.workRect.top) - pxH));
        scratchSettings_.anchor    = OverlayAnchor::Custom;
        scratchSettings_.relativeX = std::clamp(static_cast<double>(clamped.left - monDesc.workRect.left) / availX, 0.0, 1.0);
        scratchSettings_.relativeY = std::clamp(static_cast<double>(clamped.top - monDesc.workRect.top) / availY, 0.0, 1.0);
    }
    if (isMoveDrag && scratchSettings_.monitorMode != MonitorMode::FollowGameWindow) {
        scratchSettings_.monitorMode       = MonitorMode::SpecificMonitor;
        scratchSettings_.monitorDeviceName = monDesc.deviceName;
    }

    renderer_.Render(hwnd_, lastSnapshot_, lastLayout_, scratchSettings_,
                     clamped.left, clamped.top, activeEditMode_, 0.0f,
                     static_cast<int>(hoverZone_));

    if (finalCommit && callbacks_.onGeometryCommitted) {
        callbacks_.onGeometryCommitted(scratchSettings_);
    }
}

LRESULT CALLBACK OverlayWindow::WindowProcSetup(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* createStruct = reinterpret_cast<CREATESTRUCTW*>(lParam);
        auto* self = static_cast<OverlayWindow*>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(WindowProcThunk));
        self->hwnd_ = hwnd;
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK OverlayWindow::WindowProcThunk(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<OverlayWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return self->HandleMessage(msg, wParam, lParam);
}

LRESULT OverlayWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_MOUSEACTIVATE:
            // Never steal foreground focus from a game or TeamSpeak.
            return MA_NOACTIVATE;

        case kMsgStateChanged:
            if (callbacks_.onStateChanged) callbacks_.onStateChanged();
            return 0;

        case kMsgToggleVisibility:
            if (callbacks_.onToggleVisibility) callbacks_.onToggleVisibility();
            return 0;

        case kMsgToggleEditMode:
            if (callbacks_.onToggleEditMode) callbacks_.onToggleEditMode();
            return 0;

        case kMsgOpenSettings:
            if (callbacks_.onOpenSettings) callbacks_.onOpenSettings();
            return 0;

        case kMsgShutdown:
            if (callbacks_.onShutdownRequested) callbacks_.onShutdownRequested();
            return 0;

        case WM_TIMER:
            if (wParam == kTimerProcessScan) {
                if (callbacks_.onProcessScanTimer) callbacks_.onProcessScanTimer();
                return 0;
            }
            if (wParam == kTimerAnimation) {
                if (callbacks_.onAnimationTimer) callbacks_.onAnimationTimer();
                return 0;
            }
            if (wParam == kTimerConnectionHealth) {
                if (callbacks_.onConnectionHealthTimer) callbacks_.onConnectionHealthTimer();
                return 0;
            }
            break;

        case WM_HOTKEY:
            switch (static_cast<int>(wParam)) {
                case kHotkeyIdToggleVisibility:
                    if (callbacks_.onToggleVisibility) callbacks_.onToggleVisibility();
                    return 0;
                case kHotkeyIdToggleEditMode:
                    if (callbacks_.onToggleEditMode) callbacks_.onToggleEditMode();
                    return 0;
                case kHotkeyIdToggleClickThru:
                    if (callbacks_.onToggleClickThrough) callbacks_.onToggleClickThrough();
                    return 0;
                default:
                    break;
            }
            break;

        case WM_MOUSEMOVE:
            if (isDragging_) {
                CommitDragOrResize(false);
                return 0;
            }
            if (activeEditMode_) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize    = sizeof(tme);
                tme.dwFlags   = TME_LEAVE;
                tme.hwndTrack = hwnd_;
                TrackMouseEvent(&tme);
            }
            UpdateHoverFeedback(lParam);
            return 0;

        case WM_MOUSELEAVE:
            if (hoverZone_ != OverlayHitZone::None) {
                hoverZone_ = OverlayHitZone::None;
                if (visible_ && activeEditMode_) {
                    renderer_.Render(hwnd_, lastSnapshot_, lastLayout_, scratchSettings_,
                                     currentRect_.left, currentRect_.top, activeEditMode_, 0.0f,
                                     static_cast<int>(hoverZone_));
                }
            }
            return 0;

        case WM_SETCURSOR:
            if (activeEditMode_ && LOWORD(lParam) == HTCLIENT) {
                UpdateCursorForZone(hoverZone_);
                return TRUE;
            }
            break;

        case WM_LBUTTONDOWN:
            if (activeEditMode_) {
                const int x = GET_X_LPARAM(lParam);
                const int y = GET_Y_LPARAM(lParam);
                const OverlayHitZone zone = HitTestOverlay(lastLayout_, x, y, true);
                if (zone == OverlayHitZone::SettingsButton) {
                    if (callbacks_.onOpenSettings) callbacks_.onOpenSettings();
                    return 0;
                }
                if (zone == OverlayHitZone::EditDoneButton) {
                    if (callbacks_.onToggleEditMode) callbacks_.onToggleEditMode();
                    return 0;
                }
                if (zone != OverlayHitZone::None) {
                    POINT pt{};
                    GetCursorPos(&pt);
                    drag_.Begin(zone, pt, currentRect_, scratchSettings_.widthPx, scratchSettings_.maxHeightPx, lastLayout_.scale);
                    isDragging_ = true;
                    SetCapture(hwnd_);
                    return 0;
                }
            }
            return 0;

        case WM_LBUTTONUP:
            if (isDragging_) {
                isDragging_ = false;
                ReleaseCapture();
                CommitDragOrResize(true);
                drag_.End();
                return 0;
            }
            return 0;

        case WM_CAPTURECHANGED:
            if (isDragging_) {
                isDragging_ = false;
                drag_.End();
            }
            return 0;

        case WM_RBUTTONUP:
            if (activeEditMode_ && callbacks_.onOpenSettings) {
                callbacks_.onOpenSettings();
                return 0;
            }
            break;

        case WM_DISPLAYCHANGE:
            HandleDisplayChange();
            return 0;

        case WM_DPICHANGED:
            currentDpi_ = HIWORD(wParam);
            HandleDisplayChange();
            return 0;

        case WM_CLOSE:
            SetVisible(false);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace ts3vo
