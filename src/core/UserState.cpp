#include "core/UserState.h"

#include "common/Utf8.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cwctype>

namespace ts3vo {

ConnectionHealth EvaluateConnectionHealth(bool hasPing,
                                          std::uint64_t pingMs,
                                          bool hasPacketLoss,
                                          double packetLossPct,
                                          const ConnectionHealthThresholds& thresholds) {
    ConnectionHealth out;
    if (hasPing && pingMs <= 60000) {
        out.hasPing = true;
        out.pingMs  = pingMs;
    }
    if (hasPacketLoss && std::isfinite(packetLossPct) && packetLossPct >= 0.0 && packetLossPct <= 100.0) {
        out.hasPacketLoss = true;
        out.packetLossPct = packetLossPct;
    }
    if (!out.hasPing && !out.hasPacketLoss) {
        out.level = ConnectionHealthLevel::Unknown;
        return out;
    }

    const std::uint64_t safePingWarn = static_cast<std::uint64_t>((std::max)(1, thresholds.pingWarningMs));
    const std::uint64_t safePingCrit = static_cast<std::uint64_t>((std::max)(thresholds.pingWarningMs, thresholds.pingCriticalMs));
    const double safeLossWarn = (std::max)(0.1, thresholds.packetLossWarningPct);
    const double safeLossCrit = (std::max)(safeLossWarn, thresholds.packetLossCriticalPct);

    if (out.hasPing) {
        if (out.pingMs >= safePingCrit) {
            out.pingCritical = true;
            out.pingWarning  = true;
        } else if (out.pingMs >= safePingWarn) {
            out.pingWarning = true;
        }
    }
    if (out.hasPacketLoss) {
        if (out.packetLossPct >= safeLossCrit) {
            out.lossCritical = true;
            out.lossWarning  = true;
        } else if (out.packetLossPct >= safeLossWarn) {
            out.lossWarning = true;
        }
    }

    if (out.lossCritical || out.pingCritical) {
        out.level = ConnectionHealthLevel::Critical;
    } else if (out.lossWarning || out.pingWarning) {
        out.level = ConnectionHealthLevel::Warning;
    } else {
        out.level = ConnectionHealthLevel::Normal;
    }
    return out;
}

std::wstring FormatPacketLossPercentFixed1(double pct) {
    if (!std::isfinite(pct) || pct <= 0.0) {
        return L"0.0";
    }
    const double clamped = (std::min)(100.0, pct);
    const int tenths = static_cast<int>(std::lround(clamped * 10.0));
    return std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10);
}

std::wstring FormatConnectionAlertText(const ConnectionHealth& health) {
    if (!health.IsAlert()) {
        return {};
    }

    const bool showLoss = health.hasPacketLoss && health.lossWarning;
    const bool showPing = health.hasPing && health.pingWarning;

    // Pure integer formatting: 100% immune to Qt host LC_NUMERIC comma locales and avoids
    // "10.0%" vs "10%" width discontinuity around 9.95%..10.0%.
    auto formatLoss = [](double pct) -> std::wstring {
        const double clamped = std::clamp(pct, 0.0, 100.0);
        const int tenths = static_cast<int>(std::lround(clamped * 10.0));
        if (tenths >= 100) {
            const int whole = (std::min)(100, (tenths + 5) / 10);
            return std::to_wstring(whole) + L"%";
        }
        return std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10) + L"%";
    };

    auto formatPing = [](std::uint64_t ms) -> std::wstring {
        if (ms > 999) {
            return L"999+ms";
        }
        return std::to_wstring(ms) + L"ms";
    };

    if (showLoss && showPing) {
        return formatLoss(health.packetLossPct) + L" \u00B7 " + formatPing(health.pingMs);
    }
    if (showLoss) {
        return L"PL " + formatLoss(health.packetLossPct);
    }
    if (showPing) {
        return formatPing(health.pingMs);
    }
    return {};
}

std::vector<MemberState> SortChannelMembers(std::vector<MemberState> members, bool sortSpeakingFirst) {
    std::stable_sort(members.begin(), members.end(), [sortSpeakingFirst](const MemberState& a, const MemberState& b) {
        if (sortSpeakingFirst && a.isSpeaking != b.isSpeaking) {
            return a.isSpeaking && !b.isSpeaking;
        }
        if (a.joinOrder != b.joinOrder) {
            return a.joinOrder < b.joinOrder;
        }
        return a.clientId < b.clientId;
    });
    return members;
}

std::uint32_t PickAvatarFallbackColor(const std::string& nickname, std::uint16_t clientId) {
    static constexpr std::array<std::uint32_t, 8> kPalette = {
        0x3B82F6u, // Blue
        0x8B5CF6u, // Violet
        0x06B6D4u, // Cyan
        0x10B981u, // Emerald
        0xF59E0Bu, // Amber
        0xEF4444u, // Rose/Red
        0xEC4899u, // Pink
        0x6366F1u  // Indigo
    };
    std::uint32_t hash = 2166136261u;
    if (!nickname.empty()) {
        for (unsigned char ch : nickname) {
            hash ^= ch;
            hash *= 16777619u;
        }
    } else {
        hash ^= clientId;
        hash *= 16777619u;
    }
    return kPalette[hash % kPalette.size()];
}

std::wstring BuildInitials(const std::string& nickname) {
    const std::wstring wide = utf8::ToWide(utf8::Trim(nickname));
    if (wide.empty()) {
        return L"?";
    }

    std::wstring initials;
    bool takeNext = true;
    for (wchar_t ch : wide) {
        if (std::iswspace(ch) || ch == L'_' || ch == L'-' || ch == L'.' || ch == L'|') {
            takeNext = true;
            continue;
        }
        if (takeNext && std::iswalnum(ch)) {
            initials.push_back(static_cast<wchar_t>(std::towupper(ch)));
            takeNext = false;
            if (initials.size() >= 2) {
                break;
            }
        }
    }

    if (initials.empty()) {
        initials.push_back(static_cast<wchar_t>(std::towupper(wide.front())));
    }
    return initials;
}

} // namespace ts3vo
