#include "core/ConnectionStateManager.h"

namespace ts3vo {

ConnectionState& ConnectionStateManager::GetOrCreate(std::uint64_t handlerId) {
    auto& state = connections_[handlerId];
    state.handlerId = handlerId;
    return state;
}

ConnectionState* ConnectionStateManager::Find(std::uint64_t handlerId) {
    auto it = connections_.find(handlerId);
    return (it == connections_.end()) ? nullptr : &it->second;
}

const ConnectionState* ConnectionStateManager::Find(std::uint64_t handlerId) const {
    auto it = connections_.find(handlerId);
    return (it == connections_.end()) ? nullptr : &it->second;
}

void ConnectionStateManager::Remove(std::uint64_t handlerId) {
    // Erase the connection snapshot, but preserve currentTabHandlerId_ and pinnedHandlerId_:
    // disconnecting inside an open TeamSpeak tab does NOT change the active tab ID, and
    // TeamSpeak will not re-fire ts3plugin_currentServerConnectionChanged when reconnecting
    // in that same tab. SelectActiveHandler() already requires conn->connected == true.
    connections_.erase(handlerId);
}

void ConnectionStateManager::ClearAll() {
    connections_.clear();
    currentTabHandlerId_ = 0;
    pinnedHandlerId_     = 0;
}

void ConnectionStateManager::SetCurrentTabHandler(std::uint64_t handlerId) {
    currentTabHandlerId_ = handlerId;
}

void ConnectionStateManager::SetPinnedHandler(std::uint64_t handlerId) {
    pinnedHandlerId_ = handlerId;
}

std::uint64_t ConnectionStateManager::SelectActiveHandler() const {
    // Deterministic policy:
    // 1. User-pinned handler if connected.
    if (pinnedHandlerId_ != 0) {
        if (const auto* conn = Find(pinnedHandlerId_); conn && conn->connected) {
            return pinnedHandlerId_;
        }
    }
    // 2. Active TeamSpeak tab handler if connected.
    if (currentTabHandlerId_ != 0) {
        if (const auto* conn = Find(currentTabHandlerId_); conn && conn->connected) {
            return currentTabHandlerId_;
        }
    }
    // 3. Lowest connected serverConnectionHandlerID (std::map is ordered).
    for (const auto& [id, conn] : connections_) {
        if (conn.connected) {
            return id;
        }
    }
    // 4. Fallback to current tab handler (shows disconnected status if desired).
    return currentTabHandlerId_;
}

std::vector<ConnectionOption> ConnectionStateManager::ListConnections() const {
    std::vector<ConnectionOption> result;
    result.reserve(connections_.size());
    for (const auto& [id, conn] : connections_) {
        if (!conn.connected) {
            continue;
        }
        result.push_back(ConnectionOption{ id, conn.serverName, conn.connected });
    }
    return result;
}

void ConnectionStateManager::ResetChannel(std::uint64_t handlerId,
                                          std::uint64_t newChannelId,
                                          const std::string& channelName) {
    auto& state = GetOrCreate(handlerId);
    state.channelId   = newChannelId;
    state.channelName = channelName;
    state.members.Clear();
}

} // namespace ts3vo
