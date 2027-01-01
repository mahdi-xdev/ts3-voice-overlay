#include "core/ChannelMemberManager.h"

namespace ts3vo {

void ChannelMemberManager::Clear() {
    members_.clear();
    nextJoinOrder_ = 1;
}

void ChannelMemberManager::AdvanceJoinOrderPast(std::uint64_t order) {
    if (order >= nextJoinOrder_) {
        nextJoinOrder_ = order + 1;
    }
}

void ChannelMemberManager::UpsertMember(const MemberState& member) {
    auto it = members_.find(member.clientId);
    if (it == members_.end()) {
        MemberState copy = member;
        if (copy.joinOrder == 0) {
            copy.joinOrder = nextJoinOrder_++;
        } else if (copy.joinOrder >= nextJoinOrder_) {
            nextJoinOrder_ = copy.joinOrder + 1;
        }
        // Strictly enforce local-only semantics for talkingWhileDisabled.
        if (!copy.isSelf) {
            copy.talkingWhileDisabled = false;
        }
        members_.emplace(copy.clientId, std::move(copy));
    } else {
        MemberState& existing = it->second;
        const std::uint64_t preservedOrder = existing.joinOrder;
        existing = member;
        existing.joinOrder = preservedOrder;
        if (existing.joinOrder >= nextJoinOrder_) {
            nextJoinOrder_ = existing.joinOrder + 1;
        }
        if (!existing.isSelf) {
            existing.talkingWhileDisabled = false;
        }
    }
}

bool ChannelMemberManager::RemoveMember(std::uint16_t clientId) {
    return members_.erase(clientId) > 0;
}

bool ChannelMemberManager::UpdateNickname(std::uint16_t clientId, const std::string& nickname) {
    auto it = members_.find(clientId);
    if (it == members_.end() || it->second.nickname == nickname) {
        return false;
    }
    it->second.nickname = nickname;
    return true;
}

bool ChannelMemberManager::UpdateMuteStates(std::uint16_t clientId,
                                            TriState inputMuted,
                                            TriState outputMuted,
                                            TriState outputOnlyMuted) {
    auto it = members_.find(clientId);
    if (it == members_.end()) {
        return false;
    }
    MemberState& m = it->second;
    if (m.inputMuted == inputMuted &&
        m.outputMuted == outputMuted &&
        m.outputOnlyMuted == outputOnlyMuted) {
        return false;
    }
    m.inputMuted      = inputMuted;
    m.outputMuted     = outputMuted;
    m.outputOnlyMuted = outputOnlyMuted;
    return true;
}

bool ChannelMemberManager::UpdateHardwareStates(std::uint16_t clientId,
                                                TriState inputHardware,
                                                TriState outputHardware) {
    auto it = members_.find(clientId);
    if (it == members_.end()) {
        return false;
    }
    MemberState& m = it->second;
    if (m.inputHardware == inputHardware && m.outputHardware == outputHardware) {
        return false;
    }
    m.inputHardware  = inputHardware;
    m.outputHardware = outputHardware;
    return true;
}

bool ChannelMemberManager::UpdateInputHardwareState(std::uint16_t clientId, TriState inputHardware) {
    auto it = members_.find(clientId);
    if (it == members_.end() || it->second.inputHardware == inputHardware) {
        return false;
    }
    it->second.inputHardware = inputHardware;
    return true;
}

bool ChannelMemberManager::UpdateOutputHardwareState(std::uint16_t clientId, TriState outputHardware) {
    auto it = members_.find(clientId);
    if (it == members_.end() || it->second.outputHardware == outputHardware) {
        return false;
    }
    it->second.outputHardware = outputHardware;
    return true;
}

bool ChannelMemberManager::UpdateRecordingState(std::uint16_t clientId, TriState isRecording) {
    auto it = members_.find(clientId);
    if (it == members_.end() || it->second.isRecording == isRecording) {
        return false;
    }
    it->second.isRecording = isRecording;
    return true;
}

bool ChannelMemberManager::UpdateTalkStatus(std::uint16_t clientId,
                                            bool isSelf,
                                            bool isSpeaking,
                                            bool talkingWhileDisabled) {
    auto it = members_.find(clientId);
    if (it == members_.end()) {
        return false;
    }
    MemberState& m = it->second;
    const bool safeWhileDisabled = isSelf ? talkingWhileDisabled : false;
    if (m.isSpeaking == isSpeaking && m.talkingWhileDisabled == safeWhileDisabled) {
        return false;
    }
    m.isSpeaking           = isSpeaking;
    m.talkingWhileDisabled = safeWhileDisabled;
    return true;
}

bool ChannelMemberManager::UpdateAvatarPath(std::uint16_t clientId, const std::string& avatarPath) {
    auto it = members_.find(clientId);
    if (it == members_.end() || it->second.avatarPath == avatarPath) {
        return false;
    }
    it->second.avatarPath = avatarPath;
    return true;
}

void ChannelMemberManager::ClearAllSpeaking() {
    for (auto& [id, member] : members_) {
        member.isSpeaking           = false;
        member.talkingWhileDisabled = false;
    }
}

bool ChannelMemberManager::Contains(std::uint16_t clientId) const {
    return members_.find(clientId) != members_.end();
}

const MemberState* ChannelMemberManager::Find(std::uint16_t clientId) const {
    auto it = members_.find(clientId);
    return (it == members_.end()) ? nullptr : &it->second;
}

std::vector<MemberState> ChannelMemberManager::Snapshot() const {
    std::vector<MemberState> out;
    out.reserve(members_.size());
    for (const auto& [id, member] : members_) {
        out.push_back(member);
    }
    return out;
}

} // namespace ts3vo
