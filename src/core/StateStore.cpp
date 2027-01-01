#include "core/StateStore.h"

#include <cmath>

namespace ts3vo {

void StateStore::SetNotifyCallback(NotifyCallback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    notifyCallback_ = std::move(callback);
}

void StateStore::SetSortSpeakingFirst(bool enabled) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (sortSpeakingFirst_ == enabled) {
            return;
        }
        sortSpeakingFirst_ = enabled;
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::SetConnectionHealthThresholds(const ConnectionHealthThresholds& thresholds) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        healthThresholds_ = thresholds;
        bool activeAlertChanged = false;
        const std::uint64_t activeId = manager_.SelectActiveHandler();
        for (auto& [id, conn] : manager_.MutableConnections()) {
            if (!conn.connected) {
                continue;
            }
            const auto prev = conn.connectionHealth;
            const auto next = EvaluateConnectionHealth(
                prev.hasPing, prev.pingMs, prev.hasPacketLoss, prev.packetLossPct, healthThresholds_);
            conn.connectionHealth = next;

            if (id == activeId) {
                const bool wasAlert = prev.IsAlert();
                const bool isAlert  = next.IsAlert();
                const std::wstring prevText = wasAlert ? FormatConnectionAlertText(prev) : std::wstring();
                const std::wstring nextText = isAlert  ? FormatConnectionAlertText(next) : std::wstring();
                if (wasAlert != isAlert || prevText != nextText ||
                    (isAlert && (prev.level != next.level ||
                                 prev.pingWarning != next.pingWarning || prev.pingCritical != next.pingCritical ||
                                 prev.lossWarning != next.lossWarning || prev.lossCritical != next.lossCritical))) {
                    activeAlertChanged = true;
                }
            }
        }
        RebuildSnapshotLocked();
        if (activeAlertChanged) {
            cb = notifyCallback_;
        }
    }
    FireNotify(cb);
}

