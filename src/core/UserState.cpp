#include "core/UserState.h"

#include "common/Utf8.h"

#include <algorithm>
#include <array>
#include <cwctype>

namespace ts3vo {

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
