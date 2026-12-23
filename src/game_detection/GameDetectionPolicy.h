#pragma once

#include "settings/Settings.h"

#include <chrono>
#include <optional>

namespace ts3vo {

enum class ManualOverride {
    None = 0,
    ForceShow,
    ForceHide
};

struct PolicyDecision {
    bool shouldBeVisible = false;
    bool gameActive      = false;
    bool transitionEvent = false; // True when debounced game active state flipped
};

class GameDetectionPolicy {
public:
    using Clock = std::chrono::steady_clock;

    void Initialize(const Settings& settings, Clock::time_point now);
    void UpdateSettings(const Settings& settings, Clock::time_point now);

    // Toggle manual visibility override; clears automatically on next debounced game transition.
    void ApplyManualToggle(bool currentlyVisible);
    void SetManualOverride(ManualOverride overrideMode);
    ManualOverride GetManualOverride() const { return manualOverride_; }

    PolicyDecision Evaluate(bool rawGameRunning, Clock::time_point now);
    bool IsGameActiveDebounced() const { return debouncedGameActive_; }

private:
    bool ComputeVisibility() const;

    bool                            overlayEnabled_      = true;
    StartPolicy                     startPolicy_         = StartPolicy::HiddenUntilGame;
    bool                            autoShowOnGame_      = true;
    bool                            autoHideWhenNoGame_  = true;
    bool                            hasConfiguredGames_  = false;
    std::chrono::milliseconds       startDebounce_{ 1000 };
    std::chrono::milliseconds       exitGrace_{ 5000 };

    bool                                  debouncedGameActive_ = false;
    std::optional<Clock::time_point>      pendingStartSince_;
    std::optional<Clock::time_point>      pendingExitSince_;
    ManualOverride                        manualOverride_      = ManualOverride::None;
    bool                                  autoShownThisSession_ = false;
};

} // namespace ts3vo
