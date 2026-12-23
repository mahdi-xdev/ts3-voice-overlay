#include "teamspeak/AvatarProvider.h"

namespace ts3vo {

AvatarProvider::AvatarProvider(const TeamSpeakApiAdapter& api, StateStore& state)
    : api_(api), state_(state) {}

void AvatarProvider::HandleAvatarUpdated(std::uint64_t handlerId, anyID clientId, const char* avatarPath) {
    (void)api_;
    // Copy UTF-8 path immediately; never retain the SDK-owned pointer or decode images on this callback.
    if (!state_.IsMemberInCurrentChannel(handlerId, clientId)) {
        return;
    }
    state_.UpdateMemberAvatar(handlerId, clientId, avatarPath ? std::string(avatarPath) : std::string());
}

} // namespace ts3vo
