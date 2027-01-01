#include "core/StateStore.h"
#include "teamspeak/AvatarProvider.h"
#include "teamspeak/ClientEvents.h"
#include "teamspeak/ConnectionEvents.h"
#include "teamspeak/TalkEvents.h"
#include "teamspeak/TeamSpeakApiAdapter.h"

#include <teamspeak/public_definitions.h>
#include <teamspeak/public_errors.h>
#include <teamspeak/public_errors_rare.h>
#include <ts3_functions.h>

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::cerr << "FAIL at line " << __LINE__ << ": " #expr << "\n"; \
        std::exit(1); \
    } \
} while (0)

namespace {

struct MockClientVars {
    std::string nickname;
    std::string displayName;
    std::string avatarPath;
    uint64      channelId       = 0;
    int         talking         = STATUS_NOT_TALKING;
    int         inputMuted      = MUTEINPUT_NONE;
    int         outputMuted     = MUTEOUTPUT_NONE;
    int         outputOnlyMuted = MUTEOUTPUT_NONE;
    int         isRecording     = 0;
    int         inputHardware   = HARDWAREINPUT_ENABLED;
    int         outputHardware  = HARDWAREOUTPUT_ENABLED;
    bool        varsUnavailable = false;
};

struct MockConnMetrics {
    unsigned int pingErr       = ERROR_ok;
    uint64       ping          = 35;
    unsigned int pingDblErr    = ERROR_parameter_not_found;
    double       pingDbl       = 0.0;
    unsigned int totalLossErr  = ERROR_ok;
    double       totalLoss     = 0.0;
    unsigned int speechLossErr = ERROR_parameter_not_found;
    double       speechLoss    = 0.0;
    unsigned int s2cLossErr    = ERROR_parameter_not_found;
    double       s2cLoss       = 0.0;
    unsigned int c2sLossErr    = ERROR_parameter_not_found;
    double       c2sLoss       = 0.0;
};

struct MockServerHandler {
    int                          connectStatus = STATUS_DISCONNECTED;
    std::string                  serverName;
    anyID                        localClientId = 0;
    std::map<uint64, std::string> channels;
    std::map<anyID, MockClientVars> serverClients; // Simulates server-echoed visible cache
    MockConnMetrics              connMetrics;

    // Separate authoritative local self-variables (updated BEFORE server echo round-trip!)
    bool        enableSelfVars        = true;
    bool        selfRecordingSupported = true;
    bool        selfHardwareSupported  = true;
    std::string selfNickname;
    int         selfTalking           = STATUS_NOT_TALKING;
    int         selfInputMuted        = MUTEINPUT_NONE;
    int         selfOutputMuted       = MUTEOUTPUT_NONE;
    int         selfOutputOnlyMuted   = MUTEOUTPUT_NONE;
    int         selfIsRecording       = 0;
    int         selfInputHardware     = HARDWAREINPUT_ENABLED;
    int         selfOutputHardware    = HARDWAREOUTPUT_ENABLED;
};

struct MockTs3Env {
    int  allocCount       = 0;
    int  freeCount        = 0;
    int  channelListCalls = 0;
    uint64 currentHandler = 1;
    std::map<uint64, MockServerHandler> handlers;
};

MockTs3Env g_env;

char* MockDup(const std::string& s) {
    ++g_env.allocCount;
    char* p = static_cast<char*>(std::malloc(s.size() + 1));
    std::memcpy(p, s.c_str(), s.size() + 1);
    return p;
}

unsigned int MockFreeMemory(void* ptr) {
    if (ptr) {
        ++g_env.freeCount;
        std::free(ptr);
    }
    return ERROR_ok;
}

unsigned int MockGetClientLibVersion(char** result) {
    *result = MockDup("3.6.2 [UnitMock]");
    return ERROR_ok;
}

uint64 MockGetCurrentHandler() {
    return g_env.currentHandler;
}

unsigned int MockGetHandlerList(uint64** result) {
    ++g_env.allocCount;
    auto* list = static_cast<uint64*>(std::malloc(sizeof(uint64) * (g_env.handlers.size() + 1)));
    std::size_t idx = 0;
    for (const auto& [id, _] : g_env.handlers) {
        list[idx++] = id;
    }
    list[idx] = 0;
    *result = list;
    return ERROR_ok;
}

unsigned int MockGetConnStatus(uint64 scHandlerID, int* result) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end()) return ERROR_not_connected;
    *result = it->second.connectStatus;
    return ERROR_ok;
}

