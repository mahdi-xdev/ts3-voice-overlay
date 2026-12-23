#pragma once

#include "core/StateStore.h"
#include "teamspeak/TeamSpeakApiAdapter.h"

#include <cstdint>

namespace ts3vo {

class AvatarProvider {
public:
    AvatarProvider(const TeamSpeakApiAdapter& api, StateStore& state);

    void HandleAvatarUpdated(std::uint64_t handlerId, anyID clientId, const char* avatarPath);

private:
    const TeamSpeakApiAdapter& api_;
    StateStore&                state_;
};

} // namespace ts3vo
