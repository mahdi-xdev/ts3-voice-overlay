#pragma once

#include "core/StateStore.h"

#include <teamspeak/public_definitions.h>

#include <cstdint>

namespace ts3vo {

class TalkEvents {
public:
    explicit TalkEvents(StateStore& state);

    void OnTalkStatusChange(std::uint64_t handlerId, int status, int isReceivedWhisper, anyID clientId);

private:
    StateStore& state_;
};

} // namespace ts3vo
