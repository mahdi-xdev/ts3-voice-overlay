#include "overlay/OverlayLayout.h"

#include "common/Strings.h"
#include "common/Utf8.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ts3vo {
namespace {

float EstimateTextWidthFallback(std::wstring_view text, float fontSizePx, bool semiBold) {
    float units = 0.0f;
    for (wchar_t ch : text) {
        if (ch == L' ') {
            units += 0.30f;
        } else if (ch == L'i' || ch == L'l' || ch == L'I' || ch == L'|' || ch == L'.' || ch == L':' || ch == L'!') {
            units += 0.32f;
        } else if (ch == L'm' || ch == L'w' || ch == L'M' || ch == L'W' || ch >= 0x0600) {
            units += 0.78f;
        } else if (ch >= L'A' && ch <= L'Z') {
            units += 0.66f;
        } else {
            units += 0.56f;
        }
    }
    const float weightFactor = semiBold ? 1.05f : 1.0f;
    return std::ceil(units * fontSizePx * weightFactor);
}

float MeasureWidth(const TextWidthMeasureFn& fn, std::wstring_view text, float fontSizePx, bool semiBold) {
    if (text.empty()) {
        return 0.0f;
    }
    if (fn) {
        const float w = fn(text, fontSizePx, semiBold);
        if (w > 0.0f) {
            return std::ceil(w);
        }
    }
    return EstimateTextWidthFallback(text, fontSizePx, semiBold);
}

std::wstring BuildChannelHeaderText(const OverlaySnapshot& snapshot, const Settings& settings) {
    if (!snapshot.connected || !snapshot.inChannel) {
        return {};
    }
    std::wstring line;
    if (settings.showServerName && !snapshot.serverName.empty()) {
        line += utf8::ToWide(snapshot.serverName);
    }
    if (settings.showChannelName && !snapshot.channelName.empty()) {
        if (!line.empty()) line += L" / ";
        line += utf8::ToWide(snapshot.channelName);
    }
    return line;
}

std::wstring BuildFooterText(const OverlaySnapshot& snapshot,
                             const Settings& settings,
                             std::size_t hiddenOverflowCount) {
    if (!snapshot.connected || !snapshot.inChannel) {
        return {};
    }
    if (!settings.showMemberCount && hiddenOverflowCount > 0) {
        wchar_t buf[48]{};
        std::swprintf(buf, std::size(buf), strings::kOverlayOverflowFmt, hiddenOverflowCount);
        return buf;
    }
    if (settings.showMemberCount) {
        std::wstring text;
        if (snapshot.members.size() == 1) {
            text = strings::kOverlayMemberSingular;
        } else {
            wchar_t buf[64]{};
            std::swprintf(buf, std::size(buf), strings::kOverlayMemberPluralFmt, snapshot.members.size());
            text = buf;
        }
        if (hiddenOverflowCount > 0) {
            wchar_t moreBuf[48]{};
            std::swprintf(moreBuf, std::size(moreBuf), L" (+%zu)", hiddenOverflowCount);
            text += moreBuf;
        }
        return text;
    }
    return {};
}

} // namespace

MemberIconPlan ResolveMemberIcons(const MemberState& m) {
    MemberIconPlan plan;
    const bool anyKnown = (m.inputMuted != TriState::Unknown ||
                           m.outputMuted != TriState::Unknown ||
                           m.outputOnlyMuted != TriState::Unknown ||
                           m.inputHardware != TriState::Unknown ||
                           m.outputHardware != TriState::Unknown);
    if (!anyKnown) {
        plan.count   = 1;
        plan.primary = MemberIconKind::Unknown;
        return plan;
    }

    // Hardware-off (CLIENT_*_HARDWARE == 0 == TriState::False) takes priority over soft mute.
    MemberIconKind outKind = MemberIconKind::None;
    if (m.outputHardware == TriState::False) {
        outKind = MemberIconKind::OutputHardwareOff;
    } else if (m.outputMuted == TriState::True) {
        outKind = MemberIconKind::OutputMuted;
    } else if (m.outputOnlyMuted == TriState::True) {
        outKind = MemberIconKind::OutputOnlyMuted;
    }

    MemberIconKind inKind = MemberIconKind::None;
    if (m.inputHardware == TriState::False) {
        inKind = MemberIconKind::MicHardwareOff;
    } else if (m.inputMuted == TriState::True) {
        inKind = MemberIconKind::MicMuted;
    }

    if (outKind != MemberIconKind::None && inKind != MemberIconKind::None) {
        plan.count     = 2;
        plan.primary   = outKind;
        plan.secondary = inKind;
    } else if (outKind != MemberIconKind::None) {
        plan.count   = 1;
        plan.primary = outKind;
    } else if (inKind != MemberIconKind::None) {
        plan.count   = 1;
        plan.primary = inKind;
    }
    // Unmuted users with open hardware display no right-side icon (zero width jitter).
    return plan;
}

