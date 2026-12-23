#pragma once

#include "overlay/OverlayLayout.h"

#include <Windows.h>

namespace ts3vo {

enum class OverlayHitZone {
    None = 0,
    DragBody,
    ResizeRight,
    ResizeBottom,
    ResizeCorner,
    SettingsButton,
    EditDoneButton
};

OverlayHitZone HitTestOverlay(const OverlayLayout& layout, int clientX, int clientY, bool editMode);

class OverlayDragController {
public:
    bool IsActive() const { return active_; }
    OverlayHitZone Zone() const { return zone_; }

    void Begin(OverlayHitZone zone, POINT screenPt, const RECT& windowRect, int startWidthPx, int startMaxHeightPx, float dpiScale);
    bool Update(POINT screenPt,
                int& outNewX,
                int& outNewY,
                int& outNewWidthPx,
                int& outNewMaxHeightPx) const;
    void End();

private:
    bool           active_          = false;
    OverlayHitZone zone_            = OverlayHitZone::None;
    POINT          startCursor_{};
    RECT           startWindowRect_{};
    int            startWidthPx_    = 260;
    int            startMaxHeightPx_ = 480;
    float          dpiScale_        = 1.0f;
};

} // namespace ts3vo
