#pragma once

#include "core/ConnectionStateManager.h"
#include "core/UserState.h"

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace ts3vo {

class StateStore {
public:
    using NotifyCallback = std::function<void()>;

    void SetNotifyCallback(NotifyCallback callback);
    void SetSortSpeakingFirst(bool enabled);
    void SetConnectionHealthThresholds(const ConnectionHealthThresholds& thresholds);

    void SetCurrentTabHandler(std::uint64_t handlerId);
    void SetPinnedHandler(std::uint64_t handlerId);

    void SetConnectionEstablished(std::uint64_t handlerId,
                                  const std::string& serverName,
                                  std::uint16_t localClientId,
                                  std::uint64_t channelId,
                                  const std::string& channelName,
                                  const std::vector<MemberState>& members);
    void SetConnectionDisconnected(std::uint64_t handlerId);
    void SetServerName(std::uint64_t handlerId, const std::string& serverName);
    void SetChannelSnapshot(std::uint64_t handlerId,
                            std::uint64_t channelId,
                            const std::string& channelName,
                            const std::vector<MemberState>& members);
    void SetChannelName(std::uint64_t handlerId, std::uint64_t channelId, const std::string& channelName);

    void UpsertChannelMember(std::uint64_t handlerId, const MemberState& member);
    void RemoveChannelMember(std::uint64_t handlerId, std::uint16_t clientId);
    void UpdateMemberNickname(std::uint64_t handlerId, std::uint16_t clientId, const std::string& nickname);
    void UpdateMemberMutes(std::uint64_t handlerId,
                           std::uint16_t clientId,
                           TriState inputMuted,
                           TriState outputMuted,
                           TriState outputOnlyMuted);
    void UpdateMemberHardware(std::uint64_t handlerId,
                              std::uint16_t clientId,
                              TriState inputHardware,
                              TriState outputHardware);
    void UpdateMemberInputHardware(std::uint64_t handlerId,
                                   std::uint16_t clientId,
                                   TriState inputHardware);
    void UpdateMemberOutputHardware(std::uint64_t handlerId,
                                    std::uint16_t clientId,
                                    TriState outputHardware);
    void UpdateMemberRecording(std::uint64_t handlerId,
                               std::uint16_t clientId,
                               TriState isRecording);
    void UpdateMemberTalkStatus(std::uint64_t handlerId,
                                std::uint16_t clientId,
                                bool isSpeaking,
                                bool talkingWhileDisabled);
    void UpdateMemberAvatar(std::uint64_t handlerId, std::uint16_t clientId, const std::string& avatarPath);
    void UpdateConnectionHealth(std::uint64_t handlerId,
                                bool hasPing,
                                std::uint64_t pingMs,
                                bool hasPacketLoss,
                                double packetLossPct);

    void ClearAll();

    // Safe read helpers (never hold locks while calling external APIs).
    bool IsMemberInCurrentChannel(std::uint64_t handlerId, std::uint16_t clientId) const;
    bool GetConnectionContext(std::uint64_t handlerId,
                              std::uint16_t& outLocalClientId,
                              std::uint64_t& outChannelId) const;
    std::uint64_t GetActiveConnectionContext(std::uint16_t& outLocalClientId) const;
    std::vector<std::pair<std::uint64_t, std::uint16_t>> GetConnectedSelfTargets() const;
    OverlaySnapshot GetSnapshot() const;

private:
    void RebuildSnapshotLocked();
    void FireNotify(const NotifyCallback& cb);

    mutable std::mutex         mutex_;
    ConnectionStateManager     manager_;
    bool                       sortSpeakingFirst_ = true;
    ConnectionHealthThresholds healthThresholds_;
    OverlaySnapshot            snapshot_;
    NotifyCallback             notifyCallback_;
};

} // namespace ts3vo