unsigned int MockGetServerVarStr(uint64 scHandlerID, size_t flag, char** result) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end() || it->second.connectStatus != STATUS_CONNECTION_ESTABLISHED) {
        return ERROR_not_connected;
    }
    if (flag == VIRTUALSERVER_NAME) {
        *result = MockDup(it->second.serverName);
        return ERROR_ok;
    }
    return ERROR_parameter_not_found;
}

unsigned int MockGetClientId(uint64 scHandlerID, anyID* result) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end() || it->second.localClientId == 0) return ERROR_not_connected;
    *result = it->second.localClientId;
    return ERROR_ok;
}

unsigned int MockGetChannelOfClient(uint64 scHandlerID, anyID clientID, uint64* result) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end()) return ERROR_not_connected;
    auto cit = it->second.serverClients.find(clientID);
    if (cit == it->second.serverClients.end() || cit->second.channelId == 0) return ERROR_client_invalid_id;
    *result = cit->second.channelId;
    return ERROR_ok;
}

unsigned int MockGetChannelVarStr(uint64 scHandlerID, uint64 channelID, size_t flag, char** result) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end()) return ERROR_not_connected;
    auto chit = it->second.channels.find(channelID);
    if (chit == it->second.channels.end()) return ERROR_channel_invalid_id;
    if (flag == CHANNEL_NAME) {
        *result = MockDup(chit->second);
        return ERROR_ok;
    }
    return ERROR_parameter_not_found;
}

unsigned int MockGetChannelClientList(uint64 scHandlerID, uint64 channelID, anyID** result) {
    ++g_env.channelListCalls;
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end()) return ERROR_not_connected;
    std::vector<anyID> ids;
    for (const auto& [cid, cv] : it->second.serverClients) {
        if (cv.channelId == channelID) {
            ids.push_back(cid);
        }
    }
    ++g_env.allocCount;
    auto* arr = static_cast<anyID*>(std::malloc(sizeof(anyID) * (ids.size() + 1)));
    for (std::size_t i = 0; i < ids.size(); ++i) {
        arr[i] = ids[i];
    }
    arr[ids.size()] = 0;
    *result = arr;
    return ERROR_ok;
}

unsigned int MockGetClientDisplayName(uint64 scHandlerID, anyID clientID, char* result, size_t maxLen) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end()) return ERROR_not_connected;
    auto cit = it->second.serverClients.find(clientID);
    if (cit == it->second.serverClients.end() || cit->second.displayName.empty()) {
        if (result && maxLen > 0) result[0] = '\0';
        return ERROR_parameter_not_found;
    }
    std::strncpy(result, cit->second.displayName.c_str(), maxLen - 1);
    result[maxLen - 1] = '\0';
    return ERROR_ok;
}

unsigned int MockGetClientVarStr(uint64 scHandlerID, anyID clientID, size_t flag, char** result) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end()) return ERROR_not_connected;
    auto cit = it->second.serverClients.find(clientID);
    if (cit == it->second.serverClients.end()) return ERROR_client_invalid_id;
    if (flag == CLIENT_NICKNAME) {
        *result = MockDup(cit->second.nickname);
        return ERROR_ok;
    }
    return ERROR_parameter_not_found;
}

unsigned int MockGetClientSelfVarStr(uint64 scHandlerID, size_t flag, char** result) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end() || !it->second.enableSelfVars) return ERROR_currently_not_possible;
    if (flag == CLIENT_NICKNAME && !it->second.selfNickname.empty()) {
        *result = MockDup(it->second.selfNickname);
        return ERROR_ok;
    }
    return ERROR_parameter_not_found;
}

