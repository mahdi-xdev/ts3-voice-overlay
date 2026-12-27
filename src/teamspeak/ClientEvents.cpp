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

    // Query documented public mute and recording properties; unavailable values remain TriState::Unknown.
    const TriState inMuted   = api_.GetClientIntTriState(handlerId, clientId, isSelf, CLIENT_INPUT_MUTED);
    const TriState outMuted  = api_.GetClientIntTriState(handlerId, clientId, isSelf, CLIENT_OUTPUT_MUTED);
    const TriState outOnly   = api_.GetClientIntTriState(handlerId, clientId, isSelf, CLIENT_OUTPUTONLY_MUTED);
    const TriState recording = api_.GetClientIntTriState(handlerId, clientId, isSelf, CLIENT_IS_RECORDING);
    state_.UpdateMemberMutes(handlerId, clientId, inMuted, outMuted, outOnly);
    state_.UpdateMemberRecording(handlerId, clientId, recording);
}

void ClientEvents::OnClientSelfVariableUpdate(std::uint64_t handlerId, int flag, const char* newValue) {
    switch (flag) {
        case CLIENT_NICKNAME:
        case CLIENT_INPUT_MUTED:
        case CLIENT_OUTPUT_MUTED:
        case CLIENT_OUTPUTONLY_MUTED:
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

    OnUpdateClient(handlerId, localClientId);

    // If the SDK delivered an immediate newValue for CLIENT_IS_RECORDING before the server echoed
    // back to the visible client cache, apply it directly so the privacy dot reacts with zero lag.
    if (flag == CLIENT_IS_RECORDING && newValue) {
        if (newValue[0] == '1' && newValue[1] == '\0') {
            state_.UpdateMemberRecording(handlerId, localClientId, TriState::True);
        } else if (newValue[0] == '0' && newValue[1] == '\0') {
            state_.UpdateMemberRecording(handlerId, localClientId, TriState::False);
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
