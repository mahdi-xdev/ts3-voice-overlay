#include "game_detection/GameDetectionPolicy.h"

namespace ts3vo {

void GameDetectionPolicy::Initialize(const Settings& settings, Clock::time_point now) {
    UpdateSettings(settings, now);
    debouncedGameActive_  = false;
    pendingStartSince_.reset();
    pendingExitSince_.reset();
    manualOverride_       = ManualOverride::None;
    autoShownThisSession_ = false;
}

void GameDetectionPolicy::UpdateSettings(const Settings& settings, Clock::time_point) {
    overlayEnabled_     = settings.overlayEnabled;
    startPolicy_        = settings.startPolicy;
    autoShowOnGame_     = settings.autoShowOnGame;
    autoHideWhenNoGame_ = settings.autoHideWhenNoGame;
    hasConfiguredGames_ = !settings.gameExecutables.empty();
    startDebounce_      = std::chrono::seconds(settings.startDebounceSeconds);
    exitGrace_          = std::chrono::seconds(settings.exitGraceSeconds);

    if (!hasConfiguredGames_) {
        debouncedGameActive_ = false;
        pendingStartSince_.reset();
        pendingExitSince_.reset();
    }
}

void GameDetectionPolicy::ApplyManualToggle(bool currentlyVisible) {
    manualOverride_ = currentlyVisible ? ManualOverride::ForceHide : ManualOverride::ForceShow;
}

void GameDetectionPolicy::SetManualOverride(ManualOverride overrideMode) {
    manualOverride_ = overrideMode;
}

PolicyDecision GameDetectionPolicy::Evaluate(bool rawGameRunning, Clock::time_point now) {
    PolicyDecision decision;

    if (!hasConfiguredGames_) {
        pendingStartSince_.reset();
        pendingExitSince_.reset();
        debouncedGameActive_     = false;
        decision.gameActive      = false;
        decision.shouldBeVisible = ComputeVisibility();
        return decision;
    }

    if (rawGameRunning) {
        pendingExitSince_.reset();
        if (!debouncedGameActive_) {
            if (!pendingStartSince_) {
                pendingStartSince_ = now;
            }
            if ((now - *pendingStartSince_) >= startDebounce_) {
                debouncedGameActive_     = true;
                pendingStartSince_.reset();
                decision.transitionEvent = true;
                // Auto transition resets manual override as documented.
                manualOverride_          = ManualOverride::None;
                if (autoShowOnGame_) {
                    autoShownThisSession_ = true;
                }
            }
        }
    } else {
        pendingStartSince_.reset();
        if (debouncedGameActive_) {
            if (!pendingExitSince_) {
                pendingExitSince_ = now;
            }
            if ((now - *pendingExitSince_) >= exitGrace_) {
                debouncedGameActive_     = false;
                pendingExitSince_.reset();
                decision.transitionEvent = true;
                manualOverride_          = ManualOverride::None;
            }
        }
    }

    decision.gameActive      = debouncedGameActive_;
    decision.shouldBeVisible = ComputeVisibility();
    return decision;
}

bool GameDetectionPolicy::ComputeVisibility() const {
    if (!overlayEnabled_) {
        return false;
    }
    if (manualOverride_ == ManualOverride::ForceShow) {
        return true;
    }
    if (manualOverride_ == ManualOverride::ForceHide) {
        return false;
    }

    if (hasConfiguredGames_ && autoShowOnGame_ && debouncedGameActive_) {
        return true;
    }

    if (startPolicy_ == StartPolicy::ShowOnLoad) {
        if (hasConfiguredGames_ && autoHideWhenNoGame_ && autoShownThisSession_ && !debouncedGameActive_) {
            return false;
        }
        return true;
    }

    if (startPolicy_ == StartPolicy::HiddenUntilGame) {
        if (autoShownThisSession_ && !autoHideWhenNoGame_) {
            return true;
        }
        return false;
    }

    // StartPolicy::AlwaysHidden
    return false;
}

} // namespace ts3vo