unsigned int MockGetClientVarInt(uint64 scHandlerID, anyID clientID, size_t flag, int* result) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end()) return ERROR_not_connected;
    auto cit = it->second.serverClients.find(clientID);
    if (cit == it->second.serverClients.end() || cit->second.varsUnavailable) {
        return ERROR_currently_not_possible;
    }
    const auto& cv = cit->second;
    switch (flag) {
        case CLIENT_FLAG_TALKING:     *result = cv.talking;         return ERROR_ok;
        case CLIENT_INPUT_MUTED:      *result = cv.inputMuted;      return ERROR_ok;
        case CLIENT_OUTPUT_MUTED:     *result = cv.outputMuted;     return ERROR_ok;
        case CLIENT_OUTPUTONLY_MUTED: *result = cv.outputOnlyMuted; return ERROR_ok;
        case CLIENT_IS_RECORDING:     *result = cv.isRecording;     return ERROR_ok;
        case CLIENT_INPUT_HARDWARE:   *result = cv.inputHardware;   return ERROR_ok;
        case CLIENT_OUTPUT_HARDWARE:  *result = cv.outputHardware;  return ERROR_ok;
        default:                      return ERROR_parameter_not_found;
    }
}

unsigned int MockGetClientSelfVarInt(uint64 scHandlerID, size_t flag, int* result) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end() || !it->second.enableSelfVars) {
        return ERROR_currently_not_possible;
    }
    const auto& h = it->second;
    switch (flag) {
        case CLIENT_FLAG_TALKING:     *result = h.selfTalking;         return ERROR_ok;
        case CLIENT_INPUT_MUTED:      *result = h.selfInputMuted;      return ERROR_ok;
        case CLIENT_OUTPUT_MUTED:     *result = h.selfOutputMuted;     return ERROR_ok;
        case CLIENT_OUTPUTONLY_MUTED: *result = h.selfOutputOnlyMuted; return ERROR_ok;
        case CLIENT_INPUT_HARDWARE:
            if (!h.selfHardwareSupported) return ERROR_parameter_invalid;
            *result = h.selfInputHardware;
            return ERROR_ok;
        case CLIENT_OUTPUT_HARDWARE:
            if (!h.selfHardwareSupported) return ERROR_parameter_invalid;
            *result = h.selfOutputHardware;
            return ERROR_ok;
        case CLIENT_IS_RECORDING:
            if (!h.selfRecordingSupported) return ERROR_parameter_invalid;
            *result = h.selfIsRecording;
            return ERROR_ok;
        default:
            return ERROR_parameter_not_found;
    }
}

unsigned int MockGetAvatar(uint64 scHandlerID, anyID clientID, char* result, size_t maxLen) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end()) return ERROR_not_connected;
    auto cit = it->second.serverClients.find(clientID);
    if (cit == it->second.serverClients.end() || cit->second.avatarPath.empty()) {
        return ERROR_database_empty_result;
    }
    std::strncpy(result, cit->second.avatarPath.c_str(), maxLen - 1);
    result[maxLen - 1] = '\0';
    return ERROR_ok;
}

unsigned int MockGetConnVarUInt64(uint64 scHandlerID, anyID clientID, size_t flag, uint64* result) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end() || it->second.connectStatus != STATUS_CONNECTION_ESTABLISHED) {
        return ERROR_not_connected;
    }
    if (clientID != it->second.localClientId) {
        return ERROR_no_cached_connection_info;
    }
    if (flag == CONNECTION_PING) {
        if (it->second.connMetrics.pingErr != ERROR_ok) return it->second.connMetrics.pingErr;
        *result = it->second.connMetrics.ping;
        return ERROR_ok;
    }
    return ERROR_parameter_not_found;
}

