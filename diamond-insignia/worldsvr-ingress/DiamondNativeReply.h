#pragma once
#include "DiamondNativeRankUpCompletion.h"

namespace diamond_v291::native_reply {
using SendPacket=bool (*)(void* user,const void* packet,std::size_t bytes);
struct Binding {
    void* user=nullptr;
    std::size_t readableUserBytes=0;
    SendPacket send=nullptr;
};
// Call while the provider owns the actual native session lifetime. These
// checks validate identity/profile, and do not acquire that lifetime.
bool AbiMatches(const Binding&) noexcept;
completion::ReplyConnection Connection(const Binding&,const void* userData,
    std::size_t readableDataBytes,const completion::Identity&) noexcept;
bool Send(const Binding&,const void* userData,std::size_t readableDataBytes,
    const completion::Identity&,const std::array<std::uint8_t,7>&) noexcept;
inline SendPacket OriginalSendPacket() noexcept {
    return reinterpret_cast<SendPacket>(0x75d4e0);
}
} // namespace diamond_v291::native_reply
