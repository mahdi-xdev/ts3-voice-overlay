#pragma once

#include "core/UserState.h"
#include "settings/Settings.h"

#include <Windows.h>

#include <cstddef>
#include <functional>
#include <string_view>
#include <vector>

namespace ts3vo {

struct RectF {
    float left   = 0.0f;
    float top    = 0.0f;
    float right  = 0.0f;
    float bottom = 0.0f;

    float Width() const { return right - left; }
    float Height() const { return bottom - top; }
    bool Contains(float x, float y) const {
        return x >= left && x <= right && y >= top && y <= bottom;
    }
};

struct RowLayout {
    std::size_t memberIndex = 0;
    int         iconCount   = 0;
    bool        isRecording = false;
    RectF       rowRect;
    RectF       avatarRect;
    RectF       textRect;
    RectF       statusIconRect;
    RectF       secondaryIconRect;
    RectF       recordingDotRect;
};

struct OverlayLayout {
    float scale               = 1.0f;
    float width               = 160.0f;
    float height              = 36.0f;
    float cornerRadius        = 8.0f;
    float borderThickness     = 1.0f;
    float paddingX            = 5.0f;
    float paddingY            = 5.0f;

    bool  showHeaderBar       = false; // Shown in Edit Mode only (zero title clutter in-game)
    RectF headerRect;
    RectF titleRect;
    RectF settingsBtnRect;
    RectF editBtnRect;

    bool  showChannelLine     = false;
    RectF channelRect;
    bool  showHeaderDivider   = false;
    float headerDividerY      = 0.0f;

    bool                  showFooter            = false;
    bool                  showFooterDivider     = false;
    float                 footerDividerY        = 0.0f;
    RectF                 footerRect;

    bool                  showConnectionAlert   = false;
    ConnectionHealthLevel connectionAlertLevel  = ConnectionHealthLevel::Normal;
    RectF                 connectionAlertRect;
    RectF                 connectionAlertIconRect;
    RectF                 connectionAlertTextRect;

    RectF                 emptyStateRect;
    RectF                 editHintRect;
    RectF                 resizeGripRect;

    std::size_t            hiddenOverflowCount = 0;
    std::vector<RowLayout> rows;
};

using TextWidthMeasureFn = std::function<float(std::wstring_view text, float fontSizePx, bool semiBold)>;

enum class MemberIconKind : std::uint8_t {
    None = 0,
    Unknown,
    MicMuted,
    MicHardwareOff,
    OutputMuted,
    OutputOnlyMuted,
    OutputHardwareOff
};

struct MemberIconPlan {
    int            count     = 0;
    MemberIconKind primary   = MemberIconKind::None; // statusIconRect (rightmost mute/hw icon)
    MemberIconKind secondary = MemberIconKind::None; // secondaryIconRect (left of primary)
};

MemberIconPlan ResolveMemberIcons(const MemberState& member);
int CountPersistentMemberIcons(const MemberState& member);

OverlayLayout ComputeOverlayLayout(const OverlaySnapshot& snapshot,
                                   const Settings& settings,
                                   UINT dpi,
                                   bool editMode,
                                   bool forceFixedMaxWidth = false,
                                   const TextWidthMeasureFn& measureFn = nullptr);

} // namespace ts3vo
