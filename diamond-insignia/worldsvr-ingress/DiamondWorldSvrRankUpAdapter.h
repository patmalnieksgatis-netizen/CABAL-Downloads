#pragma once
#include "DiamondNativeRankUpV20.h"
#include "DiamondDeferredLifecycle.h"
#include "DiamondNativeCommittedMutation.h"
#include "DiamondNativeReply.h"
#include <map>
#include <mutex>

namespace diamond_v291::completion {
struct NativeAckObservation {
    std::uint64_t receiveEpoch=0;
    std::uint32_t outstandingAtAck=0;
};

// The provider owns the actual native lifetime/save lease. Transport closure
// can coexist with a held character lease until deferred teardown is replayed.
struct NativeMutationBinding {
    void* userData=nullptr;
    std::size_t readableBytes=0;
    native_mutation::ConsumeItems consume=nullptr;
};
class NativeSession : public NativePort {
public:
    explicit NativeSession(NativeMutationBinding mutation={},native_reply::Binding reply={}) noexcept
        :mutation_(mutation),reply_(reply){}
    NativeSession(const NativeSession&)=delete;
    NativeSession& operator=(const NativeSession&)=delete;
    bool ReplyAbiVerified() const noexcept override {
        return native_reply::AbiMatches(reply_);
    }
    ReplyConnection ConnectionForReply(const Identity& owner) noexcept override {
        if(!SameOwner(owner) || !HeldSessionMatches(owner))return ReplyConnection::Unknown;
        return native_reply::Connection(reply_,mutation_.userData,mutation_.readableBytes,owner);
    }
    bool SendRankUpSuccess(const Identity& owner,
            const std::array<std::uint8_t,7>& packet) noexcept override {
        if(replyAttempted_) {
            replyInDoubt_=true;
            return false;
        }
        if(!SameOwner(owner) || !HeldSessionMatches(owner))return false;
        replyAttempted_=true;
        const bool accepted=native_reply::Send(
            reply_,mutation_.userData,mutation_.readableBytes,owner,packet);
        return accepted && !replyInDoubt_ && HeldSessionMatches(owner);
    }
    bool ApplyCommitted(const real_gamedata::RankUpCommitRecord& record) noexcept override {
        const auto owner=Owner();
        if(mutationAttempted_) {
            mutationInDoubt_=true;
            return false;
        }
        if(!RankUpCompletion::CloneEnabled() || !mutation_.userData || !mutation_.consume ||
           owner.userNum!=record.operation.userNum ||
           owner.characterIdx!=record.operation.characterIdx ||
           owner.sessionGeneration!=record.sessionGeneration ||
           owner.intent!=record.operation.durableIntent ||
           !HeldSessionMatches(owner))
            return false;
        // Consume the attempt before invoking native notifications, which can
        // reenter this session. The SQL commit already owns the durable intent.
        mutationAttempted_=true;
        const auto outcome=native_mutation::ApplyCommitted(
            mutation_.userData,mutation_.readableBytes,record,mutation_.consume);
        return outcome==native_mutation::Outcome::Applied &&
               !mutationInDoubt_ && HeldSessionMatches(owner);
    }
    virtual Identity Owner() const noexcept=0;
    virtual bool Populate(real_gamedata::RealServer01OdbcContext&,
                          real_gamedata::Real0BDAHost&) noexcept=0;
    virtual void CancelBeforeCommit() noexcept=0;
    virtual bool ObserveSaveAck(NativeAckObservation&) noexcept=0;
private:
    bool SameOwner(const Identity& owner) const noexcept {
        const auto current=Owner();
        return owner.userNum==current.userNum && owner.characterIdx==current.characterIdx &&
               owner.sessionGeneration==current.sessionGeneration && owner.intent==current.intent;
    }
    NativeMutationBinding mutation_{};
    native_reply::Binding reply_{};
    bool replyAttempted_=false,replyInDoubt_=false;
    bool mutationAttempted_=false,mutationInDoubt_=false;
};
using AcquireSession = std::unique_ptr<NativeSession> (*)(
    void*,void*,const diamond_v19::ContextPrefix&) noexcept;

class WorldSvrRankUpAdapter final {
    struct Pending {
        std::unique_ptr<NativeSession> session;
        std::unique_ptr<RankUpCompletion> completion;
        Identity owner{};
        const void* nativeUser=nullptr;
        RankUpCompletion* activeCompletion=nullptr;
        bool interrupted=false,finished=false,captureFailed=false;
        std::vector<DeferredLifecycle> deferred;
        std::recursive_mutex eventMutex;
        std::unique_lock<std::recursive_mutex> requestLock;
    };
    struct CleanupScope {
        unsigned& depth;
        explicit CleanupScope(unsigned& value) noexcept:depth(value){++depth;}
        ~CleanupScope(){--depth;}
    };
public:
    WorldSvrRankUpAdapter(AcquireSession acquire,void* context,
                         diamond_v20::Binding verifiedHost={},LifecycleQueue queue={}) noexcept
        :acquire_(acquire),context_(context),binding_(verifiedHost),queue_(queue) {
        binding_.context=this;binding_.begin=Begin;binding_.finish=Finish;
    }
    WorldSvrRankUpAdapter(const WorldSvrRankUpAdapter&)=delete;
    WorldSvrRankUpAdapter& operator=(const WorldSvrRankUpAdapter&)=delete;
    const diamond_v20::Binding& Binding() const noexcept {return binding_;}
    bool LifecycleQueueReady() const noexcept {return queue_.enqueue!=nullptr;}