void StateStore::SetCurrentTabHandler(std::uint64_t handlerId) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        manager_.SetCurrentTabHandler(handlerId);
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::SetPinnedHandler(std::uint64_t handlerId) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        manager_.SetPinnedHandler(handlerId);
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::SetConnectionEstablished(std::uint64_t handlerId,
                                          const std::string& serverName,
                                          std::uint16_t localClientId,
                                          std::uint64_t channelId,
                                          const std::string& channelName,
                                          const std::vector<MemberState>& members) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto& conn         = manager_.GetOrCreate(handlerId);
        conn.connected     = true;
        conn.serverName    = serverName;
        conn.localClientId = localClientId;
        conn.channelId     = channelId;
        conn.channelName   = channelName;
        conn.members.Clear();
        for (const auto& m : members) {
            MemberState copy = m;
            copy.isSelf = (copy.clientId == localClientId);
            conn.members.UpsertMember(copy);
        }
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::SetConnectionDisconnected(std::uint64_t handlerId) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        manager_.Remove(handlerId);
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::SetServerName(std::uint64_t handlerId, const std::string& serverName) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || conn->serverName == serverName) {
            return;
        }
        conn->serverName = serverName;
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::SetChannelSnapshot(std::uint64_t handlerId,
                                    std::uint64_t channelId,
                                    const std::string& channelName,
                                    const std::vector<MemberState>& members) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || !conn->connected) {
            return;
        }
        const bool sameChannel = (conn->channelId == channelId && channelId != 0);
        conn->channelId   = channelId;
        conn->channelName = channelName;

        if (!sameChannel) {
            conn->members.Clear();
            for (const auto& m : members) {
                MemberState copy = m;
                copy.isSelf = (copy.clientId == conn->localClientId);
                conn->members.UpsertMember(copy);
            }
        } else {
            // Same channel refresh (e.g. subscription event): preserve joinOrder for still-present members
            // and advance nextJoinOrder_ past all existing orders so newly discovered joiners append cleanly.
            ChannelMemberManager refreshed;
            for (const auto& prev : conn->members.Snapshot()) {
                refreshed.AdvanceJoinOrderPast(prev.joinOrder);
            }
            for (const auto& m : members) {
                MemberState copy = m;
                copy.isSelf = (copy.clientId == conn->localClientId);
                if (const auto* prev = conn->members.Find(copy.clientId)) {
                    copy.joinOrder = prev->joinOrder;
                }
                refreshed.UpsertMember(copy);
            }
            conn->members = std::move(refreshed);
        }
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::SetChannelName(std::uint64_t handlerId, std::uint64_t channelId, const std::string& channelName) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || conn->channelId != channelId || conn->channelName == channelName) {
            return;
        }
        conn->channelName = channelName;
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::UpsertChannelMember(std::uint64_t handlerId, const MemberState& member) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || !conn->connected || conn->channelId == 0) {
            return;
        }
        MemberState copy = member;
        copy.isSelf = (copy.clientId == conn->localClientId);
        conn->members.UpsertMember(copy);
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::RemoveChannelMember(std::uint64_t handlerId, std::uint16_t clientId) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || !conn->members.RemoveMember(clientId)) {
            return;
        }
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::UpdateMemberNickname(std::uint64_t handlerId, std::uint16_t clientId, const std::string& nickname) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || !conn->members.UpdateNickname(clientId, nickname)) {
            return;
        }
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::UpdateMemberMutes(std::uint64_t handlerId,
                                   std::uint16_t clientId,
                                   TriState inputMuted,
                                   TriState outputMuted,
                                   TriState outputOnlyMuted) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || !conn->members.UpdateMuteStates(clientId, inputMuted, outputMuted, outputOnlyMuted)) {
            return;
        }
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::UpdateMemberHardware(std::uint64_t handlerId,
                                      std::uint16_t clientId,
                                      TriState inputHardware,
                                      TriState outputHardware) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || !conn->members.UpdateHardwareStates(clientId, inputHardware, outputHardware)) {
            return;
        }
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::UpdateMemberInputHardware(std::uint64_t handlerId,
                                           std::uint16_t clientId,
                                           TriState inputHardware) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || !conn->members.UpdateInputHardwareState(clientId, inputHardware)) {
            return;
        }
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::UpdateMemberOutputHardware(std::uint64_t handlerId,
                                            std::uint16_t clientId,
                                            TriState outputHardware) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || !conn->members.UpdateOutputHardwareState(clientId, outputHardware)) {
            return;
        }
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::UpdateMemberRecording(std::uint64_t handlerId,
                                       std::uint16_t clientId,
                                       TriState isRecording) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || !conn->members.UpdateRecordingState(clientId, isRecording)) {
            return;
        }
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::UpdateMemberTalkStatus(std::uint64_t handlerId,
                                        std::uint16_t clientId,
                                        bool isSpeaking,
                                        bool talkingWhileDisabled) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn) {
            return;
        }
        const bool isSelf = (clientId == conn->localClientId);
        if (!conn->members.UpdateTalkStatus(clientId, isSelf, isSpeaking, talkingWhileDisabled)) {
            return;
        }
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::UpdateMemberAvatar(std::uint64_t handlerId, std::uint16_t clientId, const std::string& avatarPath) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || !conn->members.UpdateAvatarPath(clientId, avatarPath)) {
            return;
        }
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::UpdateConnectionHealth(std::uint64_t handlerId,
                                        bool hasPing,
                                        std::uint64_t pingMs,
                                        bool hasPacketLoss,
                                        double packetLossPct) {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto* conn = manager_.Find(handlerId);
        if (!conn || !conn->connected) {
            return;
        }

        const ConnectionHealth prev = conn->connectionHealth;
        const ConnectionHealth next = EvaluateConnectionHealth(
            hasPing, pingMs, hasPacketLoss, packetLossPct, healthThresholds_);

        const bool wasAlert = prev.IsAlert();
        const bool isAlert  = next.IsAlert();
        const bool alertChanged = (wasAlert != isAlert) ||
                                  (isAlert && (prev.level != next.level ||
                                               prev.lossWarning != next.lossWarning ||
                                               prev.lossCritical != next.lossCritical ||
                                               prev.pingWarning != next.pingWarning ||
                                               prev.pingCritical != next.pingCritical));

        const std::wstring prevText = wasAlert ? FormatConnectionAlertText(prev) : std::wstring();
        const std::wstring nextText = isAlert  ? FormatConnectionAlertText(next) : std::wstring();

        // Store latest sanitized metrics quietly; only rebuild & notify UI on alert transitions
        // or when the visible warning text actually changes (0% idle churn when connection is healthy).
        conn->connectionHealth = next;
        if (!alertChanged && prevText == nextText) {
            return;
        }

        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

void StateStore::ClearAll() {
    NotifyCallback cb;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        manager_.ClearAll();
        RebuildSnapshotLocked();
        cb = notifyCallback_;
    }
    FireNotify(cb);
}

