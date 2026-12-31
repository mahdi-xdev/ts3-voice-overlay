#include "settings/Settings.h"
#include "settings/SettingsStore.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::cerr << "FAIL at line " << __LINE__ << ": " #expr << "\n"; \
        std::exit(1); \
    } \
} while (0)

int main() {
    using namespace ts3vo;

    // 1. Compact responsive v2 defaults.
    Settings defaults = Settings::Defaults();
    CHECK(defaults.schemaVersion == 2);
    CHECK(defaults.overlayEnabled == true);
    CHECK(defaults.autoShowOnGame == true);
    CHECK(defaults.autoHideWhenNoGame == true);
    CHECK(defaults.opacityPercent == 85);
    CHECK(defaults.responsiveWidth == true);
    CHECK(defaults.minWidthPx == 96);
    CHECK(defaults.widthPx == 210);
    CHECK(defaults.maxVisibleMembers == 10);
    CHECK(defaults.rowHeightPx == 26);
    CHECK(defaults.avatarSizePx == 20);
    CHECK(defaults.fontSizePt == 11);
    CHECK(defaults.compactMode == false);
    CHECK(defaults.superCompactMode == false);
    CHECK(defaults.alwaysOnTop == true);
    CHECK(defaults.clickThrough == true);
    CHECK(defaults.showMemberCount == false);
    CHECK(defaults.showChannelName == false);
    CHECK(defaults.speakingHighlight == true);
    CHECK(defaults.showAvatars == true);
    CHECK(defaults.showConnectionWarning == true);
    CHECK(defaults.pingWarningMs == 120);
    CHECK(defaults.pingCriticalMs == 200);
    CHECK(defaults.packetLossWarningPct == 2.0);
    CHECK(defaults.packetLossCriticalPct == 5.0);
    CHECK(defaults.startPolicy == StartPolicy::HiddenUntilGame);

    // 2. Executable normalization & deduplication.
    CHECK(NormalizeExecutableName("  \"C:\\Games\\CS2\\cs2.exe\" ") == "cs2.exe");
    CHECK(NormalizeExecutableName("bad*name?.exe").empty());

    // 3. Round-trip JSON serialization + validation clamping.
    Settings custom = defaults;
    custom.opacityPercent = 999;     // clamped to 100
    custom.widthPx = 50;             // clamped to 120
    custom.maxVisibleMembers = 99;   // clamped to 10
    custom.superCompactMode = true;
    custom.showConnectionWarning = true;
    custom.pingWarningMs = 15;          // clamped to 50
    custom.pingCriticalMs = 40;         // raised to pingWarningMs (50)
    custom.packetLossWarningPct = 0.0;  // clamped to 0.5
    custom.packetLossCriticalPct = 0.2; // raised to packetLossWarningPct (0.5)
    custom.accentColorHex = "not-a-color"; // reset to #22C55E
    custom.gameExecutables = { "CS2.exe", "cs2.exe", "D:\\Games\\valorant.exe" };
    custom.Validate();
    CHECK(custom.opacityPercent == 100);
    CHECK(custom.widthPx == 120);
    CHECK(custom.maxVisibleMembers == 10);
    CHECK(custom.pingWarningMs == 50);
    CHECK(custom.pingCriticalMs == 70); // Keeps distinct 20ms amber Warning tier before Critical
    CHECK(custom.packetLossWarningPct == 0.5);
    CHECK(custom.packetLossCriticalPct == 1.0); // Keeps distinct 0.5% amber Warning tier before Critical
    CHECK(custom.accentColorHex == "#22C55E");
    CHECK(custom.gameExecutables.size() == 2);

    const std::string jsonText = SerializeSettingsJson(custom);
    Settings parsed;
    std::string err;
    CHECK(ParseSettingsJson(jsonText, parsed, err));
    CHECK(parsed == custom);

    // 4. Schema v1 -> v2 migration preserves theme/opacity/position/games while upgrading bulky v1 geometry.
    const std::string legacyV1Json = R"({
      "schema_version": 1,
      "general": { "overlay_enabled": true, "show_member_count": true, "show_channel_name": true, "show_server_name": true },
      "appearance": { "opacity_percent": 42, "width_px": 260, "row_height_px": 54, "avatar_size_px": 40, "font_size_pt": 13, "theme": "slate" },
      "position": { "anchor": "top_right", "relative_x": 0.8, "relative_y": 0.1 },
      "game_detection": { "executables": ["cs2.exe"] }
    })";
    Settings migrated;
    CHECK(ParseSettingsJson(legacyV1Json, migrated, err));
    CHECK(migrated.schemaVersion == 2);
    CHECK(migrated.opacityPercent == 42);
    CHECK(migrated.theme == ThemePreset::Slate);
    CHECK(migrated.anchor == OverlayAnchor::TopRight);
    CHECK(migrated.gameExecutables.size() == 1);
    CHECK(migrated.responsiveWidth == true);
    CHECK(migrated.maxVisibleMembers == 10);
    CHECK(migrated.rowHeightPx == 26);
    CHECK(migrated.avatarSizePx == 20);
    CHECK(migrated.showChannelName == false);
    CHECK(migrated.showMemberCount == false);
    CHECK(migrated.superCompactMode == false);

    // Older v2 JSON without "super_compact_mode" preserves all other fields and defaults safely to false.
    const std::string legacyV2Json = R"({
      "schema_version": 2,
      "appearance": { "opacity_percent": 77, "compact_mode": true, "show_avatars": true }
    })";
    Settings parsedV2;
    CHECK(ParseSettingsJson(legacyV2Json, parsedV2, err));
    CHECK(parsedV2.opacityPercent == 77);
    CHECK(parsedV2.compactMode == true);
    CHECK(parsedV2.superCompactMode == false);
    CHECK(parsedV2.showConnectionWarning == true);
    CHECK(parsedV2.pingWarningMs == 120);
    CHECK(parsedV2.packetLossWarningPct == 2.0);

    // 5. Atomic save + malformed file recovery in a temp folder.
    const auto tempDir = std::filesystem::temp_directory_path() / L"ts3vo_settings_unit_test";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir, ec);

    {
        SettingsStore store(tempDir);
        CHECK(store.Save(custom));
        auto reloaded = store.Load();
        CHECK(reloaded.loadedFromFile);
        CHECK(!reloaded.recoveredCorrupt);
        CHECK(reloaded.settings == custom);
    }

    {
        std::ofstream bad(tempDir / L"settings.json", std::ios::binary | std::ios::trunc);
        bad << "{ broken json!!!";
        bad.close();

        SettingsStore store(tempDir);
        auto recovered = store.Load();
        CHECK(recovered.recoveredCorrupt);
        CHECK(!recovered.backupPath.empty());
        CHECK(std::filesystem::exists(recovered.backupPath));
        CHECK(recovered.settings == Settings::Defaults());
    }

    std::filesystem::remove_all(tempDir, ec);
    std::cout << "SettingsTests passed.\n";
    return 0;
}
