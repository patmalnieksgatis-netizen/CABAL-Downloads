#pragma once
#include "DiamondNativeRankUpV20.h"
#include <map>
#include <mutex>

namespace diamond_v291::completion {

struct NativeAckObservation {
    std::uint64_t receiveEpoch=0;
    std::uint32_t outstandingAtAck=0;
};

// Implementations own an actual native lifetime/save lease. Acquisition must
// try rather than wait for a pending operation on the same account. Destruction
// must not release uncertain saves. The adapter has process lifetime.
class NativeSession : public NativePort {
public:
    // Stable for the lifetime of this lease.
    virtual Identity Owner() const noexcept=0;
    // Load trusted state only. This method must not perform a commit.
    virtual bool Populate(real_gamedata::RealServer01OdbcContext&,
                          real_gamedata::Real0BDAHost&) noexcept=0;
    virtual void CancelBeforeCommit() noexcept=0;
    // Capture the native save ordering before its original handler clears
    // pending state. The provider must observe every competing native save.
    virtual bool ObserveSaveAck(NativeAckObservation&) noexcept=0;
};
using AcquireSession = std::unique_ptr<NativeSession> (*)(
    void*,void*,const diamond_v19::ContextPrefix&) noexcept;

// Begin/finish and event ownership for the registered handler. Native events
// use the per-operation event mutex. The registry mutex permits
// different account executors to access different entries concurrently. It is
// never held during native calls or SQL. The event mutex also gates this
// addon's uninitialize wrapper, while other native cleanup paths still need
// their verified lifetime/save provider.
class WorldSvrRankUpAdapter final {
    struct Pending {
        std::unique_ptr<NativeSession> session;
        std::unique_ptr<RankUpCompletion> completion;
        Identity owner{};
        const void* nativeUser=nullptr;
        RankUpCompletion* activeCompletion=nullptr;
        bool interrupted=false;
        std::recursive_mutex eventMutex;
        std::unique_lock<std::recursive_mutex> requestLock;
    };
public:
    WorldSvrRankUpAdapter(AcquireSession acquire,void* context,
                         diamond_v20::Binding verifiedHost={}) noexcept
        :acquire_(acquire),context_(context),binding_(verifiedHost) {
        binding_.context=this;
        binding_.begin=Begin;
        binding_.finish=Finish;
    }
    WorldSvrRankUpAdapter(const WorldSvrRankUpAdapter&)=delete;
    WorldSvrRankUpAdapter& operator=(const WorldSvrRankUpAdapter&)=delete;
    const diamond_v20::Binding& Binding() const noexcept {return binding_;}