unsigned int MockGetConnVarDouble(uint64 scHandlerID, anyID clientID, size_t flag, double* result) {
    auto it = g_env.handlers.find(scHandlerID);
    if (it == g_env.handlers.end() || it->second.connectStatus != STATUS_CONNECTION_ESTABLISHED) {
        return ERROR_not_connected;
    }
    if (clientID != it->second.localClientId) {
        return ERROR_no_cached_connection_info;
    }
    const auto& cm = it->second.connMetrics;
    switch (flag) {
        case CONNECTION_PING:
            if (cm.pingDblErr != ERROR_ok) return cm.pingDblErr;
            *result = cm.pingDbl;
            return ERROR_ok;
        case CONNECTION_PACKETLOSS_TOTAL:
            if (cm.totalLossErr != ERROR_ok) return cm.totalLossErr;
            *result = cm.totalLoss;
            return ERROR_ok;
        case CONNECTION_PACKETLOSS_SPEECH:
            if (cm.speechLossErr != ERROR_ok) return cm.speechLossErr;
            *result = cm.speechLoss;
            return ERROR_ok;
        case CONNECTION_SERVER2CLIENT_PACKETLOSS_TOTAL:
            if (cm.s2cLossErr != ERROR_ok) return cm.s2cLossErr;
            *result = cm.s2cLoss;
            return ERROR_ok;
        case CONNECTION_CLIENT2SERVER_PACKETLOSS_TOTAL:
            if (cm.c2sLossErr != ERROR_ok) return cm.c2sLossErr;
            *result = cm.c2sLoss;
            return ERROR_ok;
        default:
            return ERROR_parameter_not_found;
    }
}

TS3Functions BuildMockFunctions() {
    TS3Functions f{};
    f.freeMemory                          = MockFreeMemory;
    f.getClientLibVersion                 = MockGetClientLibVersion;
    f.getCurrentServerConnectionHandlerID = MockGetCurrentHandler;
    f.getServerConnectionHandlerList      = MockGetHandlerList;
    f.getConnectionStatus                 = MockGetConnStatus;
    f.getServerVariableAsString           = MockGetServerVarStr;
    f.getClientID                         = MockGetClientId;
    f.getChannelOfClient                  = MockGetChannelOfClient;
    f.getChannelVariableAsString          = MockGetChannelVarStr;
    f.getChannelClientList                = MockGetChannelClientList;
    f.getClientDisplayName                = MockGetClientDisplayName;
    f.getClientVariableAsString           = MockGetClientVarStr;
    f.getClientSelfVariableAsString       = MockGetClientSelfVarStr;
    f.getClientVariableAsInt              = MockGetClientVarInt;
    f.getClientSelfVariableAsInt          = MockGetClientSelfVarInt;
    f.getConnectionVariableAsUInt64       = MockGetConnVarUInt64;
    f.getConnectionVariableAsDouble       = MockGetConnVarDouble;
    f.getAvatar                           = MockGetAvatar;
    return f;
}

} // namespace

