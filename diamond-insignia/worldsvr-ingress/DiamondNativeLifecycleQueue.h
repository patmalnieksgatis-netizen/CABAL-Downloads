#pragma once
#include "DiamondDeferredLifecycle.h"

namespace diamond_v291::lifecycle {

struct NativeQueueApi {
    void* (*allocate)(std::size_t)=nullptr;
    void (*enqueue)(void*,const completion::NativeQueuedContext*,int)=nullptr;
};
inline completion::QueueOutcome ReplayNativeLifecycle(
        void* opaque,void* layer,completion::LifecycleRoute,
        const completion::NativeQueuedContext& source) noexcept {
    const auto& api=*static_cast<const NativeQueueApi*>(opaque);
    if(!layer || !api.allocate || !api.enqueue || source.prefix.length>0x4d000 ||
       (source.prefix.length && !source.prefix.frame))
        return completion::QueueOutcome::Rejected;
    auto context=source;
    void* packet=nullptr;
    try {
        // B2C580 provides a native 0x4D000-byte packet buffer. Its ownership
        // follows the original IPC-to-owner-queue path after publication.
        if(source.prefix.length) {
            packet=api.allocate(source.prefix.length);
            if(!packet)return completion::QueueOutcome::Rejected;
            std::memcpy(packet,source.prefix.frame,source.prefix.length);
        }
    } catch(...) {
        return completion::QueueOutcome::Rejected;
    }
    context.prefix.frame=packet;
    try {
        api.enqueue(layer,&context,0);
    } catch(...) {
        // Publication may have happened before a native exception. Keep the
        // attempt uncertain, including native ownership of the packet buffer.
        return completion::QueueOutcome::Uncertain;
    }
    return completion::QueueOutcome::Submitted;
}

// Use only with the exact executable at verified pre-dispatch clone startup.
// These are the original allocator and 64-byte owner queue used by IPC47.
inline completion::LifecycleQueue NativeLifecycleQueue() noexcept {
    static NativeQueueApi api{
        reinterpret_cast<void*(*)(std::size_t)>(0xb2c580),
        reinterpret_cast<void(*)(void*,const completion::NativeQueuedContext*,int)>(0xb2d370)};
    return {&api,&ReplayNativeLifecycle};
}
} // namespace diamond_v291::lifecycle
