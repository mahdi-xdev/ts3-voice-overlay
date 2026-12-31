#pragma once

#include "core/ChannelMemberManager.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace ts3vo {

struct ConnectionState {
    std::uint64_t        handlerId    = 0;
    bool                 connected    = false;
    std::string          serverName;
    std::uint16_t        localClientId = 0;
    std::uint64_t        channelId    = 0;
    std::string          channelName;
    ChannelMemberManager members;
    ConnectionHealth     connectionHealth;
};

class ConnectionStateManager {
public:
    ConnectionState& GetOrCreate(std::uint64_t handlerId);
    ConnectionState* Find(std::uint64_t handlerId);
    const ConnectionState* Find(std::uint64_t handlerId) const;

    void Remove(std::uint64_t handlerId);
    void ClearAll();

    void SetCurrentTabHandler(std::uint64_t handlerId);
    void SetPinnedHandler(std::uint64_t handlerId); // 0 = follow current tab deterministically

    std::uint64_t SelectActiveHandler() const;
    std::vector<ConnectionOption> ListConnections() const;
    std::map<std::uint64_t, ConnectionState>& MutableConnections() { return connections_; }

    // Clears talking state across all members of a connection (e.g. on channel change/reset)
    void ResetChannel(std::uint64_t handlerId, std::uint64_t newChannelId, const std::string& channelName);

private:
    std::map<std::uint64_t, ConnectionState> connections_;
    std::uint64_t                            currentTabHandlerId_ = 0;
    std::uint64_t                            pinnedHandlerId_     = 0;
};

} // namespace ts3vo
