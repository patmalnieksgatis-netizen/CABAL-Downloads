// V20 integration test: fake registry and bridge, no live SQL or server.
#include "DiamondNativeRuntime.h"
#include <cassert>
#include <array>
#include <cstdlib>
#include <vector>
#include <future>
#include <thread>
#include <chrono>
#include <iostream>
using namespace diamond_v19;
namespace gu=diamond_v291::gradeup0bda;
namespace rg=diamond_v291::real_gamedata;
namespace completion=diamond_v291::completion;
static int nativeReleases=0,nativeCancels=0,nativeDestroyed=0;
static void (*duringAcquire)() noexcept=nullptr;
static void (*duringPopulate)() noexcept=nullptr;
static void (*duringSql)() noexcept=nullptr;
static void (*duringPublish)() noexcept=nullptr;
static bool populateSucceeds=true;
static int nativeMutations=0;
static int nativeAckCalls=0,ackObservations=0,sqlReadbacks=0;
static bool ackObservationSucceeds=true;
static int nativeAckResult=0;
static void (*duringNativeAck)() noexcept=nullptr;
static int OriginalSaveAck(void*,ContextPrefix*) {
    ++nativeAckCalls;
    if(duringNativeAck)duringNativeAck();
    return nativeAckResult;
}
static void* nativeUninitUser=nullptr;
static void (*atNativeUninitialize)() noexcept=nullptr;
static int cleanupCalls=0;
static int OriginalUninitialize(void*,ContextPrefix*) {
    ++cleanupCalls;
    if(atNativeUninitialize)atNativeUninitialize();
    return 73;
}
struct Port final:completion::NativeSession {
    const void* nativeUser=nullptr;
    explicit Port(const void* user=nullptr):nativeUser(user){}
    ~Port(){++nativeDestroyed;}
    completion::Identity Owner() const noexcept override {return {5005,24055,77,998877};}
    bool Populate(rg::RealServer01OdbcContext& transaction,rg::Real0BDAHost&) noexcept override {
        transaction.odbcConnectionString="fixture-no-connection";
        transaction.attestedUserNum=5005;transaction.attestedCharacterIdx=24055;
        transaction.attestedSessionGeneration=77;
        transaction.attestedWorldUserCtx=nativeUser;
        if(duringPopulate)duringPopulate();
        return populateSucceeds;
    }
    void CancelBeforeCommit() noexcept override{++nativeCancels;}
    bool ObserveSaveAck(completion::NativeAckObservation& out) noexcept override {
        ++ackObservations;
        out={101,1};
        return ackObservationSucceeds;
    }
    bool HeldSessionMatches(const completion::Identity&) noexcept override{return true;}
    bool ApplyCommitted(const rg::RankUpCommitRecord&) noexcept override{++nativeMutations;return true;}
    bool ReserveSave(completion::SaveReservation& r) noexcept override{r={0x802,0,100};return true;}
    bool PublishSave(const completion::SaveReservation&) noexcept override {
        if(duringPublish)duringPublish();
        return true;
    }
    completion::ReplyConnection ConnectionForReply(const completion::Identity&) noexcept override{return completion::ReplyConnection::Open;}
    bool ReplyAbiVerified() const noexcept override{return true;}
    bool SendRankUpSuccess(const completion::Identity&,const std::array<std::uint8_t,7>&) noexcept override{return true;}
    void ReleaseAfterReconciliation(const completion::Identity&) noexcept override{++nativeReleases;}
};
static Port port;
static std::unique_ptr<completion::NativeSession> OpenSession(
    void*,void*,const ContextPrefix& ctx) noexcept {
    if(duringAcquire)duringAcquire();
    return std::make_unique<Port>(ctx.user);
}
// Process-lifetime host, matching the native callback binding lifetime.
static std::unique_ptr<completion::WorldSvrRankUpAdapter> adapter;
static std::vector<std::unique_ptr<completion::RankUpCompletion>> retained;
static int bridgeCalls=0,finishCalls=0,begins=0,freed=0;
static bool mismatchedOwner=false;
static gu::GameActionState nextState=gu::GameActionState::CommittedPendingSaveProof;
static gu::GameActionState observed=gu::GameActionState::InvalidPacket;
// Replace the actual transaction symbol only for this offline wiring test.
namespace diamond_v291::real_gamedata {
gu::GameActionResult Execute0BDARealServer01(const void*,const void*,std::size_t n,const Real0BDAHost& h,std::uint64_t reservedIntent) noexcept {
    assert(n==14 && h.transaction && reservedIntent==998877);
    ++bridgeCalls;
    if(duringSql)duringSql();
    if(nextState==gu::GameActionState::CommittedPendingSaveProof ||
       nextState==gu::GameActionState::InDoubtRecoveryRequired){
        auto record=std::make_unique<RankUpCommitRecord>();
        record->sessionGeneration=77;
        auto& o=record->operation;
        o.userNum=5005;o.characterIdx=24055;o.durableIntent=998877;
        o.expectedRevision=5;o.appliedRevision=6;o.command=1;o.newBadgeGrade=2;
        o.beforeWexp={35000,90000,7};o.afterWexp={5000,90000,30007};o.newTickets=899;
        record->inventoryBefore.resize(30);record->inventoryAfter.resize(30);
        if(nextState==gu::GameActionState::CommittedPendingSaveProof)
            h.transaction->committedRankUp=std::move(record);
        else h.transaction->recoveryRankUp=std::move(record);
    }
    gu::GameActionResult r{};r.state=nextState;return r;
}
bool VerifySavedRankUpServer01(const std::string&,const RankUpCommitRecord&) noexcept{
    ++sqlReadbacks;return true;
}
}
namespace diamond_v291::gradeup0bda {
Candidate ParseC2s(const void* data,std::size_t n) noexcept {
    Candidate r{};
    if(!data || n!=14)return r;
    auto* p=static_cast<const unsigned char*>(data);
    r.state=p[8]==0xda && p[9]==0x0b ? PacketState::Candidate:PacketState::Other;
    return r;
}
}
static void* Create() noexcept {
    auto* p=std::calloc(1,kMapBytes);
    if(p)Write<std::uint8_t>(p,0x20,1);
    return p;
}
static void Destroy(void* p) noexcept {
    std::free(Read<Handler*>(p,0));std::free(p);++freed;
}
static bool Append(void* p,Handler h) noexcept {
    auto* v=static_cast<Handler*>(std::malloc(sizeof(Handler)));
    if(!v)return false;
    *v=h;Write(p,0,v);Write(p,8,v+1);Write(p,16,v+1);return true;
}
static bool Begin(void*,void*,const ContextPrefix& native,diamond_v20::Request& r) noexcept {
    ++begins;r.fenceToken=&begins;r.bridge.transaction=&r.transaction;
    r.transaction.odbcConnectionString="fixture-no-connection";
    r.transaction.attestedUserNum=5005;r.transaction.attestedCharacterIdx=24055;
    if(mismatchedOwner)r.transaction.attestedCharacterIdx++;
    r.transaction.attestedSessionGeneration=77;
    r.transaction.attestedWorldUserCtx=native.user;
    r.completion=std::make_unique<completion::RankUpCompletion>(
        port,completion::Identity{5005,24055,77,998877});
    return true;
}
static void Finish(void*,diamond_v20::Request& r,const gu::GameActionResult& result) noexcept {
    assert(r.fenceToken);
    ++finishCalls;observed=result.state;
    retained.push_back(std::move(r.completion));
}
int main(){
    std::array<void*,kSlots> user{},other{};
    int a=1,b=2;
    user[kPlatinum]=&a;user[kPlatinumCancel]=&b;
    Host h{};h.exactElfVerified=h.startupBeforeAnyDispatch=h.nativeObjectLifetimeVerified=h.realGameBackendReady=true;
    h.userTable=user.data();h.otherTable=other.data();h.readableSlots=kSlots;
    h.createMap=Create;h.destroyMap=Destroy;h.append=Append;
    diamond_v20::Binding bind{};bind.begin=Begin;bind.finish=Finish;
    assert(diamond_v20::Register(h,bind)==Status::Blocked);
    bind.verifiedRestorableClone=bind.originalDispatcherAndFrameIntegrityVerified=
      bind.independentOwnerFenceAndSaveCompletionVerified=bind.actualReplyAbiVerified=true;
#ifndef DIAMOND_ENABLE_0BDA_CLONE_TRIAL
    assert(diamond_v20::Register(h,bind)==Status::Blocked);
    return 0;
#endif
    other[kDiamond]=&a;
    assert(diamond_v20::Register(h,bind)==Status::Collision);
    assert(!diamond_v20::binding && !user[kDiamond]);
    other[kDiamond]=nullptr;
    assert(diamond_v20::Register(h,bind)==Status::Installed);
    assert(user[kPlatinum]==&a && user[kPlatinumCancel]==&b);
    auto entry=*Read<Handler*>(user[kDiamond],0);
    unsigned char frame[14]={0xe2,0xb7,14,0,0,0,0,0,0xda,0x0b,1,0,3,0};
    completion::NativeQueuedContext native{{&a,frame,14},77};
    auto& c=native.prefix;
    assert(entry(nullptr,&c)==0);
    assert(bridgeCalls==1 && begins==1 && finishCalls==1);
    assert(observed==nextState && diamond_v20::pending.load()==1);
    assert(retained.size()==1 && retained[0]->GetState()==completion::State::WaitingForAck);
    nextState=gu::GameActionState::InDoubtRecoveryRequired;
    assert(entry(nullptr,&c)==0);
    assert(bridgeCalls==2 && finishCalls==2 && observed==nextState && diamond_v20::inDoubt.load()==1);
    assert(retained.size()==2 && retained[1]->GetState()==completion::State::RecoveryRequired);
    assert(retained[1]->HasRetainedEvidence());
    mismatchedOwner=true;
    assert(entry(nullptr,&c)==0);
    assert(bridgeCalls==2 && finishCalls==3 &&
           observed==gu::GameActionState::MissingWorldAuthority);
    mismatchedOwner=false;
    frame[8]=0x10;
    assert(entry(nullptr,&c)==0 && bridgeCalls==2);
    c.length=13;
    assert(entry(nullptr,&c)==0 && bridgeCalls==2);
    assert(diamond_v20::Register(h,bind)==Status::Blocked);
    Destroy(user[kDiamond]);
    // Test process is single-threaded; reset only fixture state on exit.
    user[kDiamond]=nullptr;diamond_v20::binding=nullptr;
    assert(freed==1);

    using namespace diamond_v291;
    struct Queued {
        completion::NativeQueuedContext context{};
        std::vector<unsigned char> packet;
        completion::LifecycleRoute route{};
    };
    struct Queue {
        completion::QueueOutcome outcome=completion::QueueOutcome::Submitted;
        std::vector<Queued> calls;
        static completion::QueueOutcome Push(void* opaque,void*,completion::LifecycleRoute route,
                                             const completion::NativeQueuedContext& ctx) noexcept {
            auto& self=*static_cast<Queue*>(opaque);
            if(self.outcome!=completion::QueueOutcome::Rejected) {
                Queued copy;copy.context=ctx;copy.route=route;
                if(ctx.prefix.length) {
                    auto* bytes=static_cast<const unsigned char*>(ctx.prefix.frame);
                    copy.packet.assign(bytes,bytes+ctx.prefix.length);
                }
                self.calls.push_back(std::move(copy));
            }
            return self.outcome;
        }
    } queue;
    frame[8]=0xda;c.length=14;
    nextState=gu::GameActionState::CommittedPendingSaveProof;
    auto* cleanup=Create();assert(Append(cleanup,OriginalUninitialize));
    Write<std::uint8_t>(cleanup,0x20,0);
    user[lifecycle::kUninitialize]=cleanup;
    auto* connect=Create();assert(Append(connect,OriginalUninitialize));other[1]=connect;
    auto* disconnect=Create();assert(Append(disconnect,OriginalUninitialize));other[2]=disconnect;
    auto* ackMap=Create();assert(Append(ackMap,OriginalSaveAck));other[save_ack::kSaveAck]=ackMap;
    lifecycle::Originals expected{OriginalUninitialize,OriginalUninitialize,OriginalUninitialize};
    const auto reset=[&] {
        if(user[kDiamond]) {Destroy(user[kDiamond]);user[kDiamond]=nullptr;}
        diamond_v20::binding=nullptr;lifecycle::Restore();
        *Read<Handler*>(ackMap,0)=OriginalSaveAck;
        save_ack::adapter=nullptr;save_ack::original=nullptr;
        adapter=std::make_unique<completion::WorldSvrRankUpAdapter>(
            OpenSession,nullptr,bind,completion::LifecycleQueue{&queue,Queue::Push});
        queue.calls.clear();queue.outcome=completion::QueueOutcome::Submitted;
        assert(InstallNativeRuntime(h,*adapter,expected,OriginalSaveAck)==Status::Installed);
        entry=*Read<Handler*>(user[kDiamond],0);
    };
    completion::NativeQueuedContext cleanupContext{{c.user,frame,14},77};
    cleanupContext.routing[32]=1;
    const auto deliver=[&](std::size_t index) {
        auto copy=queue.calls.at(index).context;
        auto packet=queue.calls.at(index).packet;
        copy.prefix.frame=packet.data();
        assert(copy.routing[32]==1);
        assert(lifecycle::Handle(nullptr,&copy.prefix)==73);
    };
    std::array<unsigned char,18> ack{0xe2,0xb7,18,0,0,0,0,0,0xf0,7};
    for(int i=0;i<4;++i){ack[10+i]=24055u>>(8*i);ack[14+i]=0x802u>>(8*i);}
    save_ack::QueuedContext queued{{c.user,ack.data(),ack.size()},77};
    duringPublish=[]() noexcept {
        assert(adapter->SaveRouted({5005,24055,77,998877},0x802,100,0)==completion::Result::SaveObserved);
    };
    reset();
    auto late=h;late.startupBeforeAnyDispatch=false;
    assert(!lifecycle::CanInstall(late,expected));
    const auto releaseBefore=nativeReleases;
    assert(entry(nullptr,&c)==0 && adapter->PendingCount()==1);
    assert(lifecycle::Handle(nullptr,&cleanupContext.prefix)==0);
    assert(lifecycle::Handle(nullptr,&cleanupContext.prefix)==0);
    assert(queue.calls.empty());
    const auto callsBefore=bridgeCalls;
    assert(entry(nullptr,&c)==0 && bridgeCalls==callsBefore);
    queued.generation=78;
    assert(save_ack::Handle(nullptr,&queued.prefix)==0 && queue.calls.empty());
    queued.generation=77;
    assert(save_ack::Handle(nullptr,&queued.prefix)==0);
    assert(nativeReleases==releaseBefore+1 && queue.calls.size()==1);
    // Queue acceptance alone cannot permit reuse of the same native storage.
    assert(adapter->PendingCount()==1);
    assert(entry(nullptr,&c)==0 && bridgeCalls==callsBefore);
    deliver(0);assert(adapter->PendingCount()==0);
    assert(lifecycle::Handle(nullptr,&cleanupContext.prefix)==73);
    for(auto outcome:{completion::QueueOutcome::Rejected,completion::QueueOutcome::Uncertain}) {
        reset();
        assert(entry(nullptr,&c)==0);
        assert(lifecycle::Handle(nullptr,&cleanupContext.prefix)==0);
        queue.outcome=outcome;
        assert(save_ack::Handle(nullptr,&queued.prefix)==0 && adapter->PendingCount()==1);
        queue.outcome=completion::QueueOutcome::Submitted;
        assert(!adapter->RetryDeferredLifecycle(c.user,77));
        assert(queue.calls.size()==1);
        assert(!adapter->RetryDeferredLifecycle(c.user,77) && queue.calls.size()==1);
        deliver(0);assert(adapter->PendingCount()==0);
    }

    // Acquisition itself can invoke native lifecycle code before it returns.
    reset();nativeUninitUser=&cleanupContext;
    duringAcquire=[]() noexcept {
        auto& ctx=*static_cast<completion::NativeQueuedContext*>(nativeUninitUser);
        assert(lifecycle::Handle(nullptr,&ctx.prefix)==0);
    };
    const auto beforeAcquire=bridgeCalls;
    assert(entry(nullptr,&c)==0 && bridgeCalls==beforeAcquire);
    duringAcquire=nullptr;
    assert(queue.calls.size()==1);deliver(0);assert(adapter->PendingCount()==0);
    // A concurrent cleanup must not prevent the request's own native callback
    // from acquiring the lifecycle boundary while SQL completion is pending.
    reset();
    std::promise<void> entered,proceed;
    auto enteredFuture=entered.get_future();
    auto proceedFuture=proceed.get_future();
    static std::promise<void>* sqlEntered=nullptr;
    static std::future<void>* sqlProceed=nullptr;
    sqlEntered=&entered;sqlProceed=&proceedFuture;
    duringSql=[]() noexcept {sqlEntered->set_value();sqlProceed->wait();};
    auto requestFuture=std::async(std::launch::async,[&]{return entry(nullptr,&c);});
    enteredFuture.wait();
    const auto beforeCleanup=cleanupCalls;
    auto cleanupFuture=std::async(std::launch::async,[&]{
        return lifecycle::Handle(nullptr,&cleanupContext.prefix);
    });
    assert(cleanupFuture.wait_for(std::chrono::milliseconds(30))==std::future_status::timeout);
    proceed.set_value();
    assert(requestFuture.wait_for(std::chrono::seconds(2))==std::future_status::ready);
    assert(requestFuture.get()==0);
    assert(cleanupFuture.get()==0 && cleanupCalls==beforeCleanup);
    duringSql=nullptr;
    assert(save_ack::Handle(nullptr,&queued.prefix)==0 && queue.calls.size()==1);
    deliver(0);assert(adapter->PendingCount()==0);
    // A cleanup already executing rejects reentrant acquisition before SQL.
    reset();
    const auto beforeReentry=bridgeCalls;
    static Handler reentrantRequest=nullptr;
    reentrantRequest=entry;
    atNativeUninitialize=[]() noexcept {
        auto& ctx=*static_cast<completion::NativeQueuedContext*>(nativeUninitUser);
        assert(reentrantRequest(nullptr,&ctx.prefix)==0);
    };
    assert(lifecycle::Handle(nullptr,&cleanupContext.prefix)==73);
    assert(bridgeCalls==beforeReentry && adapter->PendingCount()==0);
    atNativeUninitialize=nullptr;
    reset();
    nativeUninitUser=&cleanupContext;
    duringPopulate=[]() noexcept {
        auto& ctx=*static_cast<completion::NativeQueuedContext*>(nativeUninitUser);
        assert(lifecycle::Handle(nullptr,&ctx.prefix)==0);
    };
    const auto sqlBefore=bridgeCalls;
    assert(entry(nullptr,&c)==0 && bridgeCalls==sqlBefore);
    duringPopulate=nullptr;
    assert(queue.calls.size()==1 && adapter->PendingCount()==1);
    deliver(0);assert(adapter->PendingCount()==0);
    reset();
    assert(entry(nullptr,&c)==0);
    nativeAckResult=1;
    const auto beforeFailedAck=nativeReleases;
    assert(lifecycle::HandleDisconnect(nullptr,&cleanupContext.prefix)==0);
    assert(save_ack::Handle(nullptr,&queued.prefix)==1);
    assert(nativeReleases==beforeFailedAck && queue.calls.empty() && adapter->PendingCount()==1);
    nativeAckResult=0;
    reset();
    assert(entry(nullptr,&c)==0);
    cleanupContext.generation=78;
    assert(lifecycle::HandleConnect(nullptr,&cleanupContext.prefix)==0);
    assert(save_ack::Handle(nullptr,&queued.prefix)==0);
    assert(adapter->PendingCount()==1 && queue.calls.empty());
    cleanupContext.generation=77;
    duringPublish=nullptr;
    // Restore each installation route if rank-up registration collides.
    lifecycle::Restore();save_ack::adapter=nullptr;save_ack::original=nullptr;
    *Read<Handler*>(ackMap,0)=OriginalSaveAck;diamond_v20::binding=nullptr;
    assert(InstallNativeRuntime(h,*adapter,expected,OriginalSaveAck)==Status::Collision);
    assert(*Read<Handler*>(cleanup,0)==OriginalUninitialize);
    assert(*Read<Handler*>(connect,0)==OriginalUninitialize);
    assert(*Read<Handler*>(disconnect,0)==OriginalUninitialize);
    assert(*Read<Handler*>(ackMap,0)==OriginalSaveAck);
    std::cout<<"DEFERRED_CLEANUP_UNTIL_ACK_AND_QUEUE_DELIVERY=PASS\n"
             <<"QUEUE_REJECTION_RETRY_AND_UNCERTAIN_PUBLICATION=PASS\n"
             <<"GENERATION_REUSE_AND_PRECOMMIT_CANCELLATION=PASS\n"
             <<"THREE_LIFECYCLE_ROUTES_RESTORED_ON_COLLISION=PASS\n";
}