    Result SaveRouted(const Identity& owner,std::uint32_t flags,
                     std::uint64_t epoch,std::uint32_t outstanding) noexcept {
        auto entry=Find(owner.userNum);
        if(!entry)return Result::IgnoredEvent;
        std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
        auto* completion=entry->activeCompletion;
        if(!completion || completion->GetState()==State::Prepared) {
            InterruptEntry(*entry);
            return Result::RecoveryRequired;
        }
        return completion->OnSaveRouted(owner,flags,epoch,outstanding);
    }
    Result NativeSaveRouted(const Identity& owner,const void* packet,
                           std::size_t bytes,std::uint64_t epoch,
                           std::uint32_t outstanding) noexcept {
        auto entry=Find(owner.userNum);
        if(!entry)return Result::IgnoredEvent;
        std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
        auto* completion=entry->activeCompletion;
        if(!completion || completion->GetState()==State::Prepared) {
            InterruptEntry(*entry);
            return Result::RecoveryRequired;
        }
        return completion->OnNativeSaveRouted(owner,packet,bytes,epoch,outstanding);
    }
    Result ItcSaveAck(const Identity& owner,const void* packet,std::size_t bytes,
                      std::uint64_t epoch,std::uint32_t outstanding) noexcept {
        auto entry=Find(owner.userNum);
        if(!entry)return Result::IgnoredEvent;
        std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
        if(!entry->completion) {
            InterruptEntry(*entry);
            return Result::RecoveryRequired;
        }
        const auto result=entry->completion->OnItcSaveAck(
            owner,packet,bytes,epoch,outstanding);
        if(result==Result::Completed)Remove(owner.userNum,entry);
        return result;
    }
    // Native ITC2032 delivery. Keep the operation and session alive while the
    // original handler runs, then reconcile under the same operation lock.
    int DispatchNativeSaveAck(void* layer,diamond_v19::ContextPrefix* context,
                              std::uint32_t generation,
                              diamond_v19::Handler original) noexcept {
        if(!original)return 0;
        if(!context || !context->user || !context->frame || context->length!=18)
            return original(layer,context);
        auto entry=FindNative(context->user,generation);
        if(!entry)return original(layer,context);
        std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
        // The queued frame belongs to the dispatcher until this call returns.
        // Retain its bytes across the original handler as well as its identity.
        std::array<unsigned char,18> packet{};
        std::memcpy(packet.data(),context->frame,packet.size());
        if(packet[8]!=0xf0 || packet[9]!=7 ||
           diamond_v19::Read<std::uint32_t>(packet.data(),10)!=entry->owner.characterIdx)
            return original(layer,context);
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
            if(completed==Result::Completed)Remove(entry->owner.userNum,entry);
        }
        return result;
    }
    // Invoked for either disconnection or timeout of this operation. A new
    // session cannot release or take over the retained record and native lease.
    void Interrupt(const Identity& owner) noexcept {
        auto entry=Find(owner.userNum);
        if(!entry)return;
        std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
        const auto held=entry->owner;
        if(held.characterIdx!=owner.characterIdx ||
           held.sessionGeneration!=owner.sessionGeneration)return;
        InterruptEntry(*entry);
    }
    // The native uninitialize map can run without the dispatcher mutex.
    // Wait for an active Diamond request before allowing native cleanup.
    // Only compare recorded addresses, without dereferencing recycled data.
    void BeforeNativeUninitialize(const void* user) noexcept {
        if(!user)return;
        std::uint32_t last=0;
        bool first=true;
        for(;;) {
            std::shared_ptr<Pending> entry;
            {
                std::lock_guard<std::mutex> registry(registryMutex_);
                auto it=first?pending_.begin():pending_.upper_bound(last);
                for(;it!=pending_.end();++it)
                    if(it->second->nativeUser==user)break;
                if(it==pending_.end())return;
                last=it->first;
                first=false;
                entry=it->second;
            }
            // Never wait for an event mutex while holding the registry.
            // Finish takes the registry while its request lock is held.
            std::lock_guard<std::recursive_mutex> event(entry->eventMutex);
            InterruptEntry(*entry);
        }
    }
    std::size_t PendingCount() const {
        std::lock_guard<std::mutex> lock(registryMutex_);
        return pending_.size();
    }
private:
    static void InterruptEntry(Pending& entry) noexcept {
        entry.interrupted=true;
        if(entry.activeCompletion)entry.activeCompletion->MarkInDoubt();
    }
    static bool Begin(void* context,void* layer,
                      const diamond_v19::ContextPrefix& native,
                      diamond_v20::Request& request) noexcept {
        return static_cast<WorldSvrRankUpAdapter*>(context)->BeginRequest(layer,native,request);
    }
    bool BeginRequest(void* layer,const diamond_v19::ContextPrefix& native,
                      diamond_v20::Request& request) noexcept {
        if(!acquire_ || !diamond_v20::Ready(binding_))return false;
        auto session=acquire_(context_,layer,native);
        if(!session)return false;
        const auto owner=session->Owner();
        if(!owner.userNum || !owner.characterIdx || !owner.sessionGeneration ||
           !owner.intent || !session->HeldSessionMatches(owner)) {
            session->CancelBeforeCommit();return false;
        }
        std::shared_ptr<Pending> entry;
        try {
            entry=std::make_shared<Pending>();
            entry->session=std::move(session);
            request.completion=std::make_unique<RankUpCompletion>(*entry->session,owner);
            entry->owner=owner;
            entry->nativeUser=native.user;
            entry->activeCompletion=request.completion.get();
            entry->requestLock=std::unique_lock<std::recursive_mutex>(entry->eventMutex);
            bool inserted=false;
            {
                std::lock_guard<std::mutex> lock(registryMutex_);
                inserted=pending_.emplace(owner.userNum,entry).second;
            }
            if(!inserted) {
                entry->activeCompletion=nullptr;
                request.completion.reset();
                entry->session->CancelBeforeCommit();return false;
            }
        } catch(...) {
            if(entry)entry->activeCompletion=nullptr;
            request.completion.reset();
            if(entry && entry->session)entry->session->CancelBeforeCommit();
            else if(session)session->CancelBeforeCommit();
            if(entry && entry->requestLock.owns_lock())entry->requestLock.unlock();
            return false;
        }
        // Registration and completion allocation precede all SQL. Retaining
        // an uncertain result in Finish requires no further allocation.
        if(!entry->session->Populate(request.transaction,request.bridge) ||
           entry->interrupted || !request.completion ||
           !request.completion->ReadyForCommit()) {
            entry->activeCompletion=nullptr;
            request.completion.reset();
            entry->session->CancelBeforeCommit();
            entry->requestLock.unlock();
            Remove(owner.userNum,entry);return false;
        }
        request.bridge.transaction=&request.transaction;
        request.fenceToken=entry.get();
        return true;
    }
    static void Finish(void* context,diamond_v20::Request& request,
                       const gradeup0bda::GameActionResult& result) noexcept {
        auto& host=*static_cast<WorldSvrRankUpAdapter*>(context);
        if(!request.completion)return;
        const auto owner=request.completion->Owner();
        auto entry=host.Find(owner.userNum);
        if(!entry || entry.get()!=request.fenceToken)return;
        entry->completion=std::move(request.completion);
        if(entry->interrupted ||
           result.state==gradeup0bda::GameActionState::InDoubtRecoveryRequired) {
            entry->completion->MarkInDoubt();
            entry->requestLock.unlock();
            return;
        }
        if(result.state==gradeup0bda::GameActionState::CommittedPendingSaveProof) {
            entry->requestLock.unlock();
            return;
        }
        // Only a rejection before any commit can cancel the native lease.
        if(entry->completion->GetState()!=State::Prepared ||
           entry->completion->HasRetainedEvidence()) {
            entry->requestLock.unlock();
            return;
        }
        entry->session->CancelBeforeCommit();
        entry->requestLock.unlock();
        host.Remove(owner.userNum,entry);
    }
    std::shared_ptr<Pending> Find(std::uint32_t user) const {
        std::lock_guard<std::mutex> lock(registryMutex_);
        auto it=pending_.find(user);
        return it==pending_.end()?nullptr:it->second;
    }
    std::shared_ptr<Pending> FindNative(const void* user,std::uint32_t generation) const {
        std::lock_guard<std::mutex> lock(registryMutex_);
        for(const auto& entry:pending_)
            if(entry.second->nativeUser==user &&
               entry.second->owner.sessionGeneration==generation)return entry.second;
        return nullptr;
    }
    void Remove(std::uint32_t user,const std::shared_ptr<Pending>& expected) {
        std::lock_guard<std::mutex> lock(registryMutex_);
        auto it=pending_.find(user);
        if(it!=pending_.end() && it->second==expected)pending_.erase(it);
    }
    AcquireSession acquire_=nullptr;
    void* context_=nullptr;
    diamond_v20::Binding binding_{};
    mutable std::mutex registryMutex_;
    std::map<std::uint32_t,std::shared_ptr<Pending>> pending_;
};
} // namespace diamond_v291::completion
