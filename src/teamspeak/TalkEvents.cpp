#include "teamspeak/TalkEvents.h"

namespace ts3vo {

TalkEvents::TalkEvents(StateStore& state)
    : state_(state) {}

void TalkEvents::OnTalkStatusChange(std::uint64_t handlerId, int status, int isReceivedWhisper, anyID clientId) {
    // Ignore whispers so remote whisperers never trigger channel member speaking highlights.
    if (isReceivedWhisper != 0) {
        return;
    }

    std::uint16_t localClientId = 0;
    std::uint64_t myChannelId   = 0;
    if (!state_.GetConnectionContext(handlerId, localClientId, myChannelId)) {
        return;
    }
    if (!state_.IsMemberInCurrentChannel(handlerId, clientId)) {
        return;
    }

    const bool isSelf = (clientId == localClientId);
    if (status == STATUS_TALKING) {
        state_.UpdateMemberTalkStatus(handlerId, clientId, true, false);
    } else if (status == STATUS_TALKING_WHILE_DISABLED && isSelf) {
        // STATUS_TALKING_WHILE_DISABLED is documented as valid only for the local client.
        state_.UpdateMemberTalkStatus(handlerId, clientId, false, true);
    } else {
        state_.UpdateMemberTalkStatus(handlerId, clientId, false, false);
    }
}

} // namespace ts3vo