bool StateStore::IsMemberInCurrentChannel(std::uint64_t handlerId, std::uint16_t clientId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto* conn = manager_.Find(handlerId);
    return conn && conn->connected && conn->members.Contains(clientId);
}

bool StateStore::GetConnectionContext(std::uint64_t handlerId,
                                      std::uint16_t& outLocalClientId,
                                      std::uint64_t& outChannelId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto* conn = manager_.Find(handlerId);
    if (!conn || !conn->connected) {
        outLocalClientId = 0;
        outChannelId     = 0;
        return false;
    }
    outLocalClientId = conn->localClientId;
    outChannelId     = conn->channelId;
    return true;
}

std::uint64_t StateStore::GetActiveConnectionContext(std::uint16_t& outLocalClientId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::uint64_t activeId = manager_.SelectActiveHandler();
    const auto* conn = manager_.Find(activeId);
    if (!conn || !conn->connected || conn->localClientId == 0) {
        outLocalClientId = 0;
        return 0;
    }
    outLocalClientId = conn->localClientId;
    return activeId;
}

std::vector<std::pair<std::uint64_t, std::uint16_t>> StateStore::GetConnectedSelfTargets() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::pair<std::uint64_t, std::uint16_t>> targets;
    for (const auto& opt : manager_.ListConnections()) {
        if (const auto* conn = manager_.Find(opt.handlerId); conn && conn->connected && conn->localClientId != 0) {
            targets.emplace_back(opt.handlerId, conn->localClientId);
        }
    }
    return targets;
}

OverlaySnapshot StateStore::GetSnapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_;
}

void StateStore::RebuildSnapshotLocked() {
    OverlaySnapshot next;
    next.generation      = snapshot_.generation + 1;
    next.activeHandlerId = manager_.SelectActiveHandler();
    next.connections     = manager_.ListConnections();

    if (const auto* conn = manager_.Find(next.activeHandlerId); conn && conn->connected) {
        next.connected     = true;
        next.inChannel     = (conn->channelId != 0);
        next.serverName    = conn->serverName;
        next.channelId     = conn->channelId;
        next.channelName   = conn->channelName;
        next.localClientId    = conn->localClientId;
        next.connectionHealth = conn->connectionHealth;
        next.members          = SortChannelMembers(conn->members.Snapshot(), sortSpeakingFirst_);
        for (const auto& m : next.members) {
            if (m.isSpeaking || m.talkingWhileDisabled) {
                next.hasSpeakingMember = true;
            }
            if (m.isRecording == TriState::True) {
                next.hasRecordingMember = true;
            }
            if (next.hasSpeakingMember && next.hasRecordingMember) {
                break;
            }
        }
    }

    snapshot_ = std::move(next);
}

void StateStore::FireNotify(const NotifyCallback& cb) {
    if (cb) {
        cb();
    }
}

} // namespace ts3vo
