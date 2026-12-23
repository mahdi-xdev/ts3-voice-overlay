#include "overlay/OverlayInput.h"

#include <algorithm>
#include <cmath>

namespace ts3vo {

OverlayHitZone HitTestOverlay(const OverlayLayout& layout, int clientX, int clientY, bool editMode) {
    if (!editMode) {
        return OverlayHitZone::None;
    }

    const float x = static_cast<float>(clientX);
    const float y = static_cast<float>(clientY);

    if (layout.settingsBtnRect.Contains(x, y)) {
        return OverlayHitZone::SettingsButton;
    }
    if (layout.editBtnRect.Contains(x, y)) {
        return OverlayHitZone::EditDoneButton;
    }

    const float edge = 8.0f * layout.scale;
    const bool onRight  = x >= (layout.width - edge) && x <= layout.width;
    const bool onBottom = y >= (layout.height - edge) && y <= layout.height;

    if (layout.resizeGripRect.Contains(x, y) || (onRight && onBottom)) {
        return OverlayHitZone::ResizeCorner;
    }
    if (onRight) {
        return OverlayHitZone::ResizeRight;
    }
    if (onBottom) {
        return OverlayHitZone::ResizeBottom;
    }
    if (x >= 0.0f && x <= layout.width && y >= 0.0f && y <= layout.height) {
        return OverlayHitZone::DragBody;
    }
    return OverlayHitZone::None;
}

void OverlayDragController::Begin(OverlayHitZone zone,
                                  POINT screenPt,
                                  const RECT& windowRect,
                                  int startWidthPx,
                                  int startMaxHeightPx,
                                  float dpiScale) {
    active_           = (zone == OverlayHitZone::DragBody ||
                         zone == OverlayHitZone::ResizeRight ||
                         zone == OverlayHitZone::ResizeBottom ||
                         zone == OverlayHitZone::ResizeCorner);
    zone_             = zone;
    startCursor_      = screenPt;
    startWindowRect_  = windowRect;
    startWidthPx_     = startWidthPx;
    startMaxHeightPx_ = startMaxHeightPx;
    dpiScale_         = (dpiScale > 0.25f) ? dpiScale : 1.0f;
}

bool OverlayDragController::Update(POINT screenPt,
                                   int& outNewX,
                                   int& outNewY,
                                   int& outNewWidthPx,
                                   int& outNewMaxHeightPx) const {
    if (!active_) {
        return false;
    }

    const int dx = screenPt.x - startCursor_.x;
    const int dy = screenPt.y - startCursor_.y;

    outNewX           = startWindowRect_.left;
    outNewY           = startWindowRect_.top;
    outNewWidthPx     = startWidthPx_;
    outNewMaxHeightPx = startMaxHeightPx_;

    switch (zone_) {
        case OverlayHitZone::DragBody:
            outNewX = startWindowRect_.left + dx;
            outNewY = startWindowRect_.top + dy;
            return true;

        case OverlayHitZone::ResizeRight: {
            const int deltaDip = static_cast<int>(std::lround(static_cast<float>(dx) / dpiScale_));
            outNewWidthPx = std::clamp(startWidthPx_ + deltaDip, 120, 480);
            return true;
        }

        case OverlayHitZone::ResizeBottom: {
            const int deltaDip = static_cast<int>(std::lround(static_cast<float>(dy) / dpiScale_));
            outNewMaxHeightPx = std::clamp(startMaxHeightPx_ + deltaDip, 120, 1400);
            return true;
        }

        case OverlayHitZone::ResizeCorner: {
            const int deltaWDip = static_cast<int>(std::lround(static_cast<float>(dx) / dpiScale_));
            const int deltaHDip = static_cast<int>(std::lround(static_cast<float>(dy) / dpiScale_));
            outNewWidthPx     = std::clamp(startWidthPx_ + deltaWDip, 120, 480);
            outNewMaxHeightPx = std::clamp(startMaxHeightPx_ + deltaHDip, 120, 1400);
            return true;
        }

        default:
            return false;
    }
}

void OverlayDragController::End() {
    active_ = false;
    zone_   = OverlayHitZone::None;
}

} // namespace ts3vo
