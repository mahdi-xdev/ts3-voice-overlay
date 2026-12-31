#pragma once

#include "overlay/OverlayWindow.h"
#include "settings/Settings.h"

#include <Windows.h>

#include <functional>
#include <string>
#include <vector>

namespace ts3vo {

struct DiagnosticsInfo {
    std::string pluginVersion;
    int         pluginApiVersion = 26;
    std::string clientLibVersion;
    std::string settingsPath;
    std::string logPath;
    std::string hotkeyStatus;
    std::string activeGame;
    std::string connectionHealth;
    bool        editModeActive = false;
    bool        overlayVisible = false;
};

class SettingsWindow {
public:
    struct Callbacks {
        std::function<void(const Settings& newSettings)> onApplySettings;
        std::function<void()>                            onRestoreDefaults;
        std::function<void()>                            onResetPosition;
        std::function<void()>                            onToggleEditMode;
        std::function<void()>                            onToggleVisibility;
        std::function<DiagnosticsInfo()>                 onQueryDiagnostics;
        std::function<void()>                            onOpenDataFolder;
    };

    SettingsWindow() = default;
    ~SettingsWindow();

    bool ShowOrFocus(HINSTANCE instance,
                     const Settings& currentSettings,
                     const HotkeyStatus& hotkeyStatus,
                     Callbacks callbacks);
    void Destroy();
    void RefreshFromSettings(const Settings& settings, const HotkeyStatus& hotkeyStatus);
    void RefreshPositionControls(const Settings& settings);
    void RefreshClickThroughControl(bool clickThrough);
    void RefreshDiagnostics();
    HWND GetHwnd() const { return hwnd_; }
    bool IsOpen() const { return hwnd_ != nullptr; }

private:
    static LRESULT CALLBACK WindowProcSetup(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK WindowProcThunk(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK HotkeyEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR subId, DWORD_PTR refData);

    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void ReleaseGdiResources();
    void BuildControls();
    void LayoutControls();
    void ShowTabPage(int tabIndex);
    void PopulateMonitors();
    void PopulateRunningProcesses();
    void LoadSettingsIntoControls(const Settings& s);
    bool ReadControlsIntoSettings(Settings& outSettings, std::wstring& outError) const;
    void UpdateOpacityLabel();
    void UpdateGameHintVisibility();
    void UpdateHotkeyStatusText();
    void HandleHotkeyKeyDown(int controlId, WPARAM vk);

    int S(int px) const;
    HWND AddControl(const wchar_t* cls, const wchar_t* text, DWORD style, DWORD exStyle,
                    int x, int y, int w, int h, int id, int tabPage);
    void RegisterPageControl(int tabPage, HWND ctrl);

    struct PageControl {
        int  tabPage = -1; // -1 = always visible
        HWND hwnd    = nullptr;
    };

    HWND                       hwnd_            = nullptr;
    HINSTANCE                  instance_        = nullptr;
    HFONT                      font_            = nullptr;
    HFONT                      fontBold_        = nullptr;
    HBRUSH                     bgBrush_         = nullptr;
    int                        dpi_             = 96;
    int                        activeTab_       = 0;
    bool                       classRegistered_ = false;
    bool                       initializing_    = false;

    Settings                   workingSettings_;
    HotkeyStatus               hotkeyStatus_;
    Callbacks                  callbacks_;
    std::vector<PageControl>   pageControls_;
    std::vector<std::string>   monitorDevices_;
    HWND                       tabCtrl_         = nullptr;
    HWND                       statusBar_       = nullptr;
};

} // namespace ts3vo
