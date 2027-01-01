#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ts3vo {

enum class TriState : std::uint8_t {
    Unknown = 0,
    False   = 1,
    True    = 2
};

enum class ConnectionHealthLevel : std::uint8_t {
    Unknown  = 0,
    Normal   = 1,
    Warning  = 2,
    Critical = 3
};

struct ConnectionHealthThresholds {
    int    pingWarningMs         = 120;
    int    pingCriticalMs        = 200;
    double packetLossWarningPct  = 2.0;
    double packetLossCriticalPct = 5.0;
};

struct ConnectionHealth {
    bool                  hasPing       = false;
    std::uint64_t         pingMs        = 0;
    bool                  hasPacketLoss = false;
    double                packetLossPct = 0.0; // Percentage points [0.0, 100.0]
    bool                  pingWarning   = false;
    bool                  pingCritical  = false;
    bool                  lossWarning   = false;
    bool                  lossCritical  = false;
    ConnectionHealthLevel level         = ConnectionHealthLevel::Unknown;

    bool IsAlert() const {
        return level == ConnectionHealthLevel::Warning || level == ConnectionHealthLevel::Critical;
    }
};

struct MemberState {
    std::uint16_t clientId             = 0;
    std::string   nickname;
    std::string   avatarPath;            // UTF-8 local cache path; empty if none/not downloaded
    std::uint64_t joinOrder            = 0;
    bool          isSelf               = false;
    bool          isSpeaking           = false;
    bool          talkingWhileDisabled = false; // Valid ONLY when isSelf == true
    TriState      inputMuted           = TriState::Unknown; // CLIENT_INPUT_MUTED
    TriState      outputMuted          = TriState::Unknown; // CLIENT_OUTPUT_MUTED (implies mic muted)
    TriState      outputOnlyMuted      = TriState::Unknown; // CLIENT_OUTPUTONLY_MUTED (mic may stay active)
    TriState      isRecording          = TriState::Unknown; // CLIENT_IS_RECORDING (incoming audio recording)
    TriState      inputHardware        = TriState::Unknown; // CLIENT_INPUT_HARDWARE (0 = no capture device open)
    TriState      outputHardware       = TriState::Unknown; // CLIENT_OUTPUT_HARDWARE (0 = no playback device open)
};

struct ConnectionOption {
    std::uint64_t handlerId  = 0;
    std::string   serverName;
    bool          connected  = false;
};

struct OverlaySnapshot {
    std::uint64_t                 generation             = 0;
    std::uint64_t                 activeHandlerId        = 0;
    bool                          connected              = false;
    bool                          inChannel              = false;
    std::string                   serverName;
    std::uint64_t                 channelId              = 0;
    std::string                   channelName;
    std::uint16_t                 localClientId          = 0;
    std::vector<MemberState>      members;
    std::vector<ConnectionOption> connections;
    bool                          hasSpeakingMember      = false;
    bool                          hasRecordingMember     = false;
    ConnectionHealth              connectionHealth;
};

ConnectionHealth EvaluateConnectionHealth(bool hasPing,
                                          std::uint64_t pingMs,
                                          bool hasPacketLoss,
                                          double packetLossPct,
                                          const ConnectionHealthThresholds& thresholds);
std::wstring FormatPacketLossPercentFixed1(double pct);
std::wstring FormatConnectionAlertText(const ConnectionHealth& health);

std::vector<MemberState> SortChannelMembers(std::vector<MemberState> members, bool sortSpeakingFirst);

// Deterministic color index for fallback initials circle based on nickname/clientId
std::uint32_t PickAvatarFallbackColor(const std::string& nickname, std::uint16_t clientId);
std::wstring BuildInitials(const std::string& nickname);

} // namespace ts3vo