    Result SaveRouted(const Identity& owner,std::uint32_t flags,
                     std::uint64_t epoch,std::uint32_t outstanding) noexcept {
        auto entry=Find(owner.userNum);
        if(!entry)return Result::IgnoredEvent;
        std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
        auto* completion=entry->activeCompletion;
        if(!completion || completion->GetState()==State::Prepared) {
            InterruptEntry(*entry);return Result::RecoveryRequired;
        }
        return completion->OnSaveRouted(owner,flags,epoch,outstanding);
    }
    Result NativeSaveRouted(const Identity& owner,const void* packet,std::size_t bytes,
                           std::uint64_t epoch,std::uint32_t outstanding) noexcept {
        auto entry=Find(owner.userNum);
        if(!entry)return Result::IgnoredEvent;
        std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
        auto* completion=entry->activeCompletion;
        if(!completion || completion->GetState()==State::Prepared) {
            InterruptEntry(*entry);return Result::RecoveryRequired;
        }
        return completion->OnNativeSaveRouted(owner,packet,bytes,epoch,outstanding);
    }
    Result ItcSaveAck(const Identity& owner,const void* packet,std::size_t bytes,
                     std::uint64_t epoch,std::uint32_t outstanding) noexcept {
        auto entry=Find(owner.userNum);
        if(!entry)return Result::IgnoredEvent;
        std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
        if(!entry->completion) {
            InterruptEntry(*entry);return Result::RecoveryRequired;
        }
        const auto result=entry->completion->OnItcSaveAck(owner,packet,bytes,epoch,outstanding);
        if(result==Result::Completed) {
            entry->finished=true;
            DrainAndRemove(entry);
        }
        return result;
    }
    int DispatchNativeSaveAck(void* layer,diamond_v19::ContextPrefix* context,
                              std::uint32_t generation,
                              diamond_v19::Handler original) noexcept {
        if(!original)return 0;
        if(!context || !context->user || !context->frame || context->length!=18)
            return original(layer,context);
        auto entry=FindNative(context->user,generation);
        if(!entry)return original(layer,context);
        std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
        std::array<unsigned char,18> packet{};
        std::memcpy(packet.data(),context->frame,packet.size());
        if(packet[8]!=0xf0 || packet[9]!=7 ||
           diamond_v19::Read<std::uint32_t>(packet.data(),10)!=entry->owner.characterIdx)
            return original(layer,context);
        if(entry->finished) {
            const int result=original(layer,context);
            DrainAndRemove(entry);
            return result;
        }
        NativeAckObservation observation{};
        const bool captured=entry->session->HeldSessionMatches(entry->owner) &&
                            entry->session->ObserveSaveAck(observation);
        if(!captured || !entry->completion)InterruptEntry(*entry);
        const int result=original(layer,context);
        if(result!=0)InterruptEntry(*entry);
        if(captured && !entry->interrupted && entry->completion) {
            const auto completed=entry->completion->OnItcSaveAck(
                entry->owner,packet.data(),packet.size(),observation.receiveEpoch,
                observation.outstandingAtAck);
            if(completed==Result::Completed) {
                entry->finished=true;
                DrainAndRemove(entry);
            }
        }
        return result;
    }
    void Interrupt(const Identity& owner) noexcept {
        auto entry=Find(owner.userNum);
        if(!entry)return;
        std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
        if(entry->owner.characterIdx==owner.characterIdx &&
           entry->owner.sessionGeneration==owner.sessionGeneration)InterruptEntry(*entry);
    }

