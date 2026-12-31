#pragma once

#include "core/StateStore.h"
#include "game_detection/GameDetectionPolicy.h"
#include "game_detection/ProcessMonitor.h"
#include "overlay/OverlayWindow.h"
#include "overlay/SettingsWindow.h"
#include "settings/SettingsStore.h"

#include <Windows.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace ts3vo {

class OverlayThread {
public:
    OverlayThread(StateStore& stateStore, SettingsStore& settingsStore);
    ~OverlayThread();

    void SetClientVersionProvider(std::function<std::string()> provider);
    void SetConnectionHealthSampler(std::function<void()> sampler);
    bool Start(HINSTANCE moduleInstance);
    void Stop();

    void NotifyStateChanged();
    void PostToggleVisibility();
    void PostToggleEditMode();
    void PostOpenSettings();

    bool IsRunning() const { return running_.load(); }

private:
    void ThreadMain(HINSTANCE moduleInstance);
    void HandleShutdownRequest();
    void HandleStateChanged();
    void HandleToggleVisibility();
    void HandleToggleEditMode();
    void HandleToggleClickThrough();
    void HandleOpenSettings();
    void HandleApplySettings(const Settings& next);
    void HandleRestoreDefaults();
    void HandleResetPosition();
    void HandleGeometryCommitted(const Settings& updated);
    void HandleProcessScanTimer();
    void HandleAnimationTimer();
    void HandleConnectionHealthTimer();

    void UpdateVisibilityAndRender();
    void UpdateAnimationTimer();
    void UpdateConnectionHealthTimer();
    DiagnosticsInfo BuildDiagnostics() const;

    StateStore&                  stateStore_;
    SettingsStore&               settingsStore_;
    std::function<std::string()> clientVersionProvider_;
    std::function<void()>        connectionHealthSampler_;

    std::thread             thread_;
    std::mutex              startMutex_;
    std::condition_variable startCv_;
    bool                    startComplete_ = false;
    bool                    startSuccess_  = false;
    std::atomic<HWND>       overlayHwnd_{ nullptr };
    std::atomic<bool>       running_{ false };
    std::atomic<bool>       stateDirty_{ false };

    // Owned exclusively by the UI thread once started:
    HINSTANCE           moduleInstance_ = nullptr;
    Settings            settings_;
    OverlaySnapshot     snapshot_;
    OverlayWindow       overlayWindow_;
    SettingsWindow      settingsWindow_;
    HotkeyStatus        hotkeyStatus_;
    ProcessMonitor      processMonitor_;
    GameDetectionPolicy gamePolicy_;
    std::string         activeMatchedGame_;
    HWND                activeGameHwnd_ = nullptr;
    bool                editMode_       = false;
    bool                overlayVisible_ = false;
    bool                animTimerOn_       = false;
    bool                connHealthTimerOn_ = false;
    float               pulsePhase_        = 0.0f;
};

} // namespace ts3vo
