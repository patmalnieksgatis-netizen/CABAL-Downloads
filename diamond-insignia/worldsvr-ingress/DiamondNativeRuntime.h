#pragma once
#include "DiamondNativeUninitializeIngress.h"
#include "DiamondNativeSaveAckIngress.h"

namespace diamond_v291 {
// One startup entry for rank-up, character uninitialization and owner save ACK.
// The host must retain the startup barrier until this function returns.
// The supplied adapter owns its actual native provider for process lifetime.
inline diamond_v19::Status InstallNativeRuntime(
        const diamond_v19::Host& host,completion::WorldSvrRankUpAdapter& target,
        diamond_v19::Handler expectedUninitialize=
            reinterpret_cast<diamond_v19::Handler>(lifecycle::kNativeUninitialize),
        diamond_v19::Handler expectedAck=
            reinterpret_cast<diamond_v19::Handler>(save_ack::kNativeSaveAck)) noexcept {
    if(!lifecycle::CanInstall(host,expectedUninitialize) ||
       !save_ack::CanInstall(host,expectedAck))return diamond_v19::Status::Blocked;
    auto* cleanup=diamond_v19::Read<diamond_v19::Handler*>(
        host.userTable[lifecycle::kUninitialize],0);
    auto* ack=diamond_v19::Read<diamond_v19::Handler*>(
        host.otherTable[save_ack::kSaveAck],0);
    // Publish lifecycle routes while dispatch is stopped. A failed Diamond
    // registration restores both original routes before returning to the host.
    if(!lifecycle::Install(host,target,expectedUninitialize))
        return diamond_v19::Status::Blocked;
    const bool ackInstalled=save_ack::Install(host,target,expectedAck);
    const auto status=ackInstalled ? diamond_v20::Register(host,target.Binding()) :
                                    diamond_v19::Status::Blocked;
    if(status==diamond_v19::Status::Installed)return status;
    if(ackInstalled) {
        *ack=save_ack::original;
        save_ack::adapter=nullptr;
        save_ack::original=nullptr;
    }
    *cleanup=lifecycle::original;
    lifecycle::adapter=nullptr;
    lifecycle::original=nullptr;
    return status;
}
} // namespace diamond_v291
