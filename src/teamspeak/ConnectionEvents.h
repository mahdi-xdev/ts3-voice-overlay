#pragma once

#include "core/StateStore.h"
#include "teamspeak/TeamSpeakApiAdapter.h"

#include <cstdint>

namespace ts3vo {

class ConnectionEvents {
public:
    ConnectionEvents(const TeamSpeakApiAdapter& api, StateStore& state);

    void RebuildAll();
    void RebuildConnection(std::uint64_t handlerId);

    void OnConnectStatusChanged(std::uint64_t handlerId, int newStatus, unsigned int errorNumber);
    void OnCurrentServerConnectionChanged(std::uint64_t handlerId);
    void OnServerUpdated(std::uint64_t handlerId);
    void OnServerStop(std::uint64_t handlerId);
    void OnChannelUpdated(std::uint64_t handlerId, std::uint64_t channelId);
    void OnConnectionInfo(std::uint64_t handlerId, anyID clientId);
    void RefreshSelfConnectionHealth(std::uint64_t handlerId);

private:
    const TeamSpeakApiAdapter& api_;
    StateStore&                state_;
};

} // namespace ts3vo
