#include "core/StateStore.h"
#include "core/UserState.h"
#include "overlay/OverlayLayout.h"

#include <clocale>
#include <cstdlib>
#include <iostream>
#include <string>

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::cerr << "FAIL at line " << __LINE__ << ": " #expr << "\n"; \
        std::exit(1); \
    } \
} while (0)

int main() {
    using namespace ts3vo;

    StateStore store;
    int notifyCount = 0;
    store.SetNotifyCallback([&]() { ++notifyCount; });

    // Multi-server isolation: handler 1 and handler 2 must never mix members.
    MemberState self1{ 10, "Alice Smith", "", 0, false, false, false, TriState::False, TriState::False, TriState::False };
    MemberState bob1{ 11, "Bob", "", 0, false, false, false, TriState::True, TriState::Unknown, TriState::False };
    store.SetConnectionEstablished(1, "Server Alpha", 10, 100, "Lobby", { self1, bob1 });

    MemberState self2{ 20, "Alice Tab2", "", 0, false, false, false, TriState::False, TriState::False, TriState::False };
    MemberState eve2{ 21, "Eve", "", 0, false, false, false, TriState::False, TriState::True, TriState::False };
    store.SetConnectionEstablished(2, "Server Beta", 20, 200, "Squad", { self2, eve2 });

    store.SetCurrentTabHandler(1);
    auto snap1 = store.GetSnapshot();
    CHECK(snap1.connected);
    CHECK(snap1.inChannel);
    CHECK(snap1.activeHandlerId == 1);
    CHECK(snap1.members.size() == 2);
    CHECK(snap1.connections.size() == 2);
    CHECK(snap1.members[0].isSelf == true);
    CHECK(snap1.members[1].inputMuted == TriState::True);
    CHECK(snap1.members[1].outputMuted == TriState::Unknown);

    // Switch tab to handler 2 -> strictly shows handler 2 members only.
    store.SetCurrentTabHandler(2);
    auto snap2 = store.GetSnapshot();
    CHECK(snap2.activeHandlerId == 2);
    CHECK(snap2.channelName == "Squad");
    CHECK(snap2.members.size() == 2);
    CHECK(snap2.members[1].nickname == "Eve");

    // STATUS_TALKING_WHILE_DISABLED must be ignored for remote users!
    store.UpdateMemberTalkStatus(2, 21, false, true);
    snap2 = store.GetSnapshot();
    CHECK(snap2.members[1].talkingWhileDisabled == false);
    CHECK(snap2.members[1].isSpeaking == false);

    // Allowed for local self client.
    store.UpdateMemberTalkStatus(2, 20, false, true);
    snap2 = store.GetSnapshot();
    CHECK(snap2.members[0].talkingWhileDisabled == true);
    CHECK(snap2.hasSpeakingMember == true);

    // Speaking sorting preserves relative order inside speaking / non-speaking groups.
    store.SetCurrentTabHandler(1);
    MemberState charlie{ 12, "Charlie", "", 0, false, false, false, TriState::False, TriState::False, TriState::False };
    store.UpsertChannelMember(1, charlie);
    store.UpdateMemberTalkStatus(1, 12, true, false);
    snap1 = store.GetSnapshot();
    CHECK(snap1.members.size() == 3);
    CHECK(snap1.members[0].clientId == 12); // Charlie speaking -> first
    CHECK(snap1.members[1].clientId == 10); // Alice preserved order
    CHECK(snap1.members[2].clientId == 11); // Bob preserved order

    // Same-channel refresh preserves joinOrder of existing members even if SDK returns reverse order,
    // AND advances nextJoinOrder_ so newly arriving joiners (even with lower clientIds) append at the end!
    store.UpdateMemberTalkStatus(1, 12, false, false);
    MemberState daveNewLowId{ 5, "DaveNew", "", 0, false, false, false, TriState::False, TriState::False, TriState::False };
    store.SetChannelSnapshot(1, 100, "Lobby", { daveNewLowId, charlie, bob1, self1 });
    snap1 = store.GetSnapshot();
    CHECK(snap1.members.size() == 4);
    CHECK(snap1.members[0].clientId == 10); // Alice still first
    CHECK(snap1.members[1].clientId == 11); // Bob still second
    CHECK(snap1.members[2].clientId == 12); // Charlie still third
    CHECK(snap1.members[3].clientId == 5);  // Newly discovered Dave appended fourth (not first!)

    MemberState eveNewLowestId{ 3, "EveAfterRefresh", "", 0, false, false, false, TriState::False, TriState::False, TriState::False };
    store.UpsertChannelMember(1, eveNewLowestId);
    snap1 = store.GetSnapshot();
    CHECK(snap1.members.size() == 5);
    CHECK(snap1.members[4].clientId == 3);  // Subsequent UpsertChannelMember also appends fifth!

    // Channel switch clears stale speaking state.
    store.UpdateMemberTalkStatus(1, 10, true, false);
    store.SetChannelSnapshot(1, 101, "Match Room", { self1 });
    snap1 = store.GetSnapshot();
    CHECK(snap1.channelId == 101);
    CHECK(snap1.members.size() == 1);
    CHECK(!snap1.hasSpeakingMember);

    // Disconnect handler 1 -> falls back deterministically to connected handler 2.
    store.SetConnectionDisconnected(1);
    snap1 = store.GetSnapshot();
    CHECK(snap1.connected);
    CHECK(snap1.activeHandlerId == 2);

    // Regression: Active tab with higher handlerId (3) disconnects while background tab (2) stays connected,
    // then reconnects in tab 3 without tab switch -> activeHandlerId must return to 3!
    store.SetConnectionEstablished(3, "Server Gamma", 30, 300, "Main", { MemberState{ 30, "Self3" } });
    store.SetCurrentTabHandler(3);
    CHECK(store.GetSnapshot().activeHandlerId == 3);
    store.SetConnectionDisconnected(3);
    CHECK(store.GetSnapshot().activeHandlerId == 2); // falls back to background tab 2 while 3 is offline
    // Late SetChannelSnapshot on disconnected handler 3 must be ignored (no zombie connection).
    store.SetChannelSnapshot(3, 300, "Zombie", { MemberState{ 30, "Self3" } });
    CHECK(store.GetSnapshot().activeHandlerId == 2);
    // Reconnect in tab 3 -> immediately becomes active again!
    store.SetConnectionEstablished(3, "Server Gamma", 30, 300, "Main", { MemberState{ 30, "Self3" } });
    CHECK(store.GetSnapshot().activeHandlerId == 3);

    store.SetConnectionDisconnected(2);
    store.SetConnectionDisconnected(3);
    snap1 = store.GetSnapshot();
    CHECK(!snap1.connected);
    CHECK(snap1.members.empty());

    // Regression: OverlayLayout prevents vertical clipping in compact mode with large font size.
    Settings bigFont = Settings::Defaults();
    bigFont.compactMode = true;
    bigFont.fontSizePt = 18;
    OverlaySnapshot layoutSnap;
    layoutSnap.connected = true;
    layoutSnap.inChannel = true;
    layoutSnap.members = { self1 };
    const auto computed = ComputeOverlayLayout(layoutSnap, bigFont, 96, false);
    CHECK(computed.rows.size() == 1);
    CHECK(computed.rows[0].rowRect.Height() >= 27.0f);

    // Responsive auto-width: short name produces tight frame, long name expands up to max width cap,
    // and speaking state NEVER causes horizontal width jitter.
    Settings respSettings = Settings::Defaults();
    OverlaySnapshot shortSnap;
    shortSnap.connected = true;
    shortSnap.inChannel = true;
    shortSnap.members = { MemberState{ 1, "Ali", "", 1, true, false, false, TriState::False, TriState::False, TriState::False } };
    const auto shortIdleLayout = ComputeOverlayLayout(shortSnap, respSettings, 96, false);
    CHECK(shortIdleLayout.width <= 115.0f);
    CHECK(shortIdleLayout.height <= 42.0f);

    shortSnap.members[0].isSpeaking = true;
    const auto shortSpeakLayout = ComputeOverlayLayout(shortSnap, respSettings, 96, false);
    CHECK(shortSpeakLayout.width == shortIdleLayout.width); // Zero width jitter while speaking!

    OverlaySnapshot longSnap = shortSnap;
    longSnap.members[0].nickname = "Commander_Shepard_With_A_Very_Long_Nickname";
    const auto longLayout = ComputeOverlayLayout(longSnap, respSettings, 96, false);
    CHECK(longLayout.width > shortIdleLayout.width);
    CHECK(longLayout.width <= static_cast<float>(respSettings.widthPx));

    // Responsive auto-height: scales from 1 up to 10 members maximum, capping 13 members at 10 + overflow.
    OverlaySnapshot manySnap;
    manySnap.connected = true;
    manySnap.inChannel = true;
    for (std::uint16_t i = 1; i <= 10; ++i) {
        manySnap.members.push_back(MemberState{ i, "Player" + std::to_string(i), "", i, (i == 1), false, false,
                                                TriState::False, TriState::False, TriState::False });
    }
    const auto tenLayout = ComputeOverlayLayout(manySnap, respSettings, 96, false);
    CHECK(tenLayout.rows.size() == 10);
    CHECK(tenLayout.hiddenOverflowCount == 0);
    CHECK(!tenLayout.showFooter);
    CHECK(tenLayout.height > shortIdleLayout.height);

    for (std::uint16_t i = 11; i <= 13; ++i) {
        manySnap.members.push_back(MemberState{ i, "Player" + std::to_string(i), "", i, false, false, false,
                                                TriState::False, TriState::False, TriState::False });
    }
    const auto thirteenLayout = ComputeOverlayLayout(manySnap, respSettings, 96, false);
    CHECK(thirteenLayout.rows.size() == 10); // Strictly capped at 10!
    CHECK(thirteenLayout.hiddenOverflowCount == 3);
    CHECK(thirteenLayout.showFooter); // Shows "+3 more" indicator

    // Super-compact mode: hides avatars (uses small status dot), shrinks geometry even tighter,
    // hides dividers outside Edit Mode, and preserves a draggable Edit Mode bar.
    Settings superSettings = Settings::Defaults();
    superSettings.superCompactMode = true;
    superSettings.showAvatars = true; // Must be overridden by superCompactMode
    superSettings.showChannelName = true;
    superSettings.showMemberCount = true;
    const auto shortSuperLayout = ComputeOverlayLayout(shortSnap, superSettings, 96, false);
    CHECK(shortSuperLayout.width < shortIdleLayout.width);
    CHECK(shortSuperLayout.height <= 42.0f);
    CHECK(shortSuperLayout.rows.size() == 1);
    CHECK(shortSuperLayout.rows[0].avatarRect.Width() <= 6.5f);
    CHECK(!shortSuperLayout.showHeaderDivider);
    CHECK(!shortSuperLayout.showFooterDivider);

    const auto editSuperLayout = ComputeOverlayLayout(shortSnap, superSettings, 96, true);
    CHECK(editSuperLayout.showHeaderBar);
    CHECK(editSuperLayout.width >= 146.0f);

    // Privacy recording indicator (CLIENT_IS_RECORDING):
    // Defaults to Unknown, updates cleanly without spurious notifications, clears on channel switch,
    // and never overlaps text or mute/deafen icons in either normal or super-compact mode.
    MemberState recMember{ 40, "Streamer", "", 0, false, false, false, TriState::True, TriState::True, TriState::False };
    CHECK(recMember.isRecording == TriState::Unknown);
    store.SetConnectionEstablished(4, "Privacy Test", 40, 400, "Voice", { recMember });
    store.SetCurrentTabHandler(4);
    auto recSnap = store.GetSnapshot();
    CHECK(!recSnap.hasRecordingMember);

    const int beforeRecNotify = notifyCount;
    store.UpdateMemberRecording(4, 40, TriState::True);
    recSnap = store.GetSnapshot();
    CHECK(recSnap.hasRecordingMember);
    CHECK(recSnap.members[0].isRecording == TriState::True);
    CHECK(notifyCount == beforeRecNotify + 1);

    // Duplicate update must not fire a redundant UI notification.
    store.UpdateMemberRecording(4, 40, TriState::True);
    CHECK(notifyCount == beforeRecNotify + 1);

    // Layout: outputMuted + inputMuted + recording == True => 3 distinct non-overlapping slots!
    const auto recNormalLayout = ComputeOverlayLayout(recSnap, respSettings, 96, false);
    CHECK(recNormalLayout.rows.size() == 1);
    const auto& rNorm = recNormalLayout.rows[0];
    CHECK(rNorm.isRecording);
    CHECK(rNorm.recordingDotRect.Width() >= 6.0f);
    CHECK(rNorm.iconCount == 2);
    CHECK(rNorm.textRect.right <= rNorm.secondaryIconRect.left);
    CHECK(rNorm.secondaryIconRect.right <= rNorm.statusIconRect.left);
    CHECK(rNorm.statusIconRect.right <= rNorm.recordingDotRect.left);
    CHECK(rNorm.recordingDotRect.right <= rNorm.rowRect.right);

    // Recording dot in Super-Compact mode also fits without overlap.
    const auto recSuperLayout = ComputeOverlayLayout(recSnap, superSettings, 96, false);
    const auto& rSup = recSuperLayout.rows[0];
    CHECK(rSup.isRecording);
    CHECK(rSup.recordingDotRect.Width() >= 5.0f);
    CHECK(rSup.textRect.right <= rSup.secondaryIconRect.left);
    CHECK(rSup.statusIconRect.right <= rSup.recordingDotRect.left);

    // Non-recording row reserves 0 extra width for recordingDotRect.
    store.UpdateMemberRecording(4, 40, TriState::False);
    recSnap = store.GetSnapshot();
    CHECK(!recSnap.hasRecordingMember);
    const auto noRecLayout = ComputeOverlayLayout(recSnap, respSettings, 96, false);
    CHECK(!noRecLayout.rows[0].isRecording);
    CHECK(noRecLayout.rows[0].recordingDotRect.Width() == 0.0f);
    CHECK(noRecLayout.width < recNormalLayout.width);

    // Recording with Unknown mute properties must keep Unknown icon visible alongside the red dot.
    MemberState unknownMuteRec{ 41, "UnknownRec", "", 0, false, false, false,
                                TriState::Unknown, TriState::Unknown, TriState::Unknown, TriState::True };
    OverlaySnapshot unknownSnap;
    unknownSnap.connected = true;
    unknownSnap.inChannel = true;
    unknownSnap.members   = { unknownMuteRec };
    const auto unknownRecLayout = ComputeOverlayLayout(unknownSnap, respSettings, 96, false);
    CHECK(unknownRecLayout.rows[0].isRecording);
    CHECK(unknownRecLayout.rows[0].iconCount == 1);
    CHECK(unknownRecLayout.rows[0].statusIconRect.right <= unknownRecLayout.rows[0].recordingDotRect.left);

    // Hardware disconnected/disabled indicator (CLIENT_INPUT_HARDWARE / CLIENT_OUTPUT_HARDWARE):
    // Inverted SDK polarity: TriState::False (0) == no device open, TriState::True (1) == healthy!
    MemberState hwMember{ 45, "HeadsetUser", "", 0, false, false, false,
                          TriState::False, TriState::False, TriState::False, TriState::False };
    CHECK(hwMember.inputHardware == TriState::Unknown);
    CHECK(hwMember.outputHardware == TriState::Unknown);
    CHECK(ResolveMemberIcons(hwMember).count == 0);

    // Healthy open hardware + unmuted => 0 icons, 0 extra width.
    hwMember.inputHardware  = TriState::True;
    hwMember.outputHardware = TriState::True;
    CHECK(ResolveMemberIcons(hwMember).count == 0);

    // Mic unplugged only => 1 icon (MicHardwareOff), even if soft-mute is also set.
    hwMember.inputHardware = TriState::False;
    hwMember.inputMuted    = TriState::True;
    auto hwPlan = ResolveMemberIcons(hwMember);
    CHECK(hwPlan.count == 1);
    CHECK(hwPlan.primary == MemberIconKind::MicHardwareOff);

    // Output unplugged + mic soft-muted (mic hardware open) => OutputHardwareOff + MicMuted.
    hwMember.inputHardware  = TriState::True;
    hwMember.outputHardware = TriState::False;
    hwPlan = ResolveMemberIcons(hwMember);
    CHECK(hwPlan.count == 2);
    CHECK(hwPlan.primary == MemberIconKind::OutputHardwareOff);
    CHECK(hwPlan.secondary == MemberIconKind::MicMuted);

    // Both unplugged + soft-muted => hardware-off overrides both soft-mutes cleanly.
    hwMember.inputHardware  = TriState::False;
    hwMember.outputMuted    = TriState::True;
    hwPlan = ResolveMemberIcons(hwMember);
    CHECK(hwPlan.count == 2);
    CHECK(hwPlan.primary == MemberIconKind::OutputHardwareOff);
    CHECK(hwPlan.secondary == MemberIconKind::MicHardwareOff);

    // Unknown mute flags + known disabled mic hardware => shows MicHardwareOff (not Unknown).
    MemberState hwOnly{ 46, "NoMic", "", 0, false, false, false,
                        TriState::Unknown, TriState::Unknown, TriState::Unknown, TriState::False,
                        TriState::False, TriState::Unknown };
    hwPlan = ResolveMemberIcons(hwOnly);
    CHECK(hwPlan.count == 1);
    CHECK(hwPlan.primary == MemberIconKind::MicHardwareOff);

    // StateStore hardware update notifications (no duplicate notify) + 3-slot non-overlap with recording dot.
    store.SetConnectionEstablished(8, "HwTest", 45, 800, "Voice", { hwMember });
    store.SetCurrentTabHandler(8);
    const int beforeHwNotify = notifyCount;
    store.UpdateMemberHardware(8, 45, TriState::False, TriState::False);
    CHECK(notifyCount == beforeHwNotify); // Unchanged -> no redundant notify
    store.UpdateMemberHardware(8, 45, TriState::True, TriState::True);
    CHECK(notifyCount == beforeHwNotify + 1);
    store.UpdateMemberInputHardware(8, 45, TriState::False);
    CHECK(notifyCount == beforeHwNotify + 2);
    CHECK(store.GetSnapshot().members[0].inputHardware == TriState::False);
    CHECK(store.GetSnapshot().members[0].outputHardware == TriState::True);
    store.UpdateMemberInputHardware(8, 45, TriState::False);
    CHECK(notifyCount == beforeHwNotify + 2); // Unchanged single-axis -> 0 duplicate notify
    store.UpdateMemberOutputHardware(8, 45, TriState::False);
    CHECK(notifyCount == beforeHwNotify + 3);
    CHECK(store.GetSnapshot().members[0].outputHardware == TriState::False);
    store.UpdateMemberRecording(8, 45, TriState::True);
    const auto hwRecLay = ComputeOverlayLayout(store.GetSnapshot(), respSettings, 96, false);
    CHECK(hwRecLay.rows[0].iconCount == 2);
    CHECK(hwRecLay.rows[0].isRecording);
    CHECK(hwRecLay.rows[0].textRect.right <= hwRecLay.rows[0].secondaryIconRect.left);
    CHECK(hwRecLay.rows[0].secondaryIconRect.right <= hwRecLay.rows[0].statusIconRect.left);
    CHECK(hwRecLay.rows[0].statusIconRect.right <= hwRecLay.rows[0].recordingDotRect.left);
    store.SetChannelSnapshot(8, 801, "Other", { MemberState{ 45, "HeadsetUser" } });
    CHECK(store.GetSnapshot().members[0].inputHardware == TriState::Unknown);
    CHECK(store.GetSnapshot().members[0].outputHardware == TriState::Unknown);
    store.SetConnectionDisconnected(8);

    // Channel switch clears stale recording state.
    store.UpdateMemberRecording(4, 40, TriState::True);
    store.SetChannelSnapshot(4, 401, "Other", { MemberState{ 40, "Streamer" } });
    CHECK(!store.GetSnapshot().hasRecordingMember);
    store.SetConnectionDisconnected(4);

    // Exhaustive combinatorial layout & non-overlap matrix:
    // All 729 (3^6) TriState combinations of (inputMuted, outputMuted, outputOnlyMuted, isRecording,
    // inputHardware, outputHardware) across multiple DPIs, modes (normal, ultra-compact, super-compact,
    // edit mode), extreme narrow width (widthPx=120 + avatarSizePx=48 + fontSizePt=18), and RTL/UTF-8 nicknames.
    const TriState triValues[3] = { TriState::Unknown, TriState::False, TriState::True };
    const UINT dpis[5] = { 72, 96, 120, 144, 192 };

    Settings extremeNarrow = Settings::Defaults();
    extremeNarrow.widthPx = 120;
    extremeNarrow.rowHeightPx = 54;
    extremeNarrow.avatarSizePx = 48;
    extremeNarrow.fontSizePt = 18;
    extremeNarrow.showChannelName = true;
    extremeNarrow.showServerName = true;
    extremeNarrow.showMemberCount = true;
    extremeNarrow.Validate();

    Settings ultraCompactCfg = Settings::Defaults();
    ultraCompactCfg.compactMode = true;

    const Settings configs[4] = { respSettings, ultraCompactCfg, superSettings, extremeNarrow };
    const char* testNames[3] = { "A", "کاربر_استریمر_تست", "Commander_Very_Long_Username_1234567890" };

    for (const auto& cfg : configs) {
        for (UINT dpi : dpis) {
            for (int editIdx = 0; editIdx < 2; ++editIdx) {
                const bool isEdit = (editIdx == 1);
                for (int ni = 0; ni < 3; ++ni) {
                    for (TriState inM : triValues) {
                        for (TriState outM : triValues) {
                            for (TriState outOnlyM : triValues) {
                                for (TriState recS : triValues) {
                                    for (TriState inHw : triValues) {
                                        for (TriState outHw : triValues) {
                                            MemberState m{ 77, testNames[ni], "", 1, true, false, false,
                                                           inM, outM, outOnlyM, recS, inHw, outHw };
                                            OverlaySnapshot s;
                                            s.connected   = true;
                                            s.inChannel   = true;
                                            s.serverName  = "TestServer";
                                            s.channelName = "کانال صوتی";
                                            s.members     = { m };

                                            const auto layIdle = ComputeOverlayLayout(s, cfg, dpi, isEdit);
                                            CHECK(layIdle.width > 0.0f);
                                            CHECK(layIdle.height > 0.0f);
                                            CHECK(layIdle.rows.size() == 1);

                                            const auto& row = layIdle.rows[0];
                                            CHECK(row.iconCount == ResolveMemberIcons(m).count);
                                            CHECK(row.rowRect.left >= 0.0f);
                                            CHECK(row.rowRect.right <= layIdle.width + 0.01f);
                                            CHECK(row.rowRect.bottom <= layIdle.height + 0.01f);
                                            CHECK(row.avatarRect.left >= row.rowRect.left - 0.01f);
                                            CHECK(row.avatarRect.right <= row.textRect.left + 0.01f);
                                            CHECK(row.textRect.left <= row.textRect.right + 0.01f);

                                            float rightBound = row.rowRect.right;
                                            if (recS == TriState::True) {
                                                CHECK(row.isRecording);
                                                CHECK(row.recordingDotRect.Width() >= 4.0f);
                                                CHECK(row.recordingDotRect.right <= row.rowRect.right + 0.01f);
                                                rightBound = row.recordingDotRect.left;
                                            } else {
                                                CHECK(!row.isRecording);
                                                CHECK(row.recordingDotRect.Width() == 0.0f);
                                            }

                                            if (row.iconCount >= 1) {
                                                CHECK(row.statusIconRect.Width() >= 8.0f);
                                                CHECK(row.statusIconRect.right <= rightBound + 0.01f);
                                                rightBound = row.statusIconRect.left;
                                            }
                                            if (row.iconCount >= 2) {
                                                CHECK(row.secondaryIconRect.Width() >= 8.0f);
                                                CHECK(row.secondaryIconRect.right <= rightBound + 0.01f);
                                                rightBound = row.secondaryIconRect.left;
                                            }
                                            // Strict non-overlap: textRect must never cross into any icon or recording dot!
                                            CHECK(row.textRect.right <= rightBound + 0.01f);

                                            // Zero horizontal width jitter when toggling speaking or talkingWhileDisabled!
                                            s.members[0].isSpeaking = true;
                                            const auto laySpeak = ComputeOverlayLayout(s, cfg, dpi, isEdit);
                                            CHECK(laySpeak.width == layIdle.width);

                                            s.members[0].isSpeaking = false;
                                            s.members[0].talkingWhileDisabled = true;
                                            const auto layDisabledTalk = ComputeOverlayLayout(s, cfg, dpi, isEdit);
                                            CHECK(layDisabledTalk.width == layIdle.width);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Initials & deterministic fallback colors
    CHECK(BuildInitials("Alice Smith") == L"AS");
    CHECK(BuildInitials("  solo ") == L"S");
    CHECK(BuildInitials("") == L"?");
    CHECK(PickAvatarFallbackColor("Bob", 11) == PickAvatarFallbackColor("Bob", 11));
    CHECK(notifyCount > 0);

    // Self connection health (packet loss & ping warning indicator):
    // - Healthy updates must NOT fire redundant UI notifications
    // - Invalid/NaN/1e21 glitch samples are safely ignored as unavailable
    // - Packet loss prioritized over ping; distinct bottom strip adds 0px overhead when healthy
    ConnectionHealthThresholds thr{ 120, 200, 2.0, 5.0 };
    CHECK(EvaluateConnectionHealth(false, 0, false, 0.0, thr).level == ConnectionHealthLevel::Unknown);
    CHECK(EvaluateConnectionHealth(true, 999999, true, 1e21, thr).level == ConnectionHealthLevel::Unknown);
    CHECK(EvaluateConnectionHealth(true, 40, true, 0.2, thr).level == ConnectionHealthLevel::Normal);

    const auto warnLoss = EvaluateConnectionHealth(true, 45, true, 3.2, thr);
    CHECK(warnLoss.level == ConnectionHealthLevel::Warning);
    CHECK(warnLoss.lossWarning && !warnLoss.lossCritical && !warnLoss.pingWarning);
    CHECK(FormatConnectionAlertText(warnLoss) == L"PL 3.2%");

    const auto warnPing = EvaluateConnectionHealth(true, 155, true, 0.4, thr);
    CHECK(warnPing.level == ConnectionHealthLevel::Warning);
    CHECK(warnPing.pingWarning && !warnPing.lossWarning);
    CHECK(FormatConnectionAlertText(warnPing) == L"155ms");

    const auto critBoth = EvaluateConnectionHealth(true, 1250, true, 12.4, thr);
    CHECK(critBoth.level == ConnectionHealthLevel::Critical);
    CHECK(critBoth.lossCritical && critBoth.pingCritical);
    CHECK(FormatConnectionAlertText(critBoth) == L"12% \u00B7 999+ms");

    // 10% boundary continuity & comma-decimal LC_NUMERIC immunity (e.g. inside Qt host process):
    const char* prevLocale = std::setlocale(LC_NUMERIC, nullptr);
    const std::string savedLocale = prevLocale ? prevLocale : "C";
    std::setlocale(LC_NUMERIC, "de_DE.UTF-8"); // May succeed on Windows 10/11 UCRT; safe either way
    CHECK(FormatPacketLossPercentFixed1(3.2) == L"3.2");
    CHECK(FormatConnectionAlertText(EvaluateConnectionHealth(true, 40, true, 9.94, thr)) == L"PL 9.9%");
    CHECK(FormatConnectionAlertText(EvaluateConnectionHealth(true, 40, true, 9.96, thr)) == L"PL 10%");
    CHECK(FormatConnectionAlertText(EvaluateConnectionHealth(true, 40, true, 10.01, thr)) == L"PL 10%");
    CHECK(FormatConnectionAlertText(EvaluateConnectionHealth(true, 40, true, 99.9, thr)) == L"PL 100%");
    std::setlocale(LC_NUMERIC, savedLocale.c_str());

    // StateStore noise suppression: healthy fluctuations trigger 0 UI notifications.
    store.SetConnectionHealthThresholds(thr);
    store.SetConnectionEstablished(5, "NetTest", 50, 500, "Voice", { MemberState{ 50, "Ali" } });
    store.SetCurrentTabHandler(5);
    const int beforeHealthy = notifyCount;
    store.UpdateConnectionHealth(5, true, 35, true, 0.0);
    store.UpdateConnectionHealth(5, true, 48, true, 0.4);
    store.UpdateConnectionHealth(5, true, 55, true, 1.9);
    CHECK(notifyCount == beforeHealthy);
    CHECK(!store.GetSnapshot().connectionHealth.IsAlert());

    const auto healthyLay = ComputeOverlayLayout(store.GetSnapshot(), respSettings, 96, false);
    CHECK(!healthyLay.showConnectionAlert);
    CHECK(healthyLay.connectionAlertRect.Height() == 0.0f);

    // Spike to Warning packet loss -> notifies exactly once & adds bottom strip without moving row 0!
    store.UpdateConnectionHealth(5, true, 45, true, 3.2);
    CHECK(notifyCount == beforeHealthy + 1);
    const auto warnSnap = store.GetSnapshot();
    CHECK(warnSnap.connectionHealth.level == ConnectionHealthLevel::Warning);
    const auto warnLay = ComputeOverlayLayout(warnSnap, respSettings, 96, false);
    CHECK(warnLay.showConnectionAlert);
    CHECK(warnLay.connectionAlertLevel == ConnectionHealthLevel::Warning);
    CHECK(warnLay.connectionAlertRect.top >= warnLay.rows[0].rowRect.bottom);
    CHECK(warnLay.connectionAlertIconRect.right <= warnLay.connectionAlertTextRect.left);
    CHECK(warnLay.connectionAlertRect.bottom <= warnLay.height);
    CHECK(warnLay.rows[0].rowRect.top == healthyLay.rows[0].rowRect.top); // Zero vertical jump for member rows!
    CHECK(warnLay.height > healthyLay.height);

    // Same displayed metric (3.24% rounds to "PL 3.2%") -> no redundant notify!
    store.UpdateConnectionHealth(5, true, 48, true, 3.24);
    CHECK(notifyCount == beforeHealthy + 1);

    // Disabled setting hides alert completely (0px overhead).
    Settings noNetWarn = respSettings;
    noNetWarn.showConnectionWarning = false;
    const auto disabledAlertLay = ComputeOverlayLayout(warnSnap, noNetWarn, 96, false);
    CHECK(!disabledAlertLay.showConnectionAlert);
    CHECK(disabledAlertLay.height == healthyLay.height);

    // Super-Compact + Warning + Footer + Edit mode all stack cleanly with zero overlap.
    Settings superAll = superSettings;
    superAll.showMemberCount = true;
    const auto superAlertLay = ComputeOverlayLayout(warnSnap, superAll, 96, true);
    CHECK(superAlertLay.showConnectionAlert);
    CHECK(superAlertLay.connectionAlertRect.top >= superAlertLay.footerRect.bottom);
    CHECK(superAlertLay.editHintRect.top >= superAlertLay.connectionAlertRect.bottom);

    // Channel switch preserves connection health (server-scoped), disconnect clears it.
    store.SetChannelSnapshot(5, 501, "OtherRoom", { MemberState{ 50, "Ali" } });
    CHECK(store.GetSnapshot().connectionHealth.level == ConnectionHealthLevel::Warning);
    store.SetConnectionDisconnected(5);
    CHECK(store.GetSnapshot().connectionHealth.level == ConnectionHealthLevel::Unknown);

    // Flush grid alignment & large-font (18pt) non-clipping geometry for connection alert strip:
    CHECK(warnLay.connectionAlertIconRect.left == warnLay.rows[0].avatarRect.left);
    const auto bigFontAlertLay = ComputeOverlayLayout(warnSnap, extremeNarrow, 144, false);
    CHECK(bigFontAlertLay.showConnectionAlert);
    CHECK(bigFontAlertLay.connectionAlertRect.Height() >= 31.0f); // 18pt * 1.5 * 0.80 * 1.55 => >= 33px unclipped!
    CHECK(bigFontAlertLay.connectionAlertIconRect.right <= bigFontAlertLay.connectionAlertTextRect.left);
    CHECK(bigFontAlertLay.connectionAlertRect.bottom <= bigFontAlertLay.height);

    // Threshold lowering triggers immediate re-evaluation across BOTH active AND background server tabs!
    store.SetConnectionEstablished(6, "ThrActive", 60, 600, "RoomA", { MemberState{ 60, "Ali" } });
    store.SetConnectionEstablished(7, "ThrBackground", 70, 700, "RoomB", { MemberState{ 70, "Reza" } });
    store.SetCurrentTabHandler(6);
    store.UpdateConnectionHealth(6, true, 90, true, 1.2);
    store.UpdateConnectionHealth(7, true, 95, true, 1.4);
    CHECK(!store.GetSnapshot().connectionHealth.IsAlert());
    const int beforeThrNotify = notifyCount;
    store.SetConnectionHealthThresholds(ConnectionHealthThresholds{ 80, 150, 1.0, 3.0 });
    CHECK(notifyCount == beforeThrNotify + 1);
    CHECK(store.GetSnapshot().connectionHealth.level == ConnectionHealthLevel::Warning);
    CHECK(store.GetSnapshot().connectionHealth.lossWarning && store.GetSnapshot().connectionHealth.pingWarning);
    // Switch to background Tab 7 -> must ALREADY be re-evaluated to Warning without waiting for another poll!
    store.SetCurrentTabHandler(7);
    CHECK(store.GetSnapshot().connectionHealth.level == ConnectionHealthLevel::Warning);
    CHECK(store.GetSnapshot().connectionHealth.lossWarning && store.GetSnapshot().connectionHealth.pingWarning);
    store.SetConnectionDisconnected(6);
    store.SetConnectionDisconnected(7);

    std::cout << "StateModelTests passed.\n";
    return 0;
}
