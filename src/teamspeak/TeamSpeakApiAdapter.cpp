#include "teamspeak/TeamSpeakApiAdapter.h"

#include "common/Logger.h"

#include <teamspeak/public_errors.h>
#include <teamspeak/public_errors_rare.h>

#include <cmath>
#include <cstring>

namespace ts3vo {

void TeamSpeakApiAdapter::SetFunctions(const TS3Functions& funcs) {
    funcs_ = funcs;
    ready_ = (funcs_.freeMemory != nullptr &&
              funcs_.getClientID != nullptr &&
              funcs_.getChannelOfClient != nullptr &&
              funcs_.getChannelClientList != nullptr &&
              funcs_.getClientVariableAsInt != nullptr &&
              funcs_.getClientVariableAsString != nullptr &&
              funcs_.getChannelVariableAsString != nullptr &&
              funcs_.getServerVariableAsString != nullptr &&
              funcs_.getConnectionStatus != nullptr);
}

std::string TeamSpeakApiAdapter::FreeAndCopy(char* ts3String) const {
    if (!ts3String) {
        return {};
    }
    std::string copy(ts3String);
    if (funcs_.freeMemory) {
        funcs_.freeMemory(ts3String);
    }
    return copy;
}

std::string TeamSpeakApiAdapter::GetClientLibVersion() const {
    if (!ready_ || !funcs_.getClientLibVersion) {
        return "Unknown";
    }
    char* version = nullptr;
    if (funcs_.getClientLibVersion(&version) != ERROR_ok || !version) {
        return "Unknown";
    }
    return FreeAndCopy(version);
}

std::uint64_t TeamSpeakApiAdapter::GetCurrentServerConnectionHandlerId() const {
    if (!ready_ || !funcs_.getCurrentServerConnectionHandlerID) {
        return 0;
    }
    return funcs_.getCurrentServerConnectionHandlerID();
}

std::vector<std::uint64_t> TeamSpeakApiAdapter::GetServerConnectionHandlerList() const {
    std::vector<std::uint64_t> handlers;
    if (!ready_ || !funcs_.getServerConnectionHandlerList) {
        return handlers;
    }
    uint64* list = nullptr;
    const unsigned int err = funcs_.getServerConnectionHandlerList(&list);
    if (err != ERROR_ok || !list) {
        return handlers;
    }
    for (std::size_t i = 0; list[i] != 0; ++i) {
        handlers.push_back(list[i]);
    }
    funcs_.freeMemory(list);
    return handlers;
}

bool TeamSpeakApiAdapter::IsConnectionEstablished(std::uint64_t handlerId) const {
    if (!ready_ || handlerId == 0) {
        return false;
    }
    int status = STATUS_DISCONNECTED;
    if (funcs_.getConnectionStatus(handlerId, &status) != ERROR_ok) {
        return false;
    }
    return status == STATUS_CONNECTION_ESTABLISHED;
}

std::string TeamSpeakApiAdapter::GetServerName(std::uint64_t handlerId) const {
    if (!ready_ || handlerId == 0) {
        return {};
    }
    char* name = nullptr;
    const unsigned int err = funcs_.getServerVariableAsString(handlerId, VIRTUALSERVER_NAME, &name);
    if (err != ERROR_ok || !name) {
        return {};
    }
    return FreeAndCopy(name);
}

std::optional<anyID> TeamSpeakApiAdapter::GetLocalClientId(std::uint64_t handlerId) const {
    if (!ready_ || handlerId == 0) {
        return std::nullopt;
    }
    anyID myId = 0;
    if (funcs_.getClientID(handlerId, &myId) != ERROR_ok || myId == 0) {
        return std::nullopt;
    }
    return myId;
}

std::optional<std::uint64_t> TeamSpeakApiAdapter::GetChannelOfClient(std::uint64_t handlerId, anyID clientId) const {
    if (!ready_ || handlerId == 0 || clientId == 0) {
        return std::nullopt;
    }
    uint64 channelId = 0;
    if (funcs_.getChannelOfClient(handlerId, clientId, &channelId) != ERROR_ok || channelId == 0) {
        return std::nullopt;
    }
    return channelId;
}

std::string TeamSpeakApiAdapter::GetChannelName(std::uint64_t handlerId, std::uint64_t channelId) const {
    if (!ready_ || handlerId == 0 || channelId == 0) {
        return {};
    }
    char* name = nullptr;
    if (funcs_.getChannelVariableAsString(handlerId, channelId, CHANNEL_NAME, &name) != ERROR_ok || !name) {
        return {};
    }
    return FreeAndCopy(name);
}

std::vector<anyID> TeamSpeakApiAdapter::GetChannelClientIds(std::uint64_t handlerId, std::uint64_t channelId) const {
    std::vector<anyID> clients;
    if (!ready_ || handlerId == 0 || channelId == 0) {
        return clients;
    }
    anyID* list = nullptr;
    const unsigned int err = funcs_.getChannelClientList(handlerId, channelId, &list);
    if (err != ERROR_ok || !list) {
        if (err != ERROR_ok && err != ERROR_not_connected && err != ERROR_channel_invalid_id) {
            Logger::Instance().Warn("TS3Api",
                "getChannelClientList failed (err=" + std::to_string(err) +
                ", handler=" + std::to_string(handlerId) + ")");
        }
        return clients;
    }
    for (std::size_t i = 0; list[i] != 0; ++i) {
        clients.push_back(list[i]);
    }
    funcs_.freeMemory(list);
    return clients;
}

std::string TeamSpeakApiAdapter::GetClientNickname(std::uint64_t handlerId, anyID clientId, bool isSelf) const {
    if (!ready_ || handlerId == 0 || clientId == 0) {
        return {};
    }

    // Prefer getClientDisplayName when available so custom nicknames match the TS3 client UI.
    if (funcs_.getClientDisplayName) {
        char displayBuf[512]{};
        if (funcs_.getClientDisplayName(handlerId, clientId, displayBuf, sizeof(displayBuf)) == ERROR_ok) {
            if (displayBuf[0] != '\0') {
                return std::string(displayBuf);
            }
        }
    }

    char* nick = nullptr;
    if (isSelf && funcs_.getClientSelfVariableAsString) {
        if (funcs_.getClientSelfVariableAsString(handlerId, CLIENT_NICKNAME, &nick) == ERROR_ok && nick) {
            return FreeAndCopy(nick);
        }
    }
    if (funcs_.getClientVariableAsString(handlerId, clientId, CLIENT_NICKNAME, &nick) == ERROR_ok && nick) {
        return FreeAndCopy(nick);
    }
    return {};
}

TriState TeamSpeakApiAdapter::GetClientIntTriState(std::uint64_t handlerId,
                                                   anyID clientId,
                                                   bool isSelf,
                                                   std::size_t flag) const {
    if (!ready_ || handlerId == 0 || clientId == 0) {
        return TriState::Unknown;
    }

    int value = -1;
    unsigned int err = ERROR_undefined;
    // Prefer authoritative local self-variables first so onClientSelfVariableUpdateEvent never reads
    // stale pre-round-trip server values; fall back to visible client cache if unavailable.
    if (isSelf && funcs_.getClientSelfVariableAsInt) {
        err = funcs_.getClientSelfVariableAsInt(handlerId, flag, &value);
    }
    if (err != ERROR_ok && funcs_.getClientVariableAsInt) {
        err = funcs_.getClientVariableAsInt(handlerId, clientId, flag, &value);
    }
    if (err != ERROR_ok) {
        return TriState::Unknown;
    }
    if (value == 0) return TriState::False;
    if (value == 1) return TriState::True;
    return TriState::Unknown;
}

TriState TeamSpeakApiAdapter::GetSelfIntTriState(std::uint64_t handlerId, std::size_t flag) const {
    if (!ready_ || handlerId == 0 || !funcs_.getClientSelfVariableAsInt) {
        return TriState::Unknown;
    }
    int value = -1;
    if (funcs_.getClientSelfVariableAsInt(handlerId, flag, &value) != ERROR_ok) {
        return TriState::Unknown;
    }
    if (value == 0) return TriState::False;
    if (value == 1) return TriState::True;
    return TriState::Unknown;
}

bool TeamSpeakApiAdapter::QueryClientTalking(std::uint64_t handlerId,
                                             anyID clientId,
                                             bool isSelf,
                                             bool& outTalkingWhileDisabled) const {
    outTalkingWhileDisabled = false;
    if (!ready_ || handlerId == 0 || clientId == 0) {
        return false;
    }

    int talkFlag = STATUS_NOT_TALKING;
    unsigned int err = ERROR_undefined;
    if (isSelf && funcs_.getClientSelfVariableAsInt) {
        err = funcs_.getClientSelfVariableAsInt(handlerId, CLIENT_FLAG_TALKING, &talkFlag);
    }
    if (err != ERROR_ok && funcs_.getClientVariableAsInt) {
        err = funcs_.getClientVariableAsInt(handlerId, clientId, CLIENT_FLAG_TALKING, &talkFlag);
    }
    if (err != ERROR_ok) {
        return false;
    }
    if (talkFlag == STATUS_TALKING) {
        return true;
    }
    // STATUS_TALKING_WHILE_DISABLED is documented as valid only for the local client.
    if (isSelf && talkFlag == STATUS_TALKING_WHILE_DISABLED) {
        outTalkingWhileDisabled = true;
        return false;
    }
    return false;
}

std::string TeamSpeakApiAdapter::GetAvatarCachePath(std::uint64_t handlerId, anyID clientId) const {
    if (!ready_ || !funcs_.getAvatar || handlerId == 0 || clientId == 0) {
        return {};
    }
    char pathBuf[1024]{};
    const unsigned int err = funcs_.getAvatar(handlerId, clientId, pathBuf, sizeof(pathBuf));
    if (err == ERROR_ok) {
        // Empty string means avatar exists but has not finished downloading yet;
        // onAvatarUpdated will fire when ready.
        return std::string(pathBuf);
    }
    // ERROR_database_empty_result simply means the client has no avatar configured.
    if (err != ERROR_database_empty_result && err != ERROR_client_invalid_id && err != ERROR_not_connected) {
        Logger::Instance().Debug("TS3Api",
            "getAvatar returned err=" + std::to_string(err) +
            " for client=" + std::to_string(clientId));
    }
    return {};
}

bool TeamSpeakApiAdapter::QuerySelfConnectionMetrics(std::uint64_t handlerId,
                                                     anyID localClientId,
                                                     bool& outHasPing,
                                                     std::uint64_t& outPingMs,
                                                     bool& outHasPacketLoss,
                                                     double& outPacketLossPct) const {
    outHasPing       = false;
    outPingMs        = 0;
    outHasPacketLoss = false;
    outPacketLossPct = 0.0;

    if (!ready_ || handlerId == 0 || localClientId == 0) {
        return false;
    }
    if (!IsConnectionEstablished(handlerId)) {
        return false;
    }

    if (funcs_.getConnectionVariableAsUInt64) {
        uint64 ping = 0;
        const unsigned int err = funcs_.getConnectionVariableAsUInt64(handlerId, localClientId, CONNECTION_PING, &ping);
        if (err == ERROR_ok && ping <= 60000) {
            outHasPing = true;
            outPingMs  = ping;
        }
    }
    if (!outHasPing && funcs_.getConnectionVariableAsDouble) {
        double pingDbl = 0.0;
        const unsigned int err = funcs_.getConnectionVariableAsDouble(handlerId, localClientId, CONNECTION_PING, &pingDbl);
        if (err == ERROR_ok && std::isfinite(pingDbl) && pingDbl >= 0.0 && pingDbl <= 60000.0) {
            outHasPing = true;
            outPingMs  = static_cast<std::uint64_t>(std::llround(pingDbl));
        }
    }

    const char* lossSource = "none";
    if (funcs_.getConnectionVariableAsDouble) {
        auto queryBounded = [&](std::size_t flag, double maxRaw, double& outVal) -> bool {
            double raw = 0.0;
            const unsigned int err = funcs_.getConnectionVariableAsDouble(handlerId, localClientId, flag, &raw);
            if (err == ERROR_ok && std::isfinite(raw) && raw >= 0.0 && raw <= maxRaw) {
                outVal = raw;
                return true;
            }
            return false;
        };

        // Combine direct percentage-point metrics [0, 100] (TOTAL + 5s rolling SPEECH) with directional
        // probabilities [0, 1] * 100 (S2C / C2S TOTAL & SPEECH). Taking the maximum valid metric catches
        // both silent-channel keepalive loss and active voice-burst drops, and self-calibrates even if
        // a ClientLib build reports CONNECTION_PACKETLOSS_TOTAL as a [0, 1] ratio.
        double bestPct = 0.0;
        bool   anyLoss = false;

        double val = 0.0;
        if (queryBounded(CONNECTION_PACKETLOSS_TOTAL, 100.0, val)) {
            bestPct    = val;
            anyLoss    = true;
            lossSource = "total";
        }
        if (queryBounded(CONNECTION_PACKETLOSS_SPEECH, 100.0, val)) {
            if (!anyLoss || val > bestPct) {
                bestPct    = val;
                lossSource = "speech";
            }
            anyLoss = true;
        }

        const std::size_t probFlags[4] = {
            CONNECTION_SERVER2CLIENT_PACKETLOSS_TOTAL,
            CONNECTION_CLIENT2SERVER_PACKETLOSS_TOTAL,
            CONNECTION_SERVER2CLIENT_PACKETLOSS_SPEECH,
            CONNECTION_CLIENT2SERVER_PACKETLOSS_SPEECH
        };
        for (std::size_t flag : probFlags) {
            if (queryBounded(flag, 1.0, val)) {
                const double pct = val * 100.0;
                if (!anyLoss || pct > bestPct) {
                    bestPct    = pct;
                    lossSource = "directional_prob";
                }
                anyLoss = true;
            }
        }

        if (anyLoss) {
            outHasPacketLoss = true;
            outPacketLossPct = std::clamp(bestPct, 0.0, 100.0);
        }
    }

    if ((outHasPing || outHasPacketLoss) && !loggedConnMetricsOnce_.exchange(true)) {
        Logger::Instance().Debug("TS3Api",
            "Initial self connection sample: hasPing=" + std::to_string(outHasPing ? 1 : 0) +
            " pingMs=" + std::to_string(outPingMs) +
            " hasLoss=" + std::to_string(outHasPacketLoss ? 1 : 0) +
            " lossPct=" + std::to_string(outPacketLossPct) +
            " src=" + lossSource);
    }

    return outHasPing || outHasPacketLoss;
}

MemberState TeamSpeakApiAdapter::BuildMemberState(std::uint64_t handlerId,
                                                  anyID clientId,
                                                  anyID localClientId) const {
    MemberState member;
    member.clientId = clientId;
    member.isSelf   = (clientId == localClientId && localClientId != 0);
    member.nickname = GetClientNickname(handlerId, clientId, member.isSelf);
    if (member.nickname.empty()) {
        member.nickname = "Client #" + std::to_string(clientId);
    }

    // Never confuse CLIENT_IS_MUTED (local ignore/mute) with public input/output mute properties.
    member.inputMuted      = GetClientIntTriState(handlerId, clientId, member.isSelf, CLIENT_INPUT_MUTED);
    member.outputMuted     = GetClientIntTriState(handlerId, clientId, member.isSelf, CLIENT_OUTPUT_MUTED);
    member.outputOnlyMuted = GetClientIntTriState(handlerId, clientId, member.isSelf, CLIENT_OUTPUTONLY_MUTED);
    member.isRecording     = GetClientIntTriState(handlerId, clientId, member.isSelf, CLIENT_IS_RECORDING);
    member.inputHardware   = GetClientIntTriState(handlerId, clientId, member.isSelf, CLIENT_INPUT_HARDWARE);
    member.outputHardware  = GetClientIntTriState(handlerId, clientId, member.isSelf, CLIENT_OUTPUT_HARDWARE);

    bool whileDisabled = false;
    member.isSpeaking           = QueryClientTalking(handlerId, clientId, member.isSelf, whileDisabled);
    member.talkingWhileDisabled = member.isSelf ? whileDisabled : false;
    member.avatarPath           = GetAvatarCachePath(handlerId, clientId);
    return member;
}

bool TeamSpeakApiAdapter::BuildConnectionSnapshot(std::uint64_t handlerId,
                                                  std::string& outServerName,
                                                  std::uint16_t& outLocalClientId,
                                                  std::uint64_t& outChannelId,
                                                  std::string& outChannelName,
                                                  std::vector<MemberState>& outMembers) const {
    outServerName.clear();
    outLocalClientId = 0;
    outChannelId     = 0;
    outChannelName.clear();
    outMembers.clear();

    if (!IsConnectionEstablished(handlerId)) {
        return false;
    }

    outServerName = GetServerName(handlerId);
    const auto myIdOpt = GetLocalClientId(handlerId);
    if (!myIdOpt) {
        return false;
    }
    outLocalClientId = *myIdOpt;

    const auto channelOpt = GetChannelOfClient(handlerId, *myIdOpt);
    if (!channelOpt) {
        // Connected, but no valid channel yet.
        return true;
    }
    outChannelId   = *channelOpt;
    outChannelName = GetChannelName(handlerId, outChannelId);

    const auto clientIds = GetChannelClientIds(handlerId, outChannelId);
    outMembers.reserve(clientIds.size());
    for (anyID cid : clientIds) {
        outMembers.push_back(BuildMemberState(handlerId, cid, *myIdOpt));
    }
    return true;
}

void TeamSpeakApiAdapter::LogToTeamSpeak(ts3vo::LogLevel severity, const char* message, std::uint64_t handlerId) const {
    if (!funcs_.logMessage || !message) {
        return;
    }
    ::LogLevel tsLevel = LogLevel_INFO;
    switch (severity) {
        case ts3vo::LogLevel::Debug: tsLevel = LogLevel_DEBUG; break;
        case ts3vo::LogLevel::Info:  tsLevel = LogLevel_INFO; break;
        case ts3vo::LogLevel::Warn:  tsLevel = LogLevel_WARNING; break;
        case ts3vo::LogLevel::Error: tsLevel = LogLevel_ERROR; break;
    }
    funcs_.logMessage(message, tsLevel, "TS3VoiceOverlay", handlerId);
}

} // namespace ts3vo