    // Registered lifecycle handlers return dispatcher success while the owned
    // frame is deferred. The native queue later invokes the original handler
    // with its normal generation checks and dispatcher locking policy.
    int DispatchNativeLifecycle(void* layer,diamond_v19::ContextPrefix* context,
                                LifecycleRoute route,diamond_v19::Handler original) noexcept {
        if(!original)return 0;
        std::unique_lock<std::recursive_mutex> boundary(lifecycleMutex_);
        if(!context || !context->user)return RunCleanup(layer,context,original);
        const auto generation=diamond_v19::Read<std::uint32_t>(context,24);
        auto entry=FindStorage(context->user);
        if(!entry)return RunCleanup(layer,context,original);
        // A running request owns eventMutex. Do not hold the lifecycle
        // boundary while waiting for it, since native callbacks can reenter.
        boundary.unlock();
        std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
        if(entry->owner.sessionGeneration!=generation)InterruptEntry(*entry);
        NativeQueuedContext copy{};
        std::memcpy(static_cast<void*>(&copy),context,sizeof(copy));
        if(!entry->finished && entry->completion &&
           entry->completion->FinishDisconnectedTeardown()==Result::Completed)
            entry->finished=true;
        if(entry->finished) {
            for(auto& call:entry->deferred) {
                if(call.Attempted() && call.Matches(route,copy)) {
                    call.ObserveDelivery(route,copy);
                    std::lock_guard<std::recursive_mutex> cleanupBoundary(lifecycleMutex_);
                    const int result=RunCleanup(layer,context,original);
                    DrainAndRemove(entry);
                    return result;
                }
            }
        }
        if(copy.prefix.length>0x4d000 || (copy.prefix.length && !copy.prefix.frame)) {
            entry->captureFailed=true;
            InterruptEntry(*entry);
            return 0;
        }
        try {
            bool duplicate=false;
            for(const auto& call:entry->deferred)
                if(call.Matches(route,copy)){duplicate=true;break;}
            if(!duplicate)entry->deferred.emplace_back(layer,route,copy);
        } catch(...) {
            // A lost/invalid cleanup capture cannot authorize native reset.
            entry->captureFailed=true;
            InterruptEntry(*entry);
        }
        if(entry->finished)DrainAndRemove(entry);
        return 0;
    }
    bool RetryDeferredLifecycle(const void* user,std::uint32_t generation) noexcept {
        auto entry=FindNative(user,generation);
        if(!entry)return true;
        std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
        return entry->finished && DrainAndRemove(entry);
    }
    std::size_t PendingCount() const {
        std::lock_guard<std::mutex> lock(registryMutex_);return pending_.size();
    }
private:
    int RunCleanup(void* layer,diamond_v19::ContextPrefix* context,
                   diamond_v19::Handler original) {
        CleanupScope scope(cleanupDepth_);
        return original(layer,context);
    }
    bool DrainAndRemove(const std::shared_ptr<Pending>& entry) noexcept {
        if(entry->captureFailed)return false;
        for(auto& call:entry->deferred) {
            if(!queue_.enqueue || call.Submit(queue_)!=QueueOutcome::Submitted)return false;
        }
        for(const auto& call:entry->deferred)
            if(!call.Delivered())return false;
        Remove(entry);
        return true;
    }
    static void InterruptEntry(Pending& entry) noexcept {
        entry.interrupted=true;
        if(entry.activeCompletion)entry.activeCompletion->MarkInDoubt();
    }
    static bool Begin(void* context,void* layer,const diamond_v19::ContextPrefix& native,
                      diamond_v20::Request& request) noexcept {
        return static_cast<WorldSvrRankUpAdapter*>(context)->BeginRequest(layer,native,request);
    }
    bool BeginRequest(void* layer,const diamond_v19::ContextPrefix& native,
                      diamond_v20::Request& request) noexcept {
        if(!acquire_ || !native.user || !diamond_v20::Ready(binding_))return false;
        // Never wait on cleanup while the caller may hold the native global
        // dispatcher mutex. Cleanup can make native calls needing that mutex.
        std::unique_lock<std::recursive_mutex> boundary(lifecycleMutex_,std::try_to_lock);
        if(!boundary.owns_lock() || cleanupDepth_)return false;
        const auto generation=diamond_v19::Read<std::uint32_t>(&native,24);
        if(!generation)return false;
        std::shared_ptr<Pending> entry;
        try {
            entry=std::make_shared<Pending>();
            entry->nativeUser=native.user;
            entry->owner.sessionGeneration=generation;
            entry->requestLock=std::unique_lock<std::recursive_mutex>(entry->eventMutex);
            {
                std::lock_guard<std::mutex> registry(registryMutex_);
                if(!pending_.emplace(native.user,entry).second)return false;
            }
            // Registration precedes acquisition, including a reentrant native
            // lifecycle callback from inside the provider's acquisition path.
            entry->session=acquire_(context_,layer,native);
            if(!entry->session)return CancelBeforeCommit(entry,request);
            const auto owner=entry->session->Owner();
            if(!owner.userNum || !owner.characterIdx || !owner.intent ||
               owner.sessionGeneration!=generation ||
               !entry->session->HeldSessionMatches(owner))return CancelBeforeCommit(entry,request);
            bool accountBusy=false;
            {
                std::lock_guard<std::mutex> registry(registryMutex_);
                for(const auto& other:pending_)
                    if(other.second!=entry && other.second->owner.userNum==owner.userNum) {
                        accountBusy=true;
                        break;
                    }
                if(!accountBusy)entry->owner=owner;
            }
            if(accountBusy)return CancelBeforeCommit(entry,request);
            request.completion=std::make_unique<RankUpCompletion>(*entry->session,owner);
            entry->activeCompletion=request.completion.get();
        } catch(...) {
            if(!entry)return false;
            return CancelBeforeCommit(entry,request);
        }
        boundary.unlock();
        if(!entry->session->Populate(request.transaction,request.bridge) ||
           entry->interrupted || !entry->deferred.empty() || !request.completion ||
           !request.completion->ReadyForCommit())return CancelBeforeCommit(entry,request);
        request.bridge.transaction=&request.transaction;
        request.fenceToken=entry.get();
        return true;
    }
    bool CancelBeforeCommit(const std::shared_ptr<Pending>& entry,
                            diamond_v20::Request& request) noexcept {
        entry->activeCompletion=nullptr;
        request.completion.reset();
        if(entry->session)entry->session->CancelBeforeCommit();
        entry->finished=true;
        DrainAndRemove(entry);
        if(entry->requestLock.owns_lock())entry->requestLock.unlock();
        return false;
    }
    static void Finish(void* context,diamond_v20::Request& request,
                       const gradeup0bda::GameActionResult& result) noexcept {
        auto& host=*static_cast<WorldSvrRankUpAdapter*>(context);
        if(!request.completion)return;
        auto entry=host.Find(request.completion->Owner().userNum);
        if(!entry || entry.get()!=request.fenceToken)return;
        entry->completion=std::move(request.completion);
        if(entry->interrupted || result.state==gradeup0bda::GameActionState::InDoubtRecoveryRequired)
            entry->completion->MarkInDoubt();
        else if(entry->completion->GetState()==State::Prepared &&
                !entry->completion->HasRetainedEvidence()) {
            entry->session->CancelBeforeCommit();
            entry->finished=true;
            host.DrainAndRemove(entry);
        }
        entry->requestLock.unlock();
    }
    std::shared_ptr<Pending> Find(std::uint32_t user) const {
        if(!user)return nullptr;
        std::lock_guard<std::mutex> lock(registryMutex_);
        for(const auto& entry:pending_)
            if(entry.second->owner.userNum==user)return entry.second;
        return nullptr;
    }
    std::shared_ptr<Pending> FindStorage(const void* user) const {
        std::lock_guard<std::mutex> lock(registryMutex_);
        auto it=pending_.find(user);
        return it==pending_.end()?nullptr:it->second;
    }
    std::shared_ptr<Pending> FindNative(const void* user,std::uint32_t generation) const {
        std::lock_guard<std::mutex> lock(registryMutex_);
        auto it=pending_.find(user);
        return it!=pending_.end() && it->second->owner.sessionGeneration==generation ? it->second : nullptr;
    }
    void Remove(const std::shared_ptr<Pending>& entry) {
        std::lock_guard<std::mutex> lock(registryMutex_);
        auto it=pending_.find(entry->nativeUser);
        if(it!=pending_.end() && it->second==entry)pending_.erase(it);
    }
    AcquireSession acquire_=nullptr;
    void* context_=nullptr;
    diamond_v20::Binding binding_{};
    LifecycleQueue queue_{};
    mutable std::recursive_mutex lifecycleMutex_;
    unsigned cleanupDepth_=0;
    mutable std::mutex registryMutex_;
    std::map<const void*,std::shared_ptr<Pending>> pending_;
};
} // namespace diamond_v291::completion
