#include "overlay/OverlayThread.h"

#include "common/Logger.h"
#include "common/Utf8.h"
#include "common/Win32Helpers.h"

#include <Shellapi.h>

namespace ts3vo {
namespace {

ConnectionHealthThresholds MakeHealthThresholds(const Settings& s) {
    return ConnectionHealthThresholds{
        s.pingWarningMs,
        s.pingCriticalMs,
        s.packetLossWarningPct,
        s.packetLossCriticalPct
    };
}

} // namespace

OverlayThread::OverlayThread(StateStore& stateStore, SettingsStore& settingsStore)
    : stateStore_(stateStore), settingsStore_(settingsStore) {}

OverlayThread::~OverlayThread() {
    Stop();
}

void OverlayThread::SetClientVersionProvider(std::function<std::string()> provider) {
    clientVersionProvider_ = std::move(provider);
}

void OverlayThread::SetConnectionHealthSampler(std::function<void()> sampler) {
    connectionHealthSampler_ = std::move(sampler);
}

bool OverlayThread::Start(HINSTANCE moduleInstance) {
    if (running_.load()) {
        return true;
    }

    {
        std::lock_guard<std::mutex> lock(startMutex_);
        startComplete_ = false;
        startSuccess_  = false;
    }

    thread_ = std::thread(&OverlayThread::ThreadMain, this, moduleInstance);

    std::unique_lock<std::mutex> lock(startMutex_);
    startCv_.wait(lock, [this]() { return startComplete_; });
    return startSuccess_;
}

void OverlayThread::Stop() {
    const HWND hwnd = overlayHwnd_.load();
    if (hwnd != nullptr && running_.load()) {
        PostMessageW(hwnd, OverlayWindow::kMsgShutdown, 0, 0);
    }
    if (thread_.joinable()) {
        thread_.join();
    }
    running_.store(false);
    overlayHwnd_.store(nullptr);
    stateDirty_.store(false);
}

void OverlayThread::NotifyStateChanged() {
    const HWND hwnd = overlayHwnd_.load();
    if (hwnd != nullptr && running_.load()) {
        // Coalesce rapid state-change bursts into a single posted window message.
        if (!stateDirty_.exchange(true)) {
            if (!PostMessageW(hwnd, OverlayWindow::kMsgStateChanged, 0, 0)) {
                stateDirty_.store(false);
            }
        }
    }
}

void OverlayThread::PostToggleVisibility() {
    const HWND hwnd = overlayHwnd_.load();
    if (hwnd != nullptr && running_.load()) {
        PostMessageW(hwnd, OverlayWindow::kMsgToggleVisibility, 0, 0);
    }
}

void OverlayThread::PostToggleEditMode() {
    const HWND hwnd = overlayHwnd_.load();
    if (hwnd != nullptr && running_.load()) {
        PostMessageW(hwnd, OverlayWindow::kMsgToggleEditMode, 0, 0);
    }
}

void OverlayThread::PostOpenSettings() {
    const HWND hwnd = overlayHwnd_.load();
    if (hwnd != nullptr && running_.load()) {
        PostMessageW(hwnd, OverlayWindow::kMsgOpenSettings, 0, 0);
    }
}

void OverlayThread::ThreadMain(HINSTANCE moduleInstance) {
    moduleInstance_ = moduleInstance;
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comInit  = SUCCEEDED(comHr);

    // Ensure the thread message queue exists before signaling Start().
    MSG msg{};
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

    settings_ = settingsStore_.GetCurrent();
    stateStore_.SetSortSpeakingFirst(settings_.sortSpeakingFirst);
    stateStore_.SetConnectionHealthThresholds(MakeHealthThresholds(settings_));
    snapshot_ = stateStore_.GetSnapshot();

    processMonitor_.SetConfiguredExecutables(settings_.gameExecutables);
    gamePolicy_.Initialize(settings_, GameDetectionPolicy::Clock::now());

    OverlayWindow::Callbacks winCallbacks;
    winCallbacks.onStateChanged       = [this]() { HandleStateChanged(); };
    winCallbacks.onOpenSettings       = [this]() { HandleOpenSettings(); };
    winCallbacks.onToggleEditMode     = [this]() { HandleToggleEditMode(); };
    winCallbacks.onToggleVisibility   = [this]() { HandleToggleVisibility(); };
    winCallbacks.onToggleClickThrough = [this]() { HandleToggleClickThrough(); };
    winCallbacks.onGeometryCommitted  = [this](const Settings& s) { HandleGeometryCommitted(s); };
    winCallbacks.onDisplayChanged     = [this]() { UpdateVisibilityAndRender(); };
    winCallbacks.onProcessScanTimer      = [this]() { HandleProcessScanTimer(); };
    winCallbacks.onAnimationTimer        = [this]() { HandleAnimationTimer(); };
    winCallbacks.onConnectionHealthTimer = [this]() { HandleConnectionHealthTimer(); };
    winCallbacks.onShutdownRequested     = [this]() { HandleShutdownRequest(); };

    const bool created = overlayWindow_.Create(moduleInstance_, std::move(winCallbacks));
    if (!created) {
        Logger::Instance().Error("OverlayThread", "Failed to create overlay window");
        if (comInit) CoUninitialize();
        {
            std::lock_guard<std::mutex> lock(startMutex_);
            startComplete_ = true;
            startSuccess_  = false;
        }
        startCv_.notify_all();
        return;
    }

    hotkeyStatus_ = overlayWindow_.RegisterConfiguredHotkeys(settings_);
    overlayWindow_.ApplyWindowStyles(settings_, editMode_);

    // Lightweight 1-second timer for process scan (exits immediately if no games configured).
    SetTimer(overlayWindow_.GetHwnd(), OverlayWindow::kTimerProcessScan, 1000, nullptr);

    // Run initial evaluation & render (scan immediately in case a configured game is already running).
    bool initialGameRunning = false;
    if (processMonitor_.HasConfiguredExecutables()) {
        const ProcessScanResult initialScan = processMonitor_.Scan();
        initialGameRunning = initialScan.matched;
        if (initialScan.matched) {
            activeMatchedGame_ = initialScan.matchedExecutable;
            if (settings_.monitorMode == MonitorMode::FollowGameWindow) {
                activeGameHwnd_ = win32::FindVisibleWindowForExecutables(
                    processMonitor_.GetTargetExecutablesLower()).value_or(nullptr);
            }
        }
    }
    const auto now = GameDetectionPolicy::Clock::now();
    // Advance past startup debounce if a configured game is already running at plugin load.
    gamePolicy_.Evaluate(initialGameRunning, now);
    const auto initialDecision = initialGameRunning
        ? gamePolicy_.Evaluate(true, now + std::chrono::seconds(settings_.startDebounceSeconds))
        : gamePolicy_.Evaluate(false, now);
    overlayVisible_ = initialDecision.shouldBeVisible;
    UpdateVisibilityAndRender();

    overlayHwnd_.store(overlayWindow_.GetHwnd());
    running_.store(true);
    {
        std::lock_guard<std::mutex> lock(startMutex_);
        startComplete_ = true;
        startSuccess_  = true;
    }
    startCv_.notify_all();

    Logger::Instance().Info("OverlayThread", "Overlay UI thread started");

    // Dedicated native message loop (all custom messages & timers route through overlayWindow_ HWND
    // so modal Win32 loops such as MessageBoxW or ComboBox dropdowns never drop messages or block shutdown).
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    running_.store(false);
    overlayHwnd_.store(nullptr);
    if (overlayWindow_.GetHwnd()) {
        KillTimer(overlayWindow_.GetHwnd(), OverlayWindow::kTimerProcessScan);
        KillTimer(overlayWindow_.GetHwnd(), OverlayWindow::kTimerAnimation);
        KillTimer(overlayWindow_.GetHwnd(), OverlayWindow::kTimerConnectionHealth);
    }
    animTimerOn_       = false;
    connHealthTimerOn_ = false;
    settingsWindow_.Destroy();
    overlayWindow_.Destroy();
    if (comInit) {
        CoUninitialize();
    }
    Logger::Instance().Info("OverlayThread", "Overlay UI thread stopped cleanly");
}

void OverlayThread::HandleShutdownRequest() {
    running_.store(false);
    overlayHwnd_.store(nullptr);
    if (overlayWindow_.GetHwnd()) {
        KillTimer(overlayWindow_.GetHwnd(), OverlayWindow::kTimerProcessScan);
        KillTimer(overlayWindow_.GetHwnd(), OverlayWindow::kTimerAnimation);
        KillTimer(overlayWindow_.GetHwnd(), OverlayWindow::kTimerConnectionHealth);
    }
    animTimerOn_       = false;
    connHealthTimerOn_ = false;
    // Destroy SettingsWindow first so any owned modal MessageBoxW or ComboBox loop exits immediately.
    settingsWindow_.Destroy();
    PostQuitMessage(0);
}

void OverlayThread::HandleStateChanged() {
    stateDirty_.store(false);
    snapshot_ = stateStore_.GetSnapshot();
    UpdateVisibilityAndRender();
}

void OverlayThread::HandleToggleVisibility() {
    const bool wasWindowVisible = overlayWindow_.IsVisible();
    gamePolicy_.ApplyManualToggle(wasWindowVisible);
    const auto decision = gamePolicy_.Evaluate(gamePolicy_.IsGameActiveDebounced(), GameDetectionPolicy::Clock::now());
    overlayVisible_ = decision.shouldBeVisible;
    if (!overlayVisible_ && editMode_) {
        editMode_ = false;
        overlayWindow_.ApplyWindowStyles(settings_, editMode_);
    }
    if (!wasWindowVisible && overlayVisible_ && settings_.overlayEnabled && settings_.showConnectionWarning && connectionHealthSampler_) {
        connectionHealthSampler_();
        snapshot_ = stateStore_.GetSnapshot();
    }
    UpdateVisibilityAndRender();
    settingsWindow_.RefreshDiagnostics();
}

void OverlayThread::HandleToggleEditMode() {
    const bool wasWindowVisible = overlayWindow_.IsVisible();
    editMode_ = !editMode_;
    if (editMode_ && !overlayVisible_) {
        gamePolicy_.SetManualOverride(ManualOverride::ForceShow);
        overlayVisible_ = true;
    }
    overlayWindow_.ApplyWindowStyles(settings_, editMode_);
    overlayWindow_.BindActiveState(&settings_, editMode_);
    if (!wasWindowVisible && (overlayVisible_ || editMode_) && settings_.overlayEnabled && settings_.showConnectionWarning && connectionHealthSampler_) {
        connectionHealthSampler_();
        snapshot_ = stateStore_.GetSnapshot();
    }
    UpdateVisibilityAndRender();
    settingsWindow_.RefreshDiagnostics();
}

void OverlayThread::HandleToggleClickThrough() {
    settings_.clickThrough = !settings_.clickThrough;
    settingsStore_.Save(settings_);
    overlayWindow_.ApplyWindowStyles(settings_, editMode_);
    settingsWindow_.RefreshClickThroughControl(settings_.clickThrough);
    Logger::Instance().Info("Behavior", settings_.clickThrough ? "Click-through enabled" : "Click-through disabled");
}

void OverlayThread::HandleOpenSettings() {
    if (connectionHealthSampler_) {
        connectionHealthSampler_();
        snapshot_ = stateStore_.GetSnapshot();
    }
    SettingsWindow::Callbacks cb;
    cb.onApplySettings    = [this](const Settings& next) { HandleApplySettings(next); };
    cb.onRestoreDefaults  = [this]() { HandleRestoreDefaults(); };
    cb.onResetPosition    = [this]() { HandleResetPosition(); };
    cb.onToggleEditMode   = [this]() { HandleToggleEditMode(); };
    cb.onToggleVisibility = [this]() { HandleToggleVisibility(); };
    cb.onQueryDiagnostics = [this]() { return BuildDiagnostics(); };
    cb.onOpenDataFolder   = [this]() {
        const auto dir = settingsStore_.GetDataDirectory();
        ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    };
    settingsWindow_.ShowOrFocus(moduleInstance_, settings_, hotkeyStatus_, std::move(cb));
}

void OverlayThread::HandleApplySettings(const Settings& next) {
    Settings validated = next;
    validated.Validate();

    const bool hotkeysChanged =
        validated.hotkeyToggleVis != settings_.hotkeyToggleVis ||
        validated.hotkeyEditMode  != settings_.hotkeyEditMode  ||
        validated.hotkeyClickThru != settings_.hotkeyClickThru;

    settings_ = validated;
    settingsStore_.Save(settings_);
    stateStore_.SetSortSpeakingFirst(settings_.sortSpeakingFirst);
    stateStore_.SetConnectionHealthThresholds(MakeHealthThresholds(settings_));
    if (settings_.showConnectionWarning && connectionHealthSampler_) {
        connectionHealthSampler_();
    }
    snapshot_ = stateStore_.GetSnapshot();

    processMonitor_.SetConfiguredExecutables(settings_.gameExecutables);
    gamePolicy_.UpdateSettings(settings_, GameDetectionPolicy::Clock::now());

    if (hotkeysChanged) {
        hotkeyStatus_ = overlayWindow_.RegisterConfiguredHotkeys(settings_);
    }

    overlayWindow_.ApplyWindowStyles(settings_, editMode_);

    const auto decision = gamePolicy_.Evaluate(gamePolicy_.IsGameActiveDebounced(), GameDetectionPolicy::Clock::now());
    overlayVisible_ = decision.shouldBeVisible;
    if (!overlayVisible_ && editMode_) {
        editMode_ = false;
        overlayWindow_.ApplyWindowStyles(settings_, editMode_);
    }

    UpdateVisibilityAndRender();
    settingsWindow_.RefreshFromSettings(settings_, hotkeyStatus_);
}

void OverlayThread::HandleRestoreDefaults() {
    HandleApplySettings(Settings::Defaults());
}

void OverlayThread::HandleResetPosition() {
    settings_.monitorMode = MonitorMode::Primary;
    settings_.monitorDeviceName.clear();
    settings_.anchor    = OverlayAnchor::TopLeft;
    settings_.relativeX = 0.02;
    settings_.relativeY = 0.04;
    settingsStore_.Save(settings_);
    UpdateVisibilityAndRender();
    settingsWindow_.RefreshPositionControls(settings_);
}

void OverlayThread::HandleGeometryCommitted(const Settings& updated) {
    settings_.widthPx           = updated.widthPx;
    settings_.maxHeightPx       = updated.maxHeightPx;
    settings_.anchor            = updated.anchor;
    settings_.relativeX         = updated.relativeX;
    settings_.relativeY         = updated.relativeY;
    settings_.monitorMode       = updated.monitorMode;
    settings_.monitorDeviceName = updated.monitorDeviceName;
    settingsStore_.Save(settings_);
    settingsWindow_.RefreshPositionControls(settings_);
}

void OverlayThread::HandleProcessScanTimer() {
    if (!processMonitor_.HasConfiguredExecutables()) {
        if (!activeMatchedGame_.empty() || activeGameHwnd_ != nullptr) {
            activeMatchedGame_.clear();
            activeGameHwnd_ = nullptr;
            settingsWindow_.RefreshDiagnostics();
        }
        return;
    }

    const ProcessScanResult scan = processMonitor_.Scan();
    const bool prevVisible = overlayVisible_;
    const std::string prevGame = activeMatchedGame_;

    activeMatchedGame_ = scan.matched ? scan.matchedExecutable : std::string();
    if (scan.matched && settings_.monitorMode == MonitorMode::FollowGameWindow) {
        const auto hwndOpt = win32::FindVisibleWindowForExecutables(processMonitor_.GetTargetExecutablesLower());
        activeGameHwnd_ = hwndOpt.value_or(nullptr);
    } else {
        activeGameHwnd_ = nullptr;
    }

    const auto decision = gamePolicy_.Evaluate(scan.matched, GameDetectionPolicy::Clock::now());
    overlayVisible_ = decision.shouldBeVisible;

    if (decision.transitionEvent) {
        Logger::Instance().Info("GameDetection",
            decision.gameActive
                ? ("Configured game detected: " + activeMatchedGame_)
                : "All configured games exited");
    }

    if (overlayVisible_ != prevVisible || decision.transitionEvent) {
        if (!overlayVisible_ && editMode_) {
            editMode_ = false;
            overlayWindow_.ApplyWindowStyles(settings_, editMode_);
        }
        if (overlayVisible_ && !prevVisible && settings_.overlayEnabled && settings_.showConnectionWarning && connectionHealthSampler_) {
            connectionHealthSampler_();
            snapshot_ = stateStore_.GetSnapshot();
        }
        UpdateVisibilityAndRender();
    }

    if (prevGame != activeMatchedGame_ || decision.transitionEvent || overlayVisible_ != prevVisible) {
        settingsWindow_.RefreshDiagnostics();
    }
}

void OverlayThread::HandleAnimationTimer() {
    if (!overlayWindow_.IsVisible() || !snapshot_.hasSpeakingMember || !settings_.speakingHighlight || !settings_.speakingPulse) {
        UpdateAnimationTimer();
        return;
    }
    pulsePhase_ += 0.22f;
    if (pulsePhase_ > 6.2831853f) {
        pulsePhase_ -= 6.2831853f;
    }
    overlayWindow_.RenderNow(snapshot_, settings_, editMode_, activeGameHwnd_, pulsePhase_);
}

void OverlayThread::UpdateAnimationTimer() {
    if (!overlayWindow_.GetHwnd()) {
        return;
    }
    const bool needAnim = overlayWindow_.IsVisible() &&
                          snapshot_.hasSpeakingMember &&
                          settings_.speakingHighlight &&
                          settings_.speakingPulse;
    if (needAnim && !animTimerOn_) {
        SetTimer(overlayWindow_.GetHwnd(), OverlayWindow::kTimerAnimation, 50, nullptr); // ~20 fps smooth pulse
        animTimerOn_ = true;
    } else if (!needAnim && animTimerOn_) {
        KillTimer(overlayWindow_.GetHwnd(), OverlayWindow::kTimerAnimation);
        animTimerOn_ = false;
        pulsePhase_  = 0.0f;
    }
}

void OverlayThread::HandleConnectionHealthTimer() {
    if (!overlayWindow_.IsVisible() || !snapshot_.connected || !settings_.showConnectionWarning || !connectionHealthSampler_) {
        UpdateConnectionHealthTimer();
        return;
    }
    connectionHealthSampler_();
}

void OverlayThread::UpdateConnectionHealthTimer() {
    if (!overlayWindow_.GetHwnd()) {
        return;
    }
    const bool needPoll = overlayWindow_.IsVisible() &&
                          snapshot_.connected &&
                          settings_.showConnectionWarning &&
                          static_cast<bool>(connectionHealthSampler_);
    if (needPoll && !connHealthTimerOn_) {
        SetTimer(overlayWindow_.GetHwnd(), OverlayWindow::kTimerConnectionHealth, 2000, nullptr); // 0.5 Hz read-only poll
        connHealthTimerOn_ = true;
    } else if (!needPoll && connHealthTimerOn_) {
        KillTimer(overlayWindow_.GetHwnd(), OverlayWindow::kTimerConnectionHealth);
        connHealthTimerOn_ = false;
    }
}

void OverlayThread::UpdateVisibilityAndRender() {
    const bool manualForcedShow = (gamePolicy_.GetManualOverride() == ManualOverride::ForceShow);
    const bool hideEmpty = (!settings_.showDisconnectedUi && !snapshot_.connected && !editMode_ && !manualForcedShow);
    const bool shouldShow = settings_.overlayEnabled && (overlayVisible_ || editMode_) && !hideEmpty;

    if (!shouldShow) {
        overlayWindow_.SetVisible(false);
        UpdateAnimationTimer();
        UpdateConnectionHealthTimer();
        return;
    }

    overlayWindow_.RenderNow(snapshot_, settings_, editMode_, activeGameHwnd_, pulsePhase_);
    overlayWindow_.SetVisible(true);
    UpdateAnimationTimer();
    UpdateConnectionHealthTimer();
}

DiagnosticsInfo OverlayThread::BuildDiagnostics() const {
    DiagnosticsInfo info;
#ifdef TS3VO_VERSION_STRING
    info.pluginVersion = TS3VO_VERSION_STRING;
#else
    info.pluginVersion = "1.0.0";
#endif
    info.pluginApiVersion = 26;
    info.clientLibVersion = clientVersionProvider_ ? clientVersionProvider_() : "Unknown";
    info.settingsPath     = utf8::ToUtf8(settingsStore_.GetSettingsFilePath().wstring());
    info.logPath          = utf8::ToUtf8(Logger::Instance().GetLogFilePath().wstring());
    info.hotkeyStatus     = hotkeyStatus_.summary;
    info.activeGame       = activeMatchedGame_;
    info.editModeActive   = editMode_;
    info.overlayVisible   = overlayWindow_.IsVisible();
    if (!snapshot_.connected) {
        info.connectionHealth = "Disconnected";
    } else {
        const auto& ch = snapshot_.connectionHealth;
        if (ch.level == ConnectionHealthLevel::Unknown) {
            info.connectionHealth = "Connected (metrics pending)";
        } else {
            const char* lvl = (ch.level == ConnectionHealthLevel::Critical) ? "Critical"
                            : (ch.level == ConnectionHealthLevel::Warning)  ? "Warning"
                                                                            : "Normal";
            std::string detail = lvl;
            detail += " (";
            if (ch.hasPacketLoss) {
                detail += "Loss " + utf8::ToUtf8(FormatPacketLossPercentFixed1(ch.packetLossPct)) + "%";
            }
            if (ch.hasPing) {
                if (ch.hasPacketLoss) detail += ", ";
                detail += "Ping " + std::to_string(ch.pingMs) + " ms";
            }
            detail += ")";
            info.connectionHealth = std::move(detail);
        }
    }
    return info;
}

} // namespace ts3vo
