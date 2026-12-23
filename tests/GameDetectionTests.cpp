#include "game_detection/GameDetectionPolicy.h"

#include <chrono>
#include <cstdlib>
#include <iostream>

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::cerr << "FAIL at line " << __LINE__ << ": " #expr << "\n"; \
        std::exit(1); \
    } \
} while (0)

int main() {
    using namespace ts3vo;
    using Clock = GameDetectionPolicy::Clock;

    const auto t0 = Clock::now();
    Settings settings = Settings::Defaults();
    settings.startDebounceSeconds = 2;
    settings.exitGraceSeconds = 5;

    // 1. No configured games: stays hidden under default HiddenUntilGame, manual toggle works.
    GameDetectionPolicy policy;
    policy.Initialize(settings, t0);
    auto d = policy.Evaluate(true, t0);
    CHECK(!d.shouldBeVisible);
    CHECK(!d.gameActive);

    policy.ApplyManualToggle(false);
    d = policy.Evaluate(false, t0 + std::chrono::seconds(1));
    CHECK(d.shouldBeVisible);

    // 2. With configured game: debounce start (2s) and exit grace (5s).
    settings.gameExecutables = { "cs2.exe" };
    policy.Initialize(settings, t0);

    d = policy.Evaluate(true, t0);
    CHECK(!d.gameActive);
    CHECK(!d.shouldBeVisible);

    d = policy.Evaluate(true, t0 + std::chrono::seconds(1));
    CHECK(!d.gameActive); // still debouncing

    d = policy.Evaluate(true, t0 + std::chrono::seconds(2));
    CHECK(d.gameActive);
    CHECK(d.transitionEvent);
    CHECK(d.shouldBeVisible);

    // Manual hide during game stays hidden until game exits and transitions.
    policy.ApplyManualToggle(true);
    d = policy.Evaluate(true, t0 + std::chrono::seconds(3));
    CHECK(!d.shouldBeVisible);

    // Game briefly disappears for 3s (< 5s grace) -> remains active!
    d = policy.Evaluate(false, t0 + std::chrono::seconds(4));
    CHECK(d.gameActive);
    d = policy.Evaluate(false, t0 + std::chrono::seconds(7));
    CHECK(d.gameActive);
    d = policy.Evaluate(true, t0 + std::chrono::seconds(8));
    CHECK(d.gameActive);

    // Game exits for full 5s grace -> transitions to inactive and clears manual override.
    d = policy.Evaluate(false, t0 + std::chrono::seconds(10));
    CHECK(d.gameActive);
    d = policy.Evaluate(false, t0 + std::chrono::seconds(15));
    CHECK(!d.gameActive);
    CHECK(d.transitionEvent);
    CHECK(!d.shouldBeVisible);
    CHECK(policy.GetManualOverride() == ManualOverride::None);

    std::cout << "GameDetectionTests passed.\n";
    return 0;
}
