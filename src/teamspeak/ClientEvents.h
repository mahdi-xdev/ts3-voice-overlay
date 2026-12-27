#pragma once

#include "core/StateStore.h"
#include "teamspeak/TeamSpeakApiAdapter.h"

#include <cstdint>

namespace ts3vo {

class ClientEvents {
public:
    ClientEvents(const TeamSpeakApiAdapter& api, StateStore& state);

    void OnClientChannelChanged(std::uint64_t handlerId,
                                anyID clientId,
                                std::uint64_t oldChannelId,
                                std::uint64_t newChannelId,
                                int visibility = -1);
    void OnUpdateClient(std::uint64_t handlerId, anyID clientId);
    void OnClientSelfVariableUpdate(std::uint64_t handlerId, int flag, const char* newValue = nullptr);
    void OnClientDisplayNameChanged(std::uint64_t handlerId, anyID clientId, const char* displayName);
    void OnChannelSubscribed(std::uint64_t handlerId, std::uint64_t channelId);

private:
    void RebuildCurrentChannel(std::uint64_t handlerId, anyID localClientId, std::uint64_t newChannelId);

    const TeamSpeakApiAdapter& api_;
    StateStore&                state_;
};

} // namespace ts3vo