int CountPersistentMemberIcons(const MemberState& m) {
    return ResolveMemberIcons(m).count;
}

OverlayLayout ComputeOverlayLayout(const OverlaySnapshot& snapshot,
                                   const Settings& settings,
                                   UINT dpi,
                                   bool editMode,
                                   bool forceFixedMaxWidth,
                                   const TextWidthMeasureFn& measureFn) {
    OverlayLayout layout;
    const float safeDpi = (dpi >= 72) ? static_cast<float>(dpi) : 96.0f;
    layout.scale = safeDpi / 96.0f;
    const float s = layout.scale;

    const bool superCompact = settings.superCompactMode;
    const bool compact      = settings.compactMode || superCompact;
    const bool showAvatars  = settings.showAvatars && !superCompact;

    layout.cornerRadius    = std::round((compact ? 6.0f : 8.0f) * s);
    layout.borderThickness = (std::max)(1.0f, std::round(1.0f * s));
    layout.paddingX        = std::round((superCompact ? 3.0f : (compact ? 4.0f : 5.0f)) * s);
    layout.paddingY        = std::round((superCompact ? 2.0f : (compact ? 4.0f : 5.0f)) * s);

    const int configuredRowDip  = superCompact
        ? (std::min)(settings.compactRowHeightPx, 19)
        : (compact ? settings.compactRowHeightPx : settings.rowHeightPx);
    const int minReadableRowDip = settings.fontSizePt + (superCompact ? 7 : (compact ? 9 : 12));
    const float rowH            = std::round(static_cast<float>((std::max)(configuredRowDip, minReadableRowDip)) * s);
    const float rowGap          = std::round((compact ? 1.0f : 2.0f) * s);
    const float innerPad        = std::round((superCompact ? 3.0f : (compact ? 4.0f : 5.0f)) * s);

    const float maxAllowedW = std::round(static_cast<float>(settings.widthPx) * s);
    const float iconSz      = std::round((superCompact ? 11.0f : (compact ? 12.0f : 14.0f)) * s);
    const float iconGap     = std::round(3.0f * s);
    const float recDotSz    = std::round((superCompact ? 6.0f : 7.0f) * s);
    const float avatarGap   = std::round((compact ? 5.0f : 7.0f) * s);

    const float rawAvatar      = static_cast<float>(settings.avatarSizePx) * s;
    const float maxAvatarByRow = rowH - std::round((compact ? 4.0f : 6.0f) * s);
    const float maxWorstRightW = 2.0f * iconSz + 2.0f * iconGap + recDotSz + std::round(5.0f * s);
    const float maxAvatarByW   = maxAllowedW - (layout.paddingX * 2.0f + innerPad * 2.0f + avatarGap + maxWorstRightW + std::round(20.0f * s));
    const float maxAvatar      = (std::min)(maxAvatarByRow, maxAvatarByW);
    const float avatarSz       = (std::max)(12.0f * s, (std::min)(rawAvatar, maxAvatar));
    const float dotSz          = std::round(6.0f * s);
    const float avatarSlotW    = showAvatars ? avatarSz : dotSz;

    // Determine visible member count: auto-sizes 1..maxVisibleMembers (capped at 10).
    const std::size_t memberCap = static_cast<std::size_t>(
        std::clamp(settings.maxVisibleMembers, 1, kMaxAutoSupportedMembers));
    const bool hasMembers = snapshot.connected && snapshot.inChannel && !snapshot.members.empty();
    const std::size_t visibleCount = hasMembers ? (std::min)(snapshot.members.size(), memberCap) : 0;
    layout.hiddenOverflowCount     = hasMembers ? (snapshot.members.size() - visibleCount) : 0;

    const float baseFontPx = static_cast<float>(settings.fontSizePt) * s;
    const float subFontPx  = baseFontPx * 0.84f;
    const float footFontPx = baseFontPx * 0.80f;

    const std::wstring channelText = BuildChannelHeaderText(snapshot, settings);
    const std::wstring footerText  = BuildFooterText(snapshot, settings, layout.hiddenOverflowCount);
    const bool showConnAlert       = settings.showConnectionWarning &&
                                     snapshot.connected &&
                                     snapshot.connectionHealth.IsAlert();
    const std::wstring alertText   = showConnAlert ? FormatConnectionAlertText(snapshot.connectionHealth) : std::wstring();
    const float alertIconSz        = (std::max)(std::round((superCompact ? 11.0f : (compact ? 12.0f : 13.0f)) * s),
                                                std::round(footFontPx * 1.15f));
    const float alertIconGap       = std::round(4.0f * s);

    layout.showHeaderBar        = editMode;
    layout.showChannelLine      = !channelText.empty();
    layout.showHeaderDivider    = (!superCompact || editMode) && (layout.showHeaderBar || layout.showChannelLine);
    layout.showFooter           = !footerText.empty();
    layout.showFooterDivider    = (!superCompact || editMode) && layout.showFooter && settings.showMemberCount;
    layout.showConnectionAlert  = showConnAlert && !alertText.empty();
    layout.connectionAlertLevel = layout.showConnectionAlert
        ? snapshot.connectionHealth.level
        : ConnectionHealthLevel::Normal;

    float maxContentWidth = 0.0f;

    if (layout.showChannelLine) {
        const float chW = layout.paddingX * 2.0f + innerPad * 2.0f +
                          MeasureWidth(measureFn, channelText, subFontPx, false) + 4.0f * s;
        maxContentWidth = (std::max)(maxContentWidth, chW);
    }

    if (!hasMembers) {
        std::wstring emptyMsg = strings::kOverlayEmptyChannel;
        if (!snapshot.connected) {
            emptyMsg = strings::kOverlayNoServer;
        } else if (!snapshot.inChannel) {
            emptyMsg = strings::kOverlayNoChannel;
        }
        const float emptyW = layout.paddingX * 2.0f + innerPad * 2.0f + dotSz + avatarGap +
                             MeasureWidth(measureFn, emptyMsg, subFontPx, false) + 4.0f * s;
        maxContentWidth = (std::max)(maxContentWidth, emptyW);
    } else {
        for (std::size_t i = 0; i < visibleCount; ++i) {
            const auto& m = snapshot.members[i];
            const int icons = CountPersistentMemberIcons(m);
            const bool isRecording = (m.isRecording == TriState::True);
            const float iconsPartW = (icons <= 0)
                ? 0.0f
                : (static_cast<float>(icons) * iconSz + static_cast<float>(icons - 1) * iconGap);
            const float recPartW = isRecording
                ? (recDotSz + ((icons > 0) ? iconGap : 0.0f))
                : 0.0f;
            const float rightAreaW = (isRecording || icons > 0)
                ? (std::round(5.0f * s) + recPartW + iconsPartW)
                : 0.0f;
            const std::wstring wideNick = utf8::ToWide(m.nickname);
            const float nickW = MeasureWidth(measureFn, wideNick, baseFontPx, true);
            const float rowW  = layout.paddingX * 2.0f + innerPad * 2.0f +
                                avatarSlotW + avatarGap + nickW + std::round(3.0f * s) + rightAreaW;
            maxContentWidth = (std::max)(maxContentWidth, rowW);
        }
    }

    if (layout.showFooter) {
        const float fw = layout.paddingX * 2.0f + innerPad * 2.0f +
                         MeasureWidth(measureFn, footerText, footFontPx, true) + 4.0f * s;
        maxContentWidth = (std::max)(maxContentWidth, fw);
    }

    if (layout.showConnectionAlert) {
        const float aw = layout.paddingX * 2.0f + innerPad * 2.0f +
                         alertIconSz + alertIconGap +
                         MeasureWidth(measureFn, alertText, footFontPx, true) + 4.0f * s;
        maxContentWidth = (std::max)(maxContentWidth, aw);
    }

    float minAllowedW       = std::round(static_cast<float>(superCompact ? (std::min)(settings.minWidthPx, 52) : settings.minWidthPx) * s);
    if (editMode) {
        minAllowedW = (std::max)(minAllowedW, std::round(146.0f * s));
    }
    minAllowedW = (std::min)(minAllowedW, maxAllowedW);

    if (!settings.responsiveWidth || forceFixedMaxWidth) {
        layout.width = maxAllowedW;
    } else {
        layout.width = std::clamp(std::ceil(maxContentWidth), minAllowedW, maxAllowedW);
    }

    const float contentLeft  = layout.paddingX;
    const float contentRight = layout.width - layout.paddingX;
    float y = layout.paddingY;

    // Edit Mode control bar (hidden during normal gameplay for zero distraction)
    if (layout.showHeaderBar) {
        const float btnSize    = std::round(18.0f * s);
        const float btnGap     = std::round(3.0f * s);
        const float headerRowH = std::round(18.0f * s);
        layout.headerRect = { contentLeft + innerPad, y, contentRight - innerPad, y + headerRowH };
        layout.settingsBtnRect = {
            contentRight - innerPad - btnSize,
            y + (headerRowH - btnSize) * 0.5f,
            contentRight - innerPad,
            y + (headerRowH + btnSize) * 0.5f
        };
        layout.editBtnRect = {
            layout.settingsBtnRect.left - btnGap - btnSize,
            layout.settingsBtnRect.top,
            layout.settingsBtnRect.left - btnGap,
            layout.settingsBtnRect.bottom
        };
        layout.titleRect = { contentLeft + innerPad, y, layout.editBtnRect.left - 4.0f * s, y + headerRowH };
        y += headerRowH;
    }

    if (layout.showChannelLine) {
        if (layout.showHeaderBar) {
            y += std::round(2.0f * s);
        }
        const float chH = (std::max)(std::round(15.0f * s), std::ceil(subFontPx * 1.42f));
        layout.channelRect = { contentLeft + innerPad, y, contentRight - innerPad, y + chH };
        y += chH;
    }

    if (layout.showHeaderDivider) {
        y += std::round(3.0f * s);
        layout.headerDividerY = y;
        y += std::round(4.0f * s);
    } else if (layout.showChannelLine) {
        y += std::round(2.0f * s);
    }

    // Body: compact empty pill OR 1..10 responsive member rows
    if (!hasMembers) {
        const float emptyH = std::round((superCompact ? 18.0f : (compact ? 20.0f : 22.0f)) * s);
        layout.emptyStateRect = { contentLeft + innerPad, y, contentRight - innerPad, y + emptyH };
        y += emptyH;
    } else {
        layout.rows.reserve(visibleCount);
        for (std::size_t i = 0; i < visibleCount; ++i) {
            RowLayout row;
            row.memberIndex = i;
            row.iconCount   = CountPersistentMemberIcons(snapshot.members[i]);
            row.isRecording = (snapshot.members[i].isRecording == TriState::True);
            row.rowRect     = { contentLeft, y, contentRight, y + rowH };

            row.avatarRect = {
                row.rowRect.left + innerPad,
                row.rowRect.top + (rowH - avatarSlotW) * 0.5f,
                row.rowRect.left + innerPad + avatarSlotW,
                row.rowRect.top + (rowH + avatarSlotW) * 0.5f
            };

            float cursorRight   = row.rowRect.right - innerPad;
            float textRight     = cursorRight;
            float hardTextLimit = cursorRight;
            if (row.isRecording) {
                row.recordingDotRect = {
                    cursorRight - recDotSz,
                    row.rowRect.top + (rowH - recDotSz) * 0.5f,
                    cursorRight,
                    row.rowRect.top + (rowH + recDotSz) * 0.5f
                };
                cursorRight   = row.recordingDotRect.left - iconGap;
                textRight     = row.recordingDotRect.left - std::round(5.0f * s);
                hardTextLimit = row.recordingDotRect.left - std::round(2.0f * s);
            }
            if (row.iconCount >= 1) {
                row.statusIconRect = {
                    cursorRight - iconSz,
                    row.rowRect.top + (rowH - iconSz) * 0.5f,
                    cursorRight,
                    row.rowRect.top + (rowH + iconSz) * 0.5f
                };
                cursorRight   = row.statusIconRect.left - iconGap;
                textRight     = row.statusIconRect.left - std::round(5.0f * s);
                hardTextLimit = row.statusIconRect.left - std::round(2.0f * s);
            }
            if (row.iconCount >= 2) {
                row.secondaryIconRect = {
                    cursorRight - iconSz,
                    row.rowRect.top + (rowH - iconSz) * 0.5f,
                    cursorRight,
                    row.rowRect.top + (rowH + iconSz) * 0.5f
                };
                textRight     = row.secondaryIconRect.left - std::round(5.0f * s);
                hardTextLimit = row.secondaryIconRect.left - std::round(2.0f * s);
            }

            const float textLeft      = row.avatarRect.right + avatarGap;
            const float safeTextRight = (std::max)(textLeft, (std::min)(hardTextLimit, (std::max)(textLeft + 8.0f * s, textRight)));
            row.textRect = {
                textLeft,
                row.rowRect.top,
                safeTextRight,
                row.rowRect.bottom
            };

            layout.rows.push_back(row);
            y += rowH;
            if (i + 1 < visibleCount) {
                y += rowGap;
            }
        }
    }

    if (layout.showFooter) {
        y += std::round(3.0f * s);
        if (layout.showFooterDivider) {
            layout.footerDividerY = y;
            y += std::round(3.0f * s);
        }
        const float fh = (std::max)(std::round(14.0f * s), std::ceil(footFontPx * 1.45f));
        layout.footerRect = { contentLeft + innerPad, y, contentRight - innerPad, y + fh };
        y += fh;
    }

    if (layout.showConnectionAlert) {
        y += std::round((superCompact ? 2.0f : 3.0f) * s);
        const float alertH = (std::max)(
            std::round((superCompact ? 14.0f : (compact ? 16.0f : 18.0f)) * s),
            std::ceil(footFontPx * (superCompact ? 1.45f : 1.55f)));
        layout.connectionAlertRect = { contentLeft, y, contentRight, y + alertH };
        const float iconLeft = layout.connectionAlertRect.left + innerPad;
        layout.connectionAlertIconRect = {
            iconLeft,
            y + (alertH - alertIconSz) * 0.5f,
            iconLeft + alertIconSz,
            y + (alertH + alertIconSz) * 0.5f
        };
        const float alertTextLeft  = layout.connectionAlertIconRect.right + alertIconGap;
        const float alertTextRight = (std::max)(alertTextLeft, layout.connectionAlertRect.right - innerPad);
        layout.connectionAlertTextRect = {
            alertTextLeft,
            y,
            alertTextRight,
            y + alertH
        };
        y += alertH;
    }

    if (editMode) {
        y += std::round(3.0f * s);
        layout.editHintRect = { contentLeft + innerPad, y, contentRight - 12.0f * s, y + std::round(13.0f * s) };
        y += std::round(13.0f * s);
    }

    layout.height = y + layout.paddingY;

    const float gripSz = std::round(11.0f * s);
    layout.resizeGripRect = {
        layout.width - gripSz - 2.0f * s,
        layout.height - gripSz - 2.0f * s,
        layout.width - 2.0f * s,
        layout.height - 2.0f * s
    };

    return layout;
}

} // namespace ts3vo
