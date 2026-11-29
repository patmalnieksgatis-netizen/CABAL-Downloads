#pragma once
#include "DiamondNativeProcedureRegistrationV19.h"
#include <array>
#include <vector>

namespace diamond_v291::completion {

// B2D3E9..B2D3F4 copies a complete 64-byte context into the native queue.
// Preserve the opaque routing fields, including the table selector at +0x3C.
struct NativeQueuedContext {
    diamond_v19::ContextPrefix prefix{};
    std::uint32_t generation=0;
    std::array<unsigned char,36> routing{};
};
static_assert(sizeof(NativeQueuedContext)==64);
static_assert(offsetof(NativeQueuedContext,generation)==24);

enum class LifecycleRoute : unsigned char { Uninitialize, Connect, Disconnect };
enum class QueueOutcome : unsigned char { Submitted, Rejected, Uncertain };
struct LifecycleQueue {
    void* context=nullptr;
    // Submitted transfers a native-owned copy to its dispatcher. Rejected
    // guarantees no publication. Uncertain must never be retried blindly.
    QueueOutcome (*enqueue)(void*,void* layer,LifecycleRoute,
                            const NativeQueuedContext&) noexcept=nullptr;
};

class DeferredLifecycle final {
public:
    DeferredLifecycle(void* layer,LifecycleRoute route,const NativeQueuedContext& context)
        :layer_(layer),route_(route),context_(context) {
        if(context.prefix.length) {
            const auto* first=static_cast<const unsigned char*>(context.prefix.frame);
            frame_.assign(first,first+context.prefix.length);
        }
    }
    DeferredLifecycle(DeferredLifecycle&&) noexcept=default;
    DeferredLifecycle& operator=(DeferredLifecycle&&) noexcept=default;
    DeferredLifecycle(const DeferredLifecycle&)=delete;
    DeferredLifecycle& operator=(const DeferredLifecycle&)=delete;

    bool Matches(LifecycleRoute route,const NativeQueuedContext& context) const noexcept {
        return route_==route && context_.generation==context.generation &&
               frame_.size()==context.prefix.length &&
               (frame_.empty() || (context.prefix.frame &&
                std::memcmp(frame_.data(),context.prefix.frame,frame_.size())==0));
    }
    QueueOutcome Submit(const LifecycleQueue& queue) noexcept {
        if(outcome_!=QueueOutcome::Rejected)return outcome_;
        if(!queue.enqueue)return QueueOutcome::Rejected;
        auto copy=context_;
        copy.prefix.frame=frame_.empty()?nullptr:frame_.data();
        // Establish the at-most-once attempt before a native queue callback.
        outcome_=QueueOutcome::Uncertain;
        const auto outcome=queue.enqueue(queue.context,layer_,route_,copy);
        if(outcome_==QueueOutcome::Uncertain)outcome_=outcome;
        return outcome_;
    }
    bool Attempted() const noexcept {return outcome_!=QueueOutcome::Rejected;}
    bool Delivered() const noexcept {return delivered_;}
    void ObserveDelivery(LifecycleRoute route,const NativeQueuedContext& context) noexcept {
        if(Attempted() && Matches(route,context)) {
            outcome_=QueueOutcome::Submitted;
            delivered_=true;
        }
    }
private:
    void* layer_=nullptr;
    LifecycleRoute route_{};
    NativeQueuedContext context_{};
    std::vector<unsigned char> frame_{};
    bool delivered_=false;
    QueueOutcome outcome_=QueueOutcome::Rejected;
};
} // namespace diamond_v291::completion