int main() {
    using namespace ts3vo;

    g_env = MockTs3Env{};
    auto& h1 = g_env.handlers[1];
    h1.connectStatus = STATUS_CONNECTION_ESTABLISHED;
    h1.serverName    = "Competitive Hub";
    h1.localClientId = 10;
    h1.channels[100] = "Team Alpha";
    h1.channels[200] = "AFK";
    h1.selfNickname  = "LocalPlayer";

    MockClientVars selfVars;
    selfVars.nickname  = "LocalPlayer";
    selfVars.channelId = 100;
    h1.serverClients[10] = selfVars;

    MockClientVars mateVars;
    mateVars.nickname    = "RecorderGuy";
    mateVars.channelId   = 100;
    mateVars.isRecording = 1; // Already recording when we connect!
    h1.serverClients[11] = mateVars;

    TeamSpeakApiAdapter api;
    api.SetFunctions(BuildMockFunctions());
    CHECK(api.IsReady());
    CHECK(api.GetClientLibVersion() == "3.6.2 [UnitMock]");

    StateStore store;
    ConnectionEvents connEvents(api, store);
    ClientEvents clientEvents(api, store);
    TalkEvents talkEvents(store);
    AvatarProvider avatarProvider(api, store);

    // 1. Initial connection rebuild detects existing recording user immediately.
    connEvents.RebuildAll();
    auto snap = store.GetSnapshot();
    CHECK(snap.connected);
    CHECK(snap.inChannel);
    CHECK(snap.members.size() == 2);
    CHECK(snap.hasRecordingMember);
    CHECK(snap.members[0].clientId == 10);
    CHECK(snap.members[0].isSelf);
    CHECK(snap.members[0].isRecording == TriState::False);
    CHECK(snap.members[1].clientId == 11);
    CHECK(snap.members[1].isRecording == TriState::True);

    // 2. Remote user stops recording -> Unknown -> starts recording again via OnUpdateClient.
    h1.serverClients[11].isRecording = 0;
    clientEvents.OnUpdateClient(1, 11);
    CHECK(!store.GetSnapshot().hasRecordingMember);
    CHECK(store.GetSnapshot().members[1].isRecording == TriState::False);

    h1.serverClients[11].varsUnavailable = true;
    clientEvents.OnUpdateClient(1, 11);
    snap = store.GetSnapshot();
    CHECK(!snap.hasRecordingMember);
    CHECK(snap.members[1].isRecording == TriState::Unknown);
    CHECK(snap.members[1].inputMuted == TriState::Unknown);

    h1.serverClients[11].varsUnavailable = false;
    h1.serverClients[11].isRecording     = 1;
    clientEvents.OnUpdateClient(1, 11);
    CHECK(store.GetSnapshot().hasRecordingMember);

    // 3. Ghost member regression test:
    // Remote recording member moves to channel 200 with oldChannelId = 0 and RETAIN_VISIBILITY
    // (simulating subscription resync / missed intermediate event). Must NOT remain as a ghost!
    h1.serverClients[11].channelId = 200;
    clientEvents.OnClientChannelChanged(1, 11, /*oldChannelId=*/0, /*newChannelId=*/200, RETAIN_VISIBILITY);
    snap = store.GetSnapshot();
    CHECK(snap.members.size() == 1);
    CHECK(!snap.hasRecordingMember);

    // 4. Local user starts recording & muting BEFORE server echoes back to serverClients[10]!
    // serverClients[10].isRecording is still 0 and serverClients[10].inputMuted is still 0!
    h1.selfIsRecording = 1;
    h1.selfInputMuted  = MUTEINPUT_MUTED;
    h1.selfNickname    = "LocalPlayer_Live";
    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_IS_RECORDING, "1");
    snap = store.GetSnapshot();
    CHECK(snap.members.size() == 1);
    CHECK(snap.members[0].isRecording == TriState::True);
    CHECK(snap.hasRecordingMember);
    CHECK(snap.members[0].inputMuted == TriState::True);
    CHECK(snap.members[0].nickname == "LocalPlayer_Live");

    // 5. Fallback test: even if getClientSelfVariableAsInt returns ERROR_parameter_invalid for
    // CLIENT_IS_RECORDING AND serverClients[10].isRecording is still stale, newValue ("0"/"1") updates immediately!
    h1.selfRecordingSupported        = false;
    h1.serverClients[10].isRecording = 1; // Stale server says 1
    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_IS_RECORDING, "0"); // Local just stopped recording!
    CHECK(store.GetSnapshot().members[0].isRecording == TriState::False);
    CHECK(!store.GetSnapshot().hasRecordingMember);

    h1.serverClients[10].isRecording = 0; // Stale server says 0
    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_IS_RECORDING, "1"); // Local just started recording!
    CHECK(store.GetSnapshot().members[0].isRecording == TriState::True);
    CHECK(store.GetSnapshot().hasRecordingMember);
    h1.selfRecordingSupported        = true;
    h1.selfIsRecording               = 0;
    h1.serverClients[10].isRecording = 0;
    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_IS_RECORDING, "0");
    CHECK(!store.GetSnapshot().hasRecordingMember);

    // 6. OnChannelSubscribed: ignores other channels, refreshes own channel while preserving joinOrder!
    const int callsBefore = g_env.channelListCalls;
    clientEvents.OnChannelSubscribed(1, 200); // Other channel -> 0 SDK client list calls!
    CHECK(g_env.channelListCalls == callsBefore);

    MockClientVars latePeer;
    latePeer.nickname    = "LateSubscribedPeer";
    latePeer.channelId   = 100;
    latePeer.isRecording = 1;
    h1.serverClients[5] = latePeer; // Lower clientId than self (10)!
    clientEvents.OnChannelSubscribed(1, 100);
    snap = store.GetSnapshot();
    CHECK(g_env.channelListCalls == callsBefore + 1);
    CHECK(snap.members.size() == 2);
    CHECK(snap.members[0].clientId == 10); // Self kept joinOrder 1!
    CHECK(snap.members[1].clientId == 5);  // Late peer appended second despite lower clientId!
    CHECK(snap.members[1].isRecording == TriState::True);
    CHECK(snap.hasRecordingMember);

    // 7. Whispers ignored; local talkingWhileDisabled works; remote talkingWhileDisabled rejected.
    talkEvents.OnTalkStatusChange(1, STATUS_TALKING, /*isReceivedWhisper=*/1, 5);
    CHECK(!store.GetSnapshot().members[1].isSpeaking);

    talkEvents.OnTalkStatusChange(1, STATUS_TALKING_WHILE_DISABLED, 0, 5); // Remote -> must not set talkingWhileDisabled
    CHECK(!store.GetSnapshot().members[1].talkingWhileDisabled);

    talkEvents.OnTalkStatusChange(1, STATUS_TALKING_WHILE_DISABLED, 0, 10); // Self -> allowed
    CHECK(store.GetSnapshot().members[0].talkingWhileDisabled);
    CHECK(store.GetSnapshot().hasSpeakingMember);

    // 8. Avatar & display name updates + STATUS_CONNECTING clears all stale state.
    avatarProvider.HandleAvatarUpdated(1, 5, "C:\\cache\\avatar_5.png");
    CHECK(store.GetSnapshot().members[1].avatarPath == "C:\\cache\\avatar_5.png");
    avatarProvider.HandleAvatarUpdated(1, 5, nullptr);
    CHECK(store.GetSnapshot().members[1].avatarPath.empty());

    clientEvents.OnClientDisplayNameChanged(1, 5, "CustomBuddyName");
    CHECK(store.GetSnapshot().members[1].nickname == "CustomBuddyName");

    // 8b. Hardware disabled/disconnected status (CLIENT_INPUT_HARDWARE / CLIENT_OUTPUT_HARDWARE):
    // Remote unplug -> TriState::False; self unplug updates immediately BEFORE server echo;
    // unavailable vars remain Unknown (never falsely flagged as unplugged).
    CHECK(store.GetSnapshot().members[0].inputHardware == TriState::True);
    CHECK(store.GetSnapshot().members[0].outputHardware == TriState::True);

    h1.serverClients[5].inputHardware  = HARDWAREINPUT_DISABLED;
    h1.serverClients[5].outputHardware = HARDWAREOUTPUT_DISABLED;
    clientEvents.OnUpdateClient(1, 5);
    snap = store.GetSnapshot();
    CHECK(snap.members[1].inputHardware == TriState::False);
    CHECK(snap.members[1].outputHardware == TriState::False);

    h1.serverClients[5].varsUnavailable = true;
    clientEvents.OnUpdateClient(1, 5);
    snap = store.GetSnapshot();
    CHECK(snap.members[1].inputHardware == TriState::Unknown);
    CHECK(snap.members[1].outputHardware == TriState::Unknown);
    h1.serverClients[5].varsUnavailable = false;
    h1.serverClients[5].inputHardware   = HARDWAREINPUT_ENABLED;
    h1.serverClients[5].outputHardware  = HARDWAREOUTPUT_ENABLED;
    clientEvents.OnUpdateClient(1, 5);

    // Local self headset unplugged before server echo round-trip!
    h1.selfInputHardware  = HARDWAREINPUT_DISABLED;
    h1.selfOutputHardware = HARDWAREOUTPUT_DISABLED;
    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_INPUT_HARDWARE);
    snap = store.GetSnapshot();
    CHECK(snap.members[0].inputHardware == TriState::False);
    CHECK(snap.members[0].outputHardware == TriState::False);

    h1.selfInputHardware  = HARDWAREINPUT_ENABLED;
    h1.selfOutputHardware = HARDWAREOUTPUT_ENABLED;
    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_OUTPUT_HARDWARE);
    snap = store.GetSnapshot();
    CHECK(snap.members[0].inputHardware == TriState::True);
    CHECK(snap.members[0].outputHardware == TriState::True);

    // Immediate newValue ("0"/"1") fallback for CLIENT_INPUT_HARDWARE / CLIENT_OUTPUT_HARDWARE
    // even when getClientSelfVariableAsInt returns ERROR_parameter_invalid AND server cache is stale!
    h1.selfHardwareSupported            = false;
    h1.serverClients[10].inputHardware  = HARDWAREINPUT_ENABLED;  // Stale server says enabled
    h1.serverClients[10].outputHardware = HARDWAREOUTPUT_ENABLED; // Sibling remains enabled
    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_INPUT_HARDWARE, "0");
    snap = store.GetSnapshot();
    CHECK(snap.members[0].inputHardware == TriState::False);
    CHECK(snap.members[0].outputHardware == TriState::True); // Sibling NOT clobbered!

    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_OUTPUT_HARDWARE, "0");
    snap = store.GetSnapshot();
    CHECK(snap.members[0].inputHardware == TriState::False);
    CHECK(snap.members[0].outputHardware == TriState::False);

    // Rapid PTT / recording self-events BEFORE server echo must NOT revert unplugged hardware flags!
    h1.selfRecordingSupported        = false;
    h1.serverClients[10].isRecording = 0;
    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_IS_RECORDING, "1");
    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_INPUT_DEACTIVATED, "0");
    snap = store.GetSnapshot();
    CHECK(snap.members[0].inputHardware == TriState::False);
    CHECK(snap.members[0].outputHardware == TriState::False);
    CHECK(snap.members[0].isRecording == TriState::True);

    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_IS_RECORDING, "0");
    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_INPUT_HARDWARE, "1");
    clientEvents.OnClientSelfVariableUpdate(1, CLIENT_OUTPUT_HARDWARE, "1");
    snap = store.GetSnapshot();
    CHECK(snap.members[0].inputHardware == TriState::True);
    CHECK(snap.members[0].outputHardware == TriState::True);
    CHECK(snap.members[0].isRecording == TriState::False);
    h1.selfHardwareSupported  = true;
    h1.selfRecordingSupported = true;

    // 9. Self connection health metrics:
    // Healthy initially -> Warning on packet loss -> Remote OnConnectionInfo ignored ->
    // Glitch 1e21 rejected -> Fallback to S2C/C2S probabilities -> Cleared on STATUS_CONNECTING.
    CHECK(store.GetSnapshot().connectionHealth.level == ConnectionHealthLevel::Normal);

    h1.connMetrics.totalLoss = 3.8;
    h1.connMetrics.ping      = 52;
    connEvents.OnConnectionInfo(1, 5); // Remote client -> ignored!
    CHECK(!store.GetSnapshot().connectionHealth.IsAlert());
    connEvents.OnConnectionInfo(1, 10); // Own client -> refreshed immediately!
    snap = store.GetSnapshot();
    CHECK(snap.connectionHealth.level == ConnectionHealthLevel::Warning);
    CHECK(snap.connectionHealth.lossWarning);
    CHECK(FormatConnectionAlertText(snap.connectionHealth) == L"PL 3.8%");

    // Voice-burst SPEECH loss (4.2%) caught even while diluted TOTAL is still low (0.4%)!
    h1.connMetrics.totalLoss     = 0.4;
    h1.connMetrics.speechLossErr = ERROR_ok;
    h1.connMetrics.speechLoss    = 4.2;
    h1.connMetrics.ping          = 48;
    connEvents.RefreshSelfConnectionHealth(1);
    snap = store.GetSnapshot();
    CHECK(snap.connectionHealth.level == ConnectionHealthLevel::Warning);
    CHECK(FormatConnectionAlertText(snap.connectionHealth) == L"PL 4.2%");

    // Self-calibration when a ClientLib build reports CONNECTION_PACKETLOSS_TOTAL as [0..1] ratio (0.055)
    // alongside directional S2C probability (0.055) -> calibrates accurately to 5.5% Critical!
    h1.connMetrics.totalLoss     = 0.055;
    h1.connMetrics.speechLossErr = ERROR_parameter_not_found;
    h1.connMetrics.s2cLossErr    = ERROR_ok;
    h1.connMetrics.s2cLoss       = 0.055;
    connEvents.RefreshSelfConnectionHealth(1);
    snap = store.GetSnapshot();
    CHECK(snap.connectionHealth.level == ConnectionHealthLevel::Critical);
    CHECK(FormatConnectionAlertText(snap.connectionHealth) == L"PL 5.5%");
    h1.connMetrics.s2cLossErr = ERROR_parameter_not_found;

    // Glitch totalLoss (1e21) falls back cleanly to speech packet loss (6.2% -> Critical)!
    h1.connMetrics.totalLoss     = 1e21;
    h1.connMetrics.speechLossErr = ERROR_ok;
    h1.connMetrics.speechLoss    = 6.2;
    connEvents.RefreshSelfConnectionHealth(1);
    snap = store.GetSnapshot();
    CHECK(snap.connectionHealth.level == ConnectionHealthLevel::Critical);
    CHECK(FormatConnectionAlertText(snap.connectionHealth) == L"PL 6.2%");

    // Fallback to S2C / C2S probabilities (0.045 -> 4.5%) + Double CONNECTION_PING fallback (160.2 -> 160ms).
    h1.connMetrics.pingErr       = ERROR_parameter_invalid;
    h1.connMetrics.pingDblErr    = ERROR_ok;
    h1.connMetrics.pingDbl       = 160.2;
    h1.connMetrics.totalLossErr  = ERROR_parameter_not_found;
    h1.connMetrics.speechLossErr = ERROR_parameter_not_found;
    h1.connMetrics.s2cLossErr    = ERROR_ok;
    h1.connMetrics.s2cLoss       = 0.015;
    h1.connMetrics.c2sLossErr    = ERROR_ok;
    h1.connMetrics.c2sLoss       = 0.045;
    connEvents.RefreshSelfConnectionHealth(1);
    snap = store.GetSnapshot();
    CHECK(snap.connectionHealth.level == ConnectionHealthLevel::Warning);
    CHECK(snap.connectionHealth.lossWarning && snap.connectionHealth.pingWarning);
    CHECK(FormatConnectionAlertText(snap.connectionHealth) == L"4.5% \u00B7 160ms");

    // Stale warning clears to Unknown if SDK metrics temporarily become unavailable (never freezes old alert!).
    h1.connMetrics.pingDblErr = ERROR_no_cached_connection_info;
    h1.connMetrics.s2cLossErr = ERROR_no_cached_connection_info;
    h1.connMetrics.c2sLossErr = ERROR_no_cached_connection_info;
    connEvents.RefreshSelfConnectionHealth(1);
    snap = store.GetSnapshot();
    CHECK(snap.connectionHealth.level == ConnectionHealthLevel::Unknown);
    CHECK(!snap.connectionHealth.IsAlert());

    connEvents.OnConnectStatusChanged(1, STATUS_CONNECTING, ERROR_ok);
    snap = store.GetSnapshot();
    CHECK(!snap.connected);
    CHECK(snap.members.empty());
    CHECK(!snap.hasRecordingMember);
    CHECK(!snap.hasSpeakingMember);
    CHECK(snap.connectionHealth.level == ConnectionHealthLevel::Unknown);

    // 10. Strict TS3 freeMemory balance check (zero leaked SDK buffers!).
    CHECK(g_env.allocCount > 0);
    CHECK(g_env.allocCount == g_env.freeCount);

    std::cout << "TeamSpeakEventsTests passed (alloc=" << g_env.allocCount
              << " free=" << g_env.freeCount << ").\n";
    return 0;
}
