#pragma once

#include "core/UserState.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ts3vo {

class ChannelMemberManager {
public:
    void Clear();
    void AdvanceJoinOrderPast(std::uint64_t order);
    void UpsertMember(const MemberState& member);
    bool RemoveMember(std::uint16_t clientId);

    bool UpdateNickname(std::uint16_t clientId, const std::string& nickname);
    bool UpdateMuteStates(std::uint16_t clientId,
                          TriState inputMuted,
                          TriState outputMuted,
                          TriState outputOnlyMuted);
    bool UpdateHardwareStates(std::uint16_t clientId,
                              TriState inputHardware,
                              TriState outputHardware);
    bool UpdateInputHardwareState(std::uint16_t clientId, TriState inputHardware);
    bool UpdateOutputHardwareState(std::uint16_t clientId, TriState outputHardware);
    bool UpdateRecordingState(std::uint16_t clientId, TriState isRecording);
    bool UpdateTalkStatus(std::uint16_t clientId,
                          bool isSelf,
                          bool isSpeaking,
                          bool talkingWhileDisabled);
    bool UpdateAvatarPath(std::uint16_t clientId, const std::string& avatarPath);
    void ClearAllSpeaking();

    bool Contains(std::uint16_t clientId) const;
    const MemberState* Find(std::uint16_t clientId) const;
    std::vector<MemberState> Snapshot() const;

private:
    std::unordered_map<std::uint16_t, MemberState> members_;
    std::uint64_t                                  nextJoinOrder_ = 1;
};

} // namespace ts3vo
