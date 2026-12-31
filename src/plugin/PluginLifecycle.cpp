#include "plugin/PluginLifecycle.h"

#include "common/Logger.h"
#include "common/Strings.h"
#include "common/Win32Helpers.h"

#include <memory>
#include <mutex>

namespace ts3vo::plugin {
namespace {

std::mutex                     g_lifecycleMutex;
HINSTANCE                      g_moduleInstance = nullptr;
TS3Functions                   g_pendingFuncs{};
bool                           g_hasFuncs       = false;
std::string                    g_pendingPluginId;
std::shared_ptr<PluginContext> g_context;

const char* GetPluginVersion() {
#ifdef TS3VO_VERSION_STRING
    return TS3VO_VERSION_STRING;
#else
    return "1.0.0";
#endif
}

} // namespace

void SetModuleInstance(HINSTANCE instance) {
    g_moduleInstance = instance;
}

void SetFunctionPointers(const TS3Functions& funcs) {
    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    g_pendingFuncs = funcs;
    g_hasFuncs     = true;
}

void RegisterPluginId(const char* id) {
    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    g_pendingPluginId = id ? std::string(id) : std::string();
    if (g_context) {
        g_context->pluginId = g_pendingPluginId;
    }
}

int Initialize() {
    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    if (g_context) {
        return 0;
    }

    if (!g_hasFuncs) {
        return 1;
    }

    const auto dataDir = win32::GetAppDataDirectory();
    Logger::Instance().Initialize(dataDir);
    Logger::Instance().Info("Lifecycle",
        std::string("Initializing ") + strings::kPluginName + " v" + GetPluginVersion() +
        " (Plugin API " + std::to_string(kPluginApiVersion) + ")");

    auto ctx = std::make_shared<PluginContext>(dataDir);
    ctx->moduleInstance = g_moduleInstance;
    ctx->pluginId       = g_pendingPluginId;
    ctx->api.SetFunctions(g_pendingFuncs);

    if (!ctx->api.IsReady()) {
        Logger::Instance().Error("Lifecycle", "TS3Functions table is missing required entry points");
        ctx->api.LogToTeamSpeak(LogLevel::Error, "TS3 Voice Overlay failed: incomplete TS3Functions table.");
        Logger::Instance().Shutdown();
        return 1;
    }

    // Query and cache ClientLib version inside the SDK callback thread (never call SDK from UI thread).
    ctx->clientLibVersion = ctx->api.GetClientLibVersion();
    const std::string cachedVersion = ctx->clientLibVersion;
    ctx->overlayThread.SetClientVersionProvider([cachedVersion]() { return cachedVersion; });

    // Local-only read of own-client cached ping / packet loss stats (never calls requestConnectionInfo).
    // Stopped & joined synchronously in Shutdown() before PluginContext is released.
    ctx->overlayThread.SetConnectionHealthSampler([rawCtx = ctx.get()]() {
        if (rawCtx->shuttingDown.load(std::memory_order_acquire)) {
            return;
        }
        std::uint16_t localId = 0;
        const std::uint64_t activeHandler = rawCtx->stateStore.GetActiveConnectionContext(localId);
        if (activeHandler != 0 && localId != 0) {
            rawCtx->connectionEvents.RefreshSelfConnectionHealth(activeHandler);
        }
    });

    Logger::Instance().Info("Lifecycle", "TeamSpeak ClientLib version: " + cachedVersion);

    const auto loadRes = ctx->settingsStore.Load();
    if (loadRes.recoveredCorrupt) {
        Logger::Instance().Warn("Lifecycle", "Recovered from malformed settings.json: " + loadRes.errorMessage);
    }

    // Apply persisted sorting & connection-health thresholds BEFORE building initial connection snapshots.
    ctx->stateStore.SetSortSpeakingFirst(loadRes.settings.sortSpeakingFirst);
    ctx->stateStore.SetConnectionHealthThresholds(ConnectionHealthThresholds{
        loadRes.settings.pingWarningMs,
        loadRes.settings.pingCriticalMs,
        loadRes.settings.packetLossWarningPct,
        loadRes.settings.packetLossCriticalPct
    });

    // Connect StateStore notifications to non-blocking UI thread message posts.
    OverlayThread* uiThreadPtr = &ctx->overlayThread;
    ctx->stateStore.SetNotifyCallback([uiThreadPtr]() {
        uiThreadPtr->NotifyStateChanged();
    });

    // Build initial snapshot for already-connected tabs (handles mid-session plugin reload).
    ctx->connectionEvents.RebuildAll();

    if (!ctx->overlayThread.Start(g_moduleInstance)) {
        Logger::Instance().Error("Lifecycle", "Failed to start OverlayThread");
        ctx->api.LogToTeamSpeak(LogLevel::Error, "TS3 Voice Overlay failed to initialize UI thread.");
        ctx->stateStore.SetNotifyCallback(nullptr);
        Logger::Instance().Shutdown();
        return 1;
    }

    g_context = std::move(ctx);
    g_context->api.LogToTeamSpeak(LogLevel::Info, "TS3 Voice Overlay initialized.");
    return 0;
}

void Shutdown() {
    std::shared_ptr<PluginContext> local;
    {
        std::lock_guard<std::mutex> lock(g_lifecycleMutex);
        if (!g_context) {
            return;
        }
        local = std::move(g_context);
    }

    Logger::Instance().Info("Lifecycle", "Shutting down TS3 Voice Overlay");
    local->shuttingDown.store(true, std::memory_order_release);
    local->stateStore.SetNotifyCallback(nullptr);
    local->overlayThread.Stop();
    local->stateStore.ClearAll();
    local->api.LogToTeamSpeak(LogLevel::Info, "TS3 Voice Overlay shut down.");
    local.reset();
    Logger::Instance().Shutdown();
}

void OpenSettings() {
    auto ctx = AcquireContext();
    if (ctx) {
        ctx->overlayThread.PostOpenSettings();
    }
}

void HandleMenuItem(int menuItemId) {
    auto ctx = AcquireContext();
    if (!ctx) {
        return;
    }
    switch (menuItemId) {
        case kMenuToggleOverlay:
            ctx->overlayThread.PostToggleVisibility();
            break;
        case kMenuToggleEditMode:
            ctx->overlayThread.PostToggleEditMode();
            break;
        case kMenuOpenSettings:
            ctx->overlayThread.PostOpenSettings();
            break;
        default:
            break;
    }
}

std::shared_ptr<PluginContext> AcquireContext() {
    std::lock_guard<std::mutex> lock(g_lifecycleMutex);
    return g_context;
}

} // namespace ts3vo::plugin
