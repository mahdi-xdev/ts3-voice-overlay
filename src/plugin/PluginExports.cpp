#include "common/Logger.h"
#include "common/Strings.h"
#include "plugin/PluginLifecycle.h"

#include <teamspeak/public_definitions.h>
#include <plugin_definitions.h>
#include <ts3_functions.h>
#include <plugin.h>

#include <Windows.h>

#include <cassert>
#include <cstdlib>
#include <cstring>

namespace {

struct PluginMenuItem* CreateMenuItem(enum PluginMenuType type, int id, const char* text) {
    auto* item = static_cast<struct PluginMenuItem*>(std::malloc(sizeof(struct PluginMenuItem)));
    if (!item) {
        return nullptr;
    }
    item->type = type;
    item->id   = id;
    std::strncpy(item->text, text, PLUGIN_MENU_BUFSZ - 1);
    item->text[PLUGIN_MENU_BUFSZ - 1] = '\0';
    item->icon[0] = '\0';
    return item;
}

template <typename Fn>
void SafeCall(const char* name, Fn&& fn) {
    try {
        fn();
    } catch (...) {
        ts3vo::Logger::Instance().Error("ABI", std::string("Unhandled C++ exception trapped in ") + name);
    }
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        ts3vo::plugin::SetModuleInstance(hinstDLL);
        DisableThreadLibraryCalls(hinstDLL);
    }
    return TRUE;
}

