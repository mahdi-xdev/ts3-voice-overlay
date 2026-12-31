#include "teamspeak/ConnectionEvents.h"

#include "common/Logger.h"

#include <teamspeak/public_definitions.h>

namespace ts3vo {

ConnectionEvents::ConnectionEvents(const TeamSpeakApiAdapter& api, StateStore& state)
    : api_(api), state_(state) {}

void ConnectionEvents::RebuildAll() {
    const auto activeTab = api_.GetCurrentServerConnectionHandlerId();
    state_.SetCurrentTabHandler(activeTab);

    const auto handlers = api_.GetServerConnectionHandlerList();
    for (const auto handlerId : handlers) {
        if (api_.IsConnectionEstablished(handlerId)) {
            RebuildConnection(handlerId);
        }
    }
}

void ConnectionEvents::RebuildConnection(std::uint64_t handlerId) {
    std::string              serverName;
    std::uint16_t            localClientId = 0;
    std::uint64_t            channelId     = 0;
    std::string              channelName;
    std::vector<MemberState> members;

    if (!api_.BuildConnectionSnapshot(handlerId, serverName, localClientId, channelId, channelName, members)) {
        state_.SetConnectionDisconnected(handlerId);
        return;
    }

    state_.SetConnectionEstablished(handlerId, serverName, localClientId, channelId, channelName, members);
    RefreshSelfConnectionHealth(handlerId);
    Logger::Instance().Info("Connection",
        "Connection established snapshot built (handler=" + std::to_string(handlerId) +
        ", members=" + std::to_string(members.size()) + ")");
}

void ConnectionEvents::OnConnectStatusChanged(std::uint64_t handlerId, int newStatus, unsigned int errorNumber) {
    if (newStatus == STATUS_CONNECTION_ESTABLISHED) {
        RebuildConnection(handlerId);
    } else if (newStatus == STATUS_DISCONNECTED || newStatus == STATUS_CONNECTING) {
        // Clear stale channel/speaking state immediately on disconnect or reconnect start.
        state_.SetConnectionDisconnected(handlerId);
        if (newStatus == STATUS_DISCONNECTED) {
            Logger::Instance().Info("Connection",
                "Disconnected (handler=" + std::to_string(handlerId) +
                ", err=" + std::to_string(errorNumber) + ")");
        }
    }
}

void ConnectionEvents::OnCurrentServerConnectionChanged(std::uint64_t handlerId) {
    state_.SetCurrentTabHandler(handlerId);
    if (handlerId != 0 && api_.IsConnectionEstablished(handlerId)) {
        std::uint16_t localId = 0;
        std::uint64_t chId    = 0;
        if (!state_.GetConnectionContext(handlerId, localId, chId)) {
            RebuildConnection(handlerId);
        } else {
            RefreshSelfConnectionHealth(handlerId);
        }
    }
}

void ConnectionEvents::OnServerUpdated(std::uint64_t handlerId) {
    const std::string serverName = api_.GetServerName(handlerId);
    if (!serverName.empty()) {
        state_.SetServerName(handlerId, serverName);
    }
}

void ConnectionEvents::OnServerStop(std::uint64_t handlerId) {
    state_.SetConnectionDisconnected(handlerId);
    Logger::Instance().Info("Connection", "Server stopped (handler=" + std::to_string(handlerId) + ")");
}

void ConnectionEvents::OnChannelUpdated(std::uint64_t handlerId, std::uint64_t channelId) {
    std::uint16_t localId = 0;
    std::uint64_t myChId  = 0;
    if (!state_.GetConnectionContext(handlerId, localId, myChId) || myChId != channelId) {
        return;
    }
    const std::string name = api_.GetChannelName(handlerId, channelId);
    if (!name.empty()) {
        state_.SetChannelName(handlerId, channelId, name);
    }
}

void ConnectionEvents::OnConnectionInfo(std::uint64_t handlerId, anyID clientId) {
    std::uint16_t localId = 0;
    std::uint64_t myChId  = 0;
    if (!state_.GetConnectionContext(handlerId, localId, myChId) || localId == 0 || clientId != localId) {
        return;
    }
    RefreshSelfConnectionHealth(handlerId);
}

void ConnectionEvents::RefreshSelfConnectionHealth(std::uint64_t handlerId) {
    std::uint16_t localId = 0;
    std::uint64_t myChId  = 0;
    if (!state_.GetConnectionContext(handlerId, localId, myChId) || localId == 0) {
        return;
    }
    if (!api_.IsConnectionEstablished(handlerId)) {
        return;
    }

    bool hasPing       = false;
    std::uint64_t ping = 0;
    bool hasLoss       = false;
    double lossPct     = 0.0;
    api_.QuerySelfConnectionMetrics(handlerId, localId, hasPing, ping, hasLoss, lossPct);
    // Always forward result (even if unavailable -> Unknown) so stale warnings clear if metrics become unavailable.
    state_.UpdateConnectionHealth(handlerId, hasPing, ping, hasLoss, lossPct);
}

} // namespace ts3vo
