#pragma once
#include "DiamondWorldSvrRankUpAdapter.h"

namespace diamond_v291::save_ack {
// The original IPC47 receiver queues ITC2032 to the owner executor, copying
// its DWORD connection generation after the 24-byte context prefix.
inline constexpr std::size_t kSaveAck=2032;
inline constexpr std::uintptr_t kNativeSaveAck=0x7ded30;
struct QueuedContext {
    diamond_v19::ContextPrefix prefix;
    std::uint32_t generation;
};
static_assert(offsetof(QueuedContext,generation)==0x18);
inline completion::WorldSvrRankUpAdapter* adapter=nullptr;
inline diamond_v19::Handler original=nullptr;

inline int Handle(void* layer,diamond_v19::ContextPrefix* context) noexcept {
    if(!context)return original(layer,context);
    const auto generation=diamond_v19::Read<std::uint32_t>(context,0x18);
    return adapter->DispatchNativeSaveAck(layer,context,generation,original);
}

// Installation is exclusive to pre-dispatch startup. Preserve the procedure
// object, its locking flag and the original argument/return contract.
inline bool CanInstall(const diamond_v19::Host& host,
                       diamond_v19::Handler expectedOriginal=
                        reinterpret_cast<diamond_v19::Handler>(kNativeSaveAck)) noexcept {
    if(adapter || !host.exactElfVerified || !host.startupBeforeAnyDispatch ||
       !host.nativeObjectLifetimeVerified || !host.otherTable ||
       host.readableSlots<=kSaveAck || !expectedOriginal)return false;
    auto* map=host.otherTable[kSaveAck];
    if(!map || diamond_v19::Read<std::uint8_t>(map,0x20)!=1)return false;
    auto* first=diamond_v19::Read<diamond_v19::Handler*>(map,0);
    auto* end=diamond_v19::Read<diamond_v19::Handler*>(map,8);
    return first && end==first+1 && *first==expectedOriginal;
}
inline bool Install(const diamond_v19::Host& host,
                    completion::WorldSvrRankUpAdapter& target,
                    diamond_v19::Handler expectedOriginal=
                        reinterpret_cast<diamond_v19::Handler>(kNativeSaveAck)) noexcept {
    if(!CanInstall(host,expectedOriginal))return false;
    auto* first=diamond_v19::Read<diamond_v19::Handler*>(host.otherTable[kSaveAck],0);
    original=*first;
    adapter=&target;
    *first=&Handle;
    return true;
}
} // namespace diamond_v291::save_ack
