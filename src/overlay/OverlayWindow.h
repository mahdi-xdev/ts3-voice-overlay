#pragma once

#include "core/UserState.h"
#include "overlay/OverlayInput.h"
#include "overlay/OverlayLayout.h"
#include "overlay/OverlayRenderer.h"
#include "settings/Settings.h"

#include <Windows.h>

#include <functional>
#include <string>

namespace ts3vo {

struct HotkeyStatus {
    bool toggleVisibilityOk = true;
    bool toggleEditModeOk   = true;
    bool toggleClickThruOk  = true;
    std::string summary;
};

class OverlayWindow {
public:
    struct Callbacks {
        std::function<void()>                        onStateChanged;
        std::function<void()>                        onOpenSettings;
        std::function<void()>                        onToggleEditMode;
        std::function<void()>                        onToggleVisibility;
        std::function<void()>                        onToggleClickThrough;
        std::function<void(const Settings& updated)> onGeometryCommitted;
        std::function<void()>                        onDisplayChanged;
        std::function<void()>                        onProcessScanTimer;
        std::function<void()>                        onAnimationTimer;
        std::function<void()>                        onConnectionHealthTimer;
        std::function<void()>                        onShutdownRequested;
    };

    OverlayWindow() = default;
    ~OverlayWindow();

    bool Create(HINSTANCE instance, Callbacks callbacks);
    void Destroy();

    HWND GetHwnd() const { return hwnd_; }
    UINT GetCurrentDpi() const { return currentDpi_; }
    bool IsVisible() const { return visible_; }

    void ApplyWindowStyles(const Settings& settings, bool editMode);
    void SetVisible(bool show);
    HotkeyStatus RegisterConfiguredHotkeys(const Settings& settings);
    void UnregisterAllHotkeys();

    RECT ComputeTargetRect(const OverlaySnapshot& snapshot,
                           const Settings& settings,
                           bool editMode,
                           HWND optionalGameWindow,
                           OverlayLayout& outLayout);

    void RenderNow(const OverlaySnapshot& snapshot,
                   const Settings& settings,
                   bool editMode,
                   HWND optionalGameWindow,
                   float pulsePhase);

    void UpdateHoverFeedback(LPARAM lParam);
    void HandleDisplayChange();
    void BindActiveState(const Settings* settings, bool editMode) {
        activeSettings_ = settings;
        activeEditMode_ = editMode;
    }

    static constexpr int kHotkeyIdToggleVisibility = 1;
    static constexpr int kHotkeyIdToggleEditMode   = 2;
    static constexpr int kHotkeyIdToggleClickThru  = 3;

    static constexpr UINT kMsgStateChanged     = WM_APP + 1;
    static constexpr UINT kMsgToggleVisibility = WM_APP + 2;
    static constexpr UINT kMsgToggleEditMode   = WM_APP + 3;
    static constexpr UINT kMsgOpenSettings     = WM_APP + 4;
    static constexpr UINT kMsgShutdown         = WM_APP + 5;

    static constexpr UINT_PTR kTimerProcessScan      = 1;
    static constexpr UINT_PTR kTimerAnimation        = 2;
    static constexpr UINT_PTR kTimerConnectionHealth = 3;

private:
    static LRESULT CALLBACK WindowProcSetup(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK WindowProcThunk(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void UpdateCursorForZone(OverlayHitZone zone) const;
    void CancelActiveDrag();
    void CommitDragOrResize(bool finalCommit);

    HWND                  hwnd_            = nullptr;
    HINSTANCE             instance_        = nullptr;
    Callbacks             callbacks_;
    OverlayRenderer       renderer_;
    OverlayLayout         lastLayout_;
    OverlayDragController drag_;
    OverlayHitZone        hoverZone_       = OverlayHitZone::None;
    UINT                  currentDpi_      = 96;
    bool                  visible_         = false;
    bool                  activeEditMode_  = false;
    const Settings*       activeSettings_  = nullptr;
    Settings              scratchSettings_;
    RECT                  currentRect_{};
    std::string           activeMonitorDevice_;
    RECT                  activeMonitorWork_{};
    bool                  classRegistered_ = false;
    bool                  isDragging_      = false;
    OverlaySnapshot       lastSnapshot_;
};

} // namespace ts3vo
