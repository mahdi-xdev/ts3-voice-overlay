#pragma once

#include "core/StateStore.h"
#include "overlay/OverlayThread.h"
#include "settings/SettingsStore.h"
#include "teamspeak/AvatarProvider.h"
#include "teamspeak/ClientEvents.h"
#include "teamspeak/ConnectionEvents.h"
#include "teamspeak/TalkEvents.h"
#include "teamspeak/TeamSpeakApiAdapter.h"

#include <Windows.h>

#include <atomic>
#include <memory>
#include <string>

namespace ts3vo {

struct PluginContext {
    explicit PluginContext(std::filesystem::path dataDir)
        : settingsStore(std::move(dataDir)),
          overlayThread(stateStore, settingsStore),
          connectionEvents(api, stateStore),
          clientEvents(api, stateStore),
          talkEvents(stateStore),
          avatarProvider(api, stateStore) {}

    HINSTANCE           moduleInstance = nullptr;
    std::atomic<bool>   shuttingDown{ false };
    std::string         pluginId;
    std::string         clientLibVersion;
    TeamSpeakApiAdapter api;
    StateStore          stateStore;
    SettingsStore       settingsStore;
    OverlayThread       overlayThread;
    ConnectionEvents    connectionEvents;
    ClientEvents        clientEvents;
    TalkEvents          talkEvents;
    AvatarProvider      avatarProvider;
};

} // namespace ts3vo
