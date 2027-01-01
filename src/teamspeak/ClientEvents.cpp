#include "teamspeak/ClientEvents.h"

#include <teamspeak/public_definitions.h>

namespace ts3vo {

ClientEvents::ClientEvents(const TeamSpeakApiAdapter& api, StateStore& state)
    : api_(api), state_(state) {}

void ClientEvents::RebuildCurrentChannel(std::uint64_t handlerId, anyID localClientId, std::uint64_t newChannelId) {
    if (newChannelId == 0) {
        state_.SetChannelSnapshot(handlerId, 0, {}, {});
        return;
    }

    const std::string channelName = api_.GetChannelName(handlerId, newChannelId);
    const auto clientIds = api_.GetChannelClientIds(handlerId, newChannelId);

    std::vector<MemberState> members;
    members.reserve(clientIds.size());
    for (anyID cid : clientIds) {
        members.push_back(api_.BuildMemberState(handlerId, cid, localClientId));
    }
    state_.SetChannelSnapshot(handlerId, newChannelId, channelName, members);
}

void ClientEvents::OnClientChannelChanged(std::uint64_t handlerId,
                                          anyID clientId,
                                          std::uint64_t /*oldChannelId*/,
                                          std::uint64_t newChannelId,
                                          int visibility) {
    std::uint16_t localClientId = 0;
    std::uint64_t myChannelId   = 0;
    if (!state_.GetConnectionContext(handlerId, localClientId, myChannelId)) {
        // Connection snapshot may not be initialized yet.
        const auto localOpt = api_.GetLocalClientId(handlerId);
        if (!localOpt) {
            return;
        }
        if (clientId == *localOpt) {
            std::string serverName;
            std::uint16_t myId = 0;
            std::uint64_t chId = 0;
            std::string chName;
            std::vector<MemberState> members;
            if (api_.BuildConnectionSnapshot(handlerId, serverName, myId, chId, chName, members)) {
                state_.SetConnectionEstablished(handlerId, serverName, myId, chId, chName, members);
            }
        }
        return;
    }

    if (clientId == localClientId) {
        // Local user switched channel or left server: rebuild snapshot (preserves order if same channel).
        RebuildCurrentChannel(handlerId, localClientId, newChannelId);
        return;
    }

    if (visibility != LEAVE_VISIBILITY && newChannelId == myChannelId && myChannelId != 0) {
        state_.UpsertChannelMember(handlerId, api_.BuildMemberState(handlerId, clientId, localClientId));
        return;
    }

    if (state_.IsMemberInCurrentChannel(handlerId, clientId)) {
        state_.RemoveChannelMember(handlerId, clientId);
    }
}

void ClientEvents::OnUpdateClient(std::uint64_t handlerId, anyID clientId) {
    std::uint16_t localClientId = 0;
    std::uint64_t myChannelId   = 0;
    if (!state_.GetConnectionContext(handlerId, localClientId, myChannelId)) {
        return;
    }
    if (clientId != localClientId && !state_.IsMemberInCurrentChannel(handlerId, clientId)) {
        return;
    }

    const bool isSelf = (clientId == localClientId);
    const std::string nickname = api_.GetClientNickname(handlerId, clientId, isSelf);
    if (!nickname.empty()) {
        state_.UpdateMemberNickname(handlerId, clientId, nickname);
    }

    // Query documented public mute, hardware, and recording properties; unavailable values remain TriState::Unknown.
    const TriState inMuted   = api_.GetClientIntTriState(handlerId, clientId, isSelf, CLIENT_INPUT_MUTED);
    const TriState outMuted  = api_.GetClientIntTriState(handlerId, clientId, isSelf, CLIENT_OUTPUT_MUTED);
    const TriState outOnly   = api_.GetClientIntTriState(handlerId, clientId, isSelf, CLIENT_OUTPUTONLY_MUTED);
    const TriState inHw      = api_.GetClientIntTriState(handlerId, clientId, isSelf, CLIENT_INPUT_HARDWARE);
    const TriState outHw     = api_.GetClientIntTriState(handlerId, clientId, isSelf, CLIENT_OUTPUT_HARDWARE);
    const TriState recording = api_.GetClientIntTriState(handlerId, clientId, isSelf, CLIENT_IS_RECORDING);
    state_.UpdateMemberMutes(handlerId, clientId, inMuted, outMuted, outOnly);
    state_.UpdateMemberHardware(handlerId, clientId, inHw, outHw);
    state_.UpdateMemberRecording(handlerId, clientId, recording);
}

void ClientEvents::OnClientSelfVariableUpdate(std::uint64_t handlerId, int flag, const char* newValue) {
    switch (flag) {
        case CLIENT_NICKNAME:
        case CLIENT_INPUT_MUTED:
        case CLIENT_OUTPUT_MUTED:
        case CLIENT_OUTPUTONLY_MUTED:
        case CLIENT_INPUT_HARDWARE:
        case CLIENT_OUTPUT_HARDWARE:
        case CLIENT_INPUT_DEACTIVATED:
        case CLIENT_FLAG_TALKING:
        case CLIENT_IS_RECORDING:
            break;
        default:
            return;
    }

    std::uint16_t localClientId = 0;
    std::uint64_t myChannelId   = 0;
    if (!state_.GetConnectionContext(handlerId, localClientId, myChannelId)) {
        return;
    }

    if (flag == CLIENT_FLAG_TALKING) {
        bool whileDisabled = false;
        const bool speaking = api_.QueryClientTalking(handlerId, localClientId, true, whileDisabled);
        state_.UpdateMemberTalkStatus(handlerId, localClientId, speaking, whileDisabled);
        return;
    }

    const std::string nickname = api_.GetClientNickname(handlerId, localClientId, true);
    if (!nickname.empty()) {
        state_.UpdateMemberNickname(handlerId, localClientId, nickname);
    }

    // Query authoritative local self-variables ONLY here (never fall back to the stale pre-round-trip
    // server cache during a local self-variable callback, otherwise a subsequent self event before the
    // server echo arrives would revert an earlier immediate newValue update on a sibling flag).
    const TriState inMuted  = api_.GetSelfIntTriState(handlerId, CLIENT_INPUT_MUTED);
    const TriState outMuted = api_.GetSelfIntTriState(handlerId, CLIENT_OUTPUT_MUTED);
    const TriState outOnly  = api_.GetSelfIntTriState(handlerId, CLIENT_OUTPUTONLY_MUTED);
    if (inMuted != TriState::Unknown && outMuted != TriState::Unknown && outOnly != TriState::Unknown) {
        state_.UpdateMemberMutes(handlerId, localClientId, inMuted, outMuted, outOnly);
    }

    const TriState inHw = api_.GetSelfIntTriState(handlerId, CLIENT_INPUT_HARDWARE);
    if (inHw != TriState::Unknown) {
        state_.UpdateMemberInputHardware(handlerId, localClientId, inHw);
    }

    const TriState outHw = api_.GetSelfIntTriState(handlerId, CLIENT_OUTPUT_HARDWARE);
    if (outHw != TriState::Unknown) {
        state_.UpdateMemberOutputHardware(handlerId, localClientId, outHw);
    }

    const TriState recording = api_.GetSelfIntTriState(handlerId, CLIENT_IS_RECORDING);
    if (recording != TriState::Unknown) {
        state_.UpdateMemberRecording(handlerId, localClientId, recording);
    }

    // If the SDK delivered an immediate "0"/"1" newValue before internal/server caches catch up,
    // apply it directly so recording & unplugged-hardware indicators react with zero lag.
    if (newValue && (newValue[0] == '0' || newValue[0] == '1') && newValue[1] == '\0') {
        const TriState immediate = (newValue[0] == '1') ? TriState::True : TriState::False;
        if (flag == CLIENT_IS_RECORDING) {
            state_.UpdateMemberRecording(handlerId, localClientId, immediate);
        } else if (flag == CLIENT_INPUT_HARDWARE) {
            state_.UpdateMemberInputHardware(handlerId, localClientId, immediate);
        } else if (flag == CLIENT_OUTPUT_HARDWARE) {
            state_.UpdateMemberOutputHardware(handlerId, localClientId, immediate);
        }
    }
}

void ClientEvents::OnClientDisplayNameChanged(std::uint64_t handlerId, anyID clientId, const char* displayName) {
    if (!state_.IsMemberInCurrentChannel(handlerId, clientId)) {
        return;
    }
    if (displayName && displayName[0] != '\0') {
        state_.UpdateMemberNickname(handlerId, clientId, std::string(displayName));
    } else {
        const std::string fallback = api_.GetClientNickname(handlerId, clientId);
        if (!fallback.empty()) {
            state_.UpdateMemberNickname(handlerId, clientId, fallback);
        }
    }
}

void ClientEvents::OnChannelSubscribed(std::uint64_t handlerId, std::uint64_t channelId) {
    if (channelId == 0) {
        return;
    }
    std::uint16_t localClientId = 0;
    std::uint64_t myChannelId   = 0;
    if (!state_.GetConnectionContext(handlerId, localClientId, myChannelId) || myChannelId != channelId) {
        return;
    }
    RebuildCurrentChannel(handlerId, localClientId, myChannelId);
}

} // namespace ts3vo
