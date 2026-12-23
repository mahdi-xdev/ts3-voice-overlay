#pragma once

#include "plugin/PluginContext.h"

#include <Windows.h>

#include <cstdint>
#include <memory>
#include <string>

namespace ts3vo::plugin {

constexpr int kPluginApiVersion = 26;

enum MenuId : int {
    kMenuToggleOverlay  = 1,
    kMenuToggleEditMode = 2,
    kMenuOpenSettings   = 3
};

void SetModuleInstance(HINSTANCE instance);
void SetFunctionPointers(const TS3Functions& funcs);
void RegisterPluginId(const char* id);

int  Initialize();
void Shutdown();

void OpenSettings();
void HandleMenuItem(int menuItemId);

std::shared_ptr<PluginContext> AcquireContext();

} // namespace ts3vo::plugin
