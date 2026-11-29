#pragma once
#include "DiamondWorldSvrRankUpAdapter.h"

namespace diamond_v291::lifecycle {
// Exact executable registrations. OTHER23 resolves its user from an IPC
// frame and must not be treated as a direct user lifecycle context.
inline constexpr std::size_t kUninitialize=143;
inline constexpr std::uintptr_t kNativeUninitialize=0xa4a130;
using Originals=std::array<diamond_v19::Handler,3>;
inline Originals NativeOriginals() noexcept {
    return {reinterpret_cast<diamond_v19::Handler>(kNativeUninitialize),
            reinterpret_cast<diamond_v19::Handler>(0x879060),
            reinterpret_cast<diamond_v19::Handler>(0x879520)};
}
inline completion::WorldSvrRankUpAdapter* adapter=nullptr;
inline Originals originals{};
inline std::array<diamond_v19::Handler*,3> slots{};
inline int Handle(void* layer,diamond_v19::ContextPrefix* context) noexcept {
    return adapter->DispatchNativeLifecycle(layer,context,completion::LifecycleRoute::Uninitialize,originals[0]);
}
inline int HandleConnect(void* layer,diamond_v19::ContextPrefix* context) noexcept {
    return adapter->DispatchNativeLifecycle(layer,context,completion::LifecycleRoute::Connect,originals[1]);
}
inline int HandleDisconnect(void* layer,diamond_v19::ContextPrefix* context) noexcept {
    return adapter->DispatchNativeLifecycle(layer,context,completion::LifecycleRoute::Disconnect,originals[2]);
}
inline bool CanInstall(const diamond_v19::Host& host,
                       Originals expected=NativeOriginals()) noexcept {
    if(adapter || !host.exactElfVerified || !host.startupBeforeAnyDispatch ||
       !host.nativeObjectLifetimeVerified || !host.userTable || !host.otherTable ||
       host.readableSlots<=kUninitialize)return false;
    const std::array<void*,3> maps{
        host.userTable[kUninitialize],host.otherTable[1],host.otherTable[2]};
    for(std::size_t i=0;i<maps.size();++i) {
        const auto* map=maps[i];
        if(!map || !expected[i])return false;
        const auto locking=diamond_v19::Read<std::uint8_t>(map,0x20);
        if(locking>1 || (i && locking!=1))return false;
        auto* first=diamond_v19::Read<diamond_v19::Handler*>(map,0);
        auto* end=diamond_v19::Read<diamond_v19::Handler*>(map,8);
        if(!first || end!=first+1 || *first!=expected[i])return false;
    }
    return true;
}
inline bool Install(const diamond_v19::Host& host,
                    completion::WorldSvrRankUpAdapter& target,
                    Originals expected=NativeOriginals()) noexcept {
    if(!target.LifecycleQueueReady() || !CanInstall(host,expected))return false;
    slots={diamond_v19::Read<diamond_v19::Handler*>(host.userTable[kUninitialize],0),
           diamond_v19::Read<diamond_v19::Handler*>(host.otherTable[1],0),
           diamond_v19::Read<diamond_v19::Handler*>(host.otherTable[2],0)};
    originals=expected;
    adapter=&target;
    const Originals wrappers{&Handle,&HandleConnect,&HandleDisconnect};
    for(std::size_t i=0;i<slots.size();++i)*slots[i]=wrappers[i];
    return true;
}
// Only the same exclusive pre-dispatch startup barrier may restore routes.
inline void Restore() noexcept {
    for(std::size_t i=0;i<slots.size();++i) {
        if(slots[i])*slots[i]=originals[i];
    }
    slots={};originals={};adapter=nullptr;
}
} // namespace diamond_v291::lifecycle