extern "C" {

PLUGINS_EXPORTDLL const char* ts3plugin_name() {
    return ts3vo::strings::kPluginName;
}

PLUGINS_EXPORTDLL const char* ts3plugin_version() {
#ifdef TS3VO_VERSION_STRING
    return TS3VO_VERSION_STRING;
#else
    return "1.0.0";
#endif
}

PLUGINS_EXPORTDLL int ts3plugin_apiVersion() {
    return ts3vo::plugin::kPluginApiVersion;
}

PLUGINS_EXPORTDLL const char* ts3plugin_author() {
    return ts3vo::strings::kPluginAuthor;
}

PLUGINS_EXPORTDLL const char* ts3plugin_description() {
    return ts3vo::strings::kPluginDescription;
}

PLUGINS_EXPORTDLL void ts3plugin_setFunctionPointers(const struct TS3Functions funcs) {
    SafeCall("ts3plugin_setFunctionPointers", [&]() {
        ts3vo::plugin::SetFunctionPointers(funcs);
    });
}

PLUGINS_EXPORTDLL int ts3plugin_init() {
    try {
        return ts3vo::plugin::Initialize();
    } catch (...) {
        return 1;
    }
}

PLUGINS_EXPORTDLL void ts3plugin_shutdown() {
    SafeCall("ts3plugin_shutdown", []() {
        ts3vo::plugin::Shutdown();
    });
}

PLUGINS_EXPORTDLL int ts3plugin_offersConfigure() {
    return PLUGIN_OFFERS_CONFIGURE_QT_THREAD;
}

PLUGINS_EXPORTDLL void ts3plugin_configure(void*, void*) {
    SafeCall("ts3plugin_configure", []() {
        ts3vo::plugin::OpenSettings();
    });
}

PLUGINS_EXPORTDLL void ts3plugin_registerPluginID(const char* id) {
    SafeCall("ts3plugin_registerPluginID", [&]() {
        ts3vo::plugin::RegisterPluginId(id);
    });
}

PLUGINS_EXPORTDLL void ts3plugin_freeMemory(void* data) {
    std::free(data);
}

PLUGINS_EXPORTDLL int ts3plugin_requestAutoload() {
    return 0;
}

PLUGINS_EXPORTDLL void ts3plugin_initMenus(struct PluginMenuItem*** menuItems, char** menuIcon) {
    SafeCall("ts3plugin_initMenus", [&]() {
        if (!menuItems) {
            return;
        }
        constexpr std::size_t kCount = 3;
        auto** items = static_cast<struct PluginMenuItem**>(
            std::malloc(sizeof(struct PluginMenuItem*) * (kCount + 1)));
        if (!items) {
            *menuItems = nullptr;
            if (menuIcon) *menuIcon = nullptr;
            return;
        }

        items[0] = CreateMenuItem(PLUGIN_MENU_TYPE_GLOBAL, ts3vo::plugin::kMenuToggleOverlay,  ts3vo::strings::kMenuToggleOverlay);
        items[1] = CreateMenuItem(PLUGIN_MENU_TYPE_GLOBAL, ts3vo::plugin::kMenuToggleEditMode, ts3vo::strings::kMenuToggleEditMode);
        items[2] = CreateMenuItem(PLUGIN_MENU_TYPE_GLOBAL, ts3vo::plugin::kMenuOpenSettings,   ts3vo::strings::kMenuOpenSettings);
        items[3] = nullptr;

        if (!items[0] || !items[1] || !items[2]) {
            for (std::size_t i = 0; i < kCount; ++i) {
                std::free(items[i]);
            }
            std::free(items);
            *menuItems = nullptr;
            if (menuIcon) *menuIcon = nullptr;
            return;
        }

        *menuItems = items;
        if (menuIcon) {
            *menuIcon = nullptr;
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onMenuItemEvent(uint64, enum PluginMenuType type, int menuItemID, uint64) {
    SafeCall("ts3plugin_onMenuItemEvent", [&]() {
        if (type == PLUGIN_MENU_TYPE_GLOBAL) {
            ts3vo::plugin::HandleMenuItem(menuItemID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_currentServerConnectionChanged(uint64 serverConnectionHandlerID) {
    SafeCall("ts3plugin_currentServerConnectionChanged", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->connectionEvents.OnCurrentServerConnectionChanged(serverConnectionHandlerID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onConnectStatusChangeEvent(uint64 serverConnectionHandlerID, int newStatus, unsigned int errorNumber) {
    SafeCall("ts3plugin_onConnectStatusChangeEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->connectionEvents.OnConnectStatusChanged(serverConnectionHandlerID, newStatus, errorNumber);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onUpdateChannelEvent(uint64 serverConnectionHandlerID, uint64 channelID) {
    SafeCall("ts3plugin_onUpdateChannelEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->connectionEvents.OnChannelUpdated(serverConnectionHandlerID, channelID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onUpdateChannelEditedEvent(uint64 serverConnectionHandlerID, uint64 channelID, anyID, const char*, const char*) {
    SafeCall("ts3plugin_onUpdateChannelEditedEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->connectionEvents.OnChannelUpdated(serverConnectionHandlerID, channelID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onUpdateClientEvent(uint64 serverConnectionHandlerID, anyID clientID, anyID, const char*, const char*) {
    SafeCall("ts3plugin_onUpdateClientEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->clientEvents.OnUpdateClient(serverConnectionHandlerID, clientID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientMoveEvent(uint64 serverConnectionHandlerID, anyID clientID, uint64 oldChannelID, uint64 newChannelID, int visibility, const char*) {
    SafeCall("ts3plugin_onClientMoveEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->clientEvents.OnClientChannelChanged(serverConnectionHandlerID, clientID, oldChannelID, newChannelID, visibility);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientMoveSubscriptionEvent(uint64 serverConnectionHandlerID, anyID clientID, uint64 oldChannelID, uint64 newChannelID, int visibility) {
    SafeCall("ts3plugin_onClientMoveSubscriptionEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->clientEvents.OnClientChannelChanged(serverConnectionHandlerID, clientID, oldChannelID, newChannelID, visibility);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientMoveTimeoutEvent(uint64 serverConnectionHandlerID, anyID clientID, uint64 oldChannelID, uint64 newChannelID, int visibility, const char*) {
    SafeCall("ts3plugin_onClientMoveTimeoutEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->clientEvents.OnClientChannelChanged(serverConnectionHandlerID, clientID, oldChannelID, newChannelID, visibility);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientMoveMovedEvent(uint64 serverConnectionHandlerID, anyID clientID, uint64 oldChannelID, uint64 newChannelID, int visibility, anyID, const char*, const char*, const char*) {
    SafeCall("ts3plugin_onClientMoveMovedEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->clientEvents.OnClientChannelChanged(serverConnectionHandlerID, clientID, oldChannelID, newChannelID, visibility);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientKickFromChannelEvent(uint64 serverConnectionHandlerID, anyID clientID, uint64 oldChannelID, uint64 newChannelID, int visibility, anyID, const char*, const char*, const char*) {
    SafeCall("ts3plugin_onClientKickFromChannelEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->clientEvents.OnClientChannelChanged(serverConnectionHandlerID, clientID, oldChannelID, newChannelID, visibility);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientKickFromServerEvent(uint64 serverConnectionHandlerID, anyID clientID, uint64 oldChannelID, uint64 newChannelID, int visibility, anyID, const char*, const char*, const char*) {
    SafeCall("ts3plugin_onClientKickFromServerEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->clientEvents.OnClientChannelChanged(serverConnectionHandlerID, clientID, oldChannelID, newChannelID, visibility);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientBanFromServerEvent(uint64 serverConnectionHandlerID, anyID clientID, uint64 oldChannelID, uint64 newChannelID, int visibility, anyID, const char*, const char*, uint64, const char*) {
    SafeCall("ts3plugin_onClientBanFromServerEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->clientEvents.OnClientChannelChanged(serverConnectionHandlerID, clientID, oldChannelID, newChannelID, visibility);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onServerEditedEvent(uint64 serverConnectionHandlerID, anyID, const char*, const char*) {
    SafeCall("ts3plugin_onServerEditedEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->connectionEvents.OnServerUpdated(serverConnectionHandlerID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onServerUpdatedEvent(uint64 serverConnectionHandlerID) {
    SafeCall("ts3plugin_onServerUpdatedEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->connectionEvents.OnServerUpdated(serverConnectionHandlerID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onServerStopEvent(uint64 serverConnectionHandlerID, const char*) {
    SafeCall("ts3plugin_onServerStopEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->connectionEvents.OnServerStop(serverConnectionHandlerID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onTalkStatusChangeEvent(uint64 serverConnectionHandlerID, int status, int isReceivedWhisper, anyID clientID) {
    SafeCall("ts3plugin_onTalkStatusChangeEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->talkEvents.OnTalkStatusChange(serverConnectionHandlerID, status, isReceivedWhisper, clientID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onConnectionInfoEvent(uint64 serverConnectionHandlerID, anyID clientID) {
    SafeCall("ts3plugin_onConnectionInfoEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->connectionEvents.OnConnectionInfo(serverConnectionHandlerID, clientID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onChannelSubscribeEvent(uint64 serverConnectionHandlerID, uint64 channelID) {
    SafeCall("ts3plugin_onChannelSubscribeEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->clientEvents.OnChannelSubscribed(serverConnectionHandlerID, channelID);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientSelfVariableUpdateEvent(uint64 serverConnectionHandlerID, int flag, const char*, const char* newValue) {
    SafeCall("ts3plugin_onClientSelfVariableUpdateEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->clientEvents.OnClientSelfVariableUpdate(serverConnectionHandlerID, flag, newValue);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onPlaybackShutdownCompleteEvent(uint64 serverConnectionHandlerID) {
    SafeCall("ts3plugin_onPlaybackShutdownCompleteEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            std::uint16_t localClientId = 0;
            std::uint64_t channelId     = 0;
            if (ctx->stateStore.GetConnectionContext(serverConnectionHandlerID, localClientId, channelId) &&
                localClientId != 0) {
                ctx->clientEvents.OnUpdateClient(serverConnectionHandlerID, localClientId);
            }
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onSoundDeviceListChangedEvent(const char*, int) {
    SafeCall("ts3plugin_onSoundDeviceListChangedEvent", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            for (const auto& [handlerId, localClientId] : ctx->stateStore.GetConnectedSelfTargets()) {
                ctx->clientEvents.OnUpdateClient(handlerId, localClientId);
            }
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onAvatarUpdated(uint64 serverConnectionHandlerID, anyID clientID, const char* avatarPath) {
    SafeCall("ts3plugin_onAvatarUpdated", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->avatarProvider.HandleAvatarUpdated(serverConnectionHandlerID, clientID, avatarPath);
        }
    });
}

PLUGINS_EXPORTDLL void ts3plugin_onClientDisplayNameChanged(uint64 serverConnectionHandlerID, anyID clientID, const char* displayName, const char*) {
    SafeCall("ts3plugin_onClientDisplayNameChanged", [&]() {
        if (auto ctx = ts3vo::plugin::AcquireContext()) {
            ctx->clientEvents.OnClientDisplayNameChanged(serverConnectionHandlerID, clientID, displayName);
        }
    });
}

} // extern "C"
