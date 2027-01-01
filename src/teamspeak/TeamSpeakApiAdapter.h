#pragma once

#include "common/Logger.h"
#include "core/UserState.h"

#include <teamspeak/public_definitions.h>
#include <ts3_functions.h>

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ts3vo {

class TeamSpeakApiAdapter {
public:
    void SetFunctions(const TS3Functions& funcs);
    bool IsReady() const { return ready_; }

    std::string GetClientLibVersion() const;
    std::uint64_t GetCurrentServerConnectionHandlerId() const;
    std::vector<std::uint64_t> GetServerConnectionHandlerList() const;

    bool IsConnectionEstablished(std::uint64_t handlerId) const;
    std::string GetServerName(std::uint64_t handlerId) const;
    std::optional<anyID> GetLocalClientId(std::uint64_t handlerId) const;
    std::optional<std::uint64_t> GetChannelOfClient(std::uint64_t handlerId, anyID clientId) const;
    std::string GetChannelName(std::uint64_t handlerId, std::uint64_t channelId) const;
    std::vector<anyID> GetChannelClientIds(std::uint64_t handlerId, std::uint64_t channelId) const;

    std::string GetClientNickname(std::uint64_t handlerId, anyID clientId, bool isSelf = false) const;
    TriState GetClientIntTriState(std::uint64_t handlerId, anyID clientId, bool isSelf, std::size_t flag) const;
    TriState GetSelfIntTriState(std::uint64_t handlerId, std::size_t flag) const;
    bool QueryClientTalking(std::uint64_t handlerId, anyID clientId, bool isSelf, bool& outTalkingWhileDisabled) const;
    std::string GetAvatarCachePath(std::uint64_t handlerId, anyID clientId) const;

    bool QuerySelfConnectionMetrics(std::uint64_t handlerId,
                                    anyID localClientId,
                                    bool& outHasPing,
                                    std::uint64_t& outPingMs,
                                    bool& outHasPacketLoss,
                                    double& outPacketLossPct) const;

    MemberState BuildMemberState(std::uint64_t handlerId, anyID clientId, anyID localClientId) const;
    bool BuildConnectionSnapshot(std::uint64_t handlerId,
                                 std::string& outServerName,
                                 std::uint16_t& outLocalClientId,
                                 std::uint64_t& outChannelId,
                                 std::string& outChannelName,
                                 std::vector<MemberState>& outMembers) const;

    void LogToTeamSpeak(ts3vo::LogLevel severity, const char* message, std::uint64_t handlerId = 0) const;

private:
    std::string FreeAndCopy(char* ts3String) const;

    TS3Functions              funcs_{};
    bool                      ready_ = false;
    mutable std::atomic<bool> loggedConnMetricsOnce_{ false };
};

} // namespace ts3vo
