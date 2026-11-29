// V20 integration test: fake registry and bridge, no live SQL or server.
#include "DiamondNativeRuntime.h"
#include <cassert>
#include <array>
#include <cstdlib>
#include <vector>
#include <future>
#include <thread>
#include <chrono>
using namespace diamond_v19;
namespace gu=diamond_v291::gradeup0bda;
namespace rg=diamond_v291::real_gamedata;
namespace completion=diamond_v291::completion;
static int nativeReleases=0,nativeCancels=0,nativeDestroyed=0;
static void (*duringPopulate)() noexcept=nullptr;
static void (*duringSql)() noexcept=nullptr;
static void (*duringPublish)() noexcept=nullptr;
static int routesDuringPublish=0;
static bool populateSucceeds=true;
static int nativeMutations=0;
static int nativeAckCalls=0,ackObservations=0,sqlReadbacks=0;
static bool ackObservationSucceeds=true;
static int nativeAckResult=0;
static unsigned char* dispatchedAckPacket=nullptr;
static void (*duringNativeAck)() noexcept=nullptr;
static int OriginalSaveAck(void*,ContextPrefix*) {
    ++nativeAckCalls;
    if(duringNativeAck)duringNativeAck();
    return nativeAckResult;
}
static void* nativeUninitUser=nullptr;
static void (*atNativeUninitialize)() noexcept=nullptr;
static int OriginalUninitialize(void*,ContextPrefix*) {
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
    ContextPrefix c{&a,frame,14};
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
    adapter=std::make_unique<completion::WorldSvrRankUpAdapter>(OpenSession,nullptr,bind);
    assert(diamond_v20::Register(h,adapter->Binding())==Status::Installed);
    entry=*Read<Handler*>(user[kDiamond],0);
    frame[8]=0xda;c.length=14;
    nextState=gu::GameActionState::CommittedPendingSaveProof;
    const auto calls=bridgeCalls;
    duringPublish=[]() noexcept {
        assert(adapter->SaveRouted({5005,24055,77,998877},0x802,100,0)==
               completion::Result::SaveObserved);
        ++routesDuringPublish;
    };
    assert(entry(nullptr,&c)==0 && bridgeCalls==calls+1);
    duringPublish=nullptr;
    assert(adapter->PendingCount()==1 && nativeDestroyed==0);
    // The request has gone out of scope, but the actual session port remains.
    assert(entry(nullptr,&c)==0 && bridgeCalls==calls+1);
    assert(nativeCancels==1 && nativeDestroyed==1 && adapter->PendingCount()==1);
    completion::Identity owner{5005,24055,77,998877};
    assert(routesDuringPublish==1);
    std::array<unsigned char,18> ack{0xe2,0xb7,18,0,0,0,0,0,0xf0,7};
    for(int i=0;i<4;++i){ack[10+i]=24055u>>(8*i);ack[14+i]=0x802u>>(8*i);}
    auto* ackMap=Create();
    assert(Append(ackMap,OriginalSaveAck));
    other[diamond_v291::save_ack::kSaveAck]=ackMap;
    assert(!diamond_v291::save_ack::Install(h,*adapter));
    auto lateHost=h;lateHost.startupBeforeAnyDispatch=false;
    assert(!diamond_v291::save_ack::Install(lateHost,*adapter,OriginalSaveAck));
    assert(diamond_v291::save_ack::Install(h,*adapter,OriginalSaveAck));
    auto nativeAck=*Read<Handler*>(ackMap,0);
    assert(nativeAck==diamond_v291::save_ack::Handle);
    diamond_v291::save_ack::QueuedContext queued{{c.user,ack.data(),ack.size()},78};
    // An old queued generation cannot complete a reused user address.
    assert(nativeAck(nullptr,&queued.prefix)==0);
    assert(nativeAckCalls==1 && ackObservations==0 && adapter->PendingCount()==1);
    queued.generation=77;
    // Native pending-state clearing precedes the fresh SQL read and release.
    duringNativeAck=[]() noexcept {
        assert(ackObservations==1 && sqlReadbacks==0 && nativeReleases==0);
    };
    const auto originalAck=ack;
    assert(nativeAck(nullptr,&queued.prefix)==0);
    duringNativeAck=nullptr;
    assert(ack==originalAck && nativeAckCalls==2 && ackObservations==1 && sqlReadbacks==1);
    assert(adapter->PendingCount()==0 && nativeReleases==1 && nativeDestroyed==2);
    assert(nativeAck(nullptr,&queued.prefix)==0 && nativeAckCalls==3);
    assert(ackObservations==1 && sqlReadbacks==1 && nativeReleases==1);
    assert(Read<std::uint8_t>(ackMap,0x20)==1);
    Destroy(ackMap);other[diamond_v291::save_ack::kSaveAck]=nullptr;
    diamond_v291::save_ack::adapter=nullptr;diamond_v291::save_ack::original=nullptr;
    assert(adapter->ItcSaveAck(owner,ack.data(),18,102,1)==completion::Result::IgnoredEvent);
    assert(nativeReleases==1);
    // A known pre-commit rejection can release its lease.
    nextState=gu::GameActionState::RuleRejected;
    assert(entry(nullptr,&c)==0);
    assert(adapter->PendingCount()==0 && nativeCancels==2 && nativeDestroyed==3);
    // An interruption while loading the owner must be rejected before SQL.
    nextState=gu::GameActionState::CommittedPendingSaveProof;
    const auto beforeInterruptedLoad=bridgeCalls;
    duringPopulate=[]() noexcept {adapter->Interrupt({5005,24055,77,998877});};
    assert(entry(nullptr,&c)==0);
    duringPopulate=nullptr;
    assert(bridgeCalls==beforeInterruptedLoad && adapter->PendingCount()==0);
    assert(nativeCancels==3 && nativeDestroyed==4);
    // Native uninitialization can arrive while synchronous SQL is running.
    // The committed image must survive, without mutating a reset character.
    const auto mutationsBeforeReset=nativeMutations;
    auto* uninit=Create();
    assert(Append(uninit,OriginalUninitialize));
    Write<std::uint8_t>(uninit,0x20,0); // Actual operator-observed map flag.
    user[143]=uninit;
    auto unsafeHost=h;unsafeHost.startupBeforeAnyDispatch=false;
    assert(!diamond_v291::lifecycle::Install(unsafeHost,*adapter,OriginalUninitialize));
    assert(!diamond_v291::lifecycle::Install(h,*adapter));
    assert(diamond_v291::lifecycle::Install(h,*adapter,OriginalUninitialize));
    assert(Read<std::uint8_t>(uninit,0x20)==0);
    auto uninitHandler=*Read<Handler*>(uninit,0);
    // The same frame/user is forwarded and its return value is preserved.
    // Reset invalidation must already be visible when native cleanup begins.
    atNativeUninitialize=[]() noexcept {
        assert(adapter->SaveRouted({5005,24055,77,998877},0x802,100,0)==
               completion::Result::WrongPhase);
    };
    nativeUninitUser=c.user;
    duringSql=[]() noexcept {
        ContextPrefix context{nativeUninitUser,nullptr,0};
        assert(diamond_v291::lifecycle::Handle(nullptr,&context)==73);
    };
    assert(uninitHandler==&diamond_v291::lifecycle::Handle);
    assert(entry(nullptr,&c)==0);
    duringSql=nullptr;
    assert(nativeMutations==mutationsBeforeReset);
    assert(adapter->PendingCount()==1);
    assert(adapter->SaveRouted(owner,0x802,100,0)==completion::Result::WrongPhase);
    atNativeUninitialize=nullptr;
    Destroy(uninit);user[143]=nullptr;
    diamond_v291::lifecycle::adapter=nullptr;
    diamond_v291::lifecycle::original=nullptr;
    // Only the fixture can discard recovery ownership on process teardown.
    adapter=std::make_unique<completion::WorldSvrRankUpAdapter>(OpenSession,nullptr,bind);
    diamond_v20::binding=&adapter->Binding();
    // An uncertain transaction stays owned across disconnect and another begin.
    nextState=gu::GameActionState::InDoubtRecoveryRequired;
    assert(entry(nullptr,&c)==0 && adapter->PendingCount()==1);
    const auto uncertainCalls=bridgeCalls;
    adapter->Interrupt(owner);
    assert(adapter->SaveRouted(owner,0x802,100,0)==completion::Result::WrongPhase);
    assert(entry(nullptr,&c)==0 && bridgeCalls==uncertainCalls);
    assert(adapter->PendingCount()==1 && nativeReleases==1 && nativeCancels==4);
    // locking=0 permits another native thread to uninitialize this user.
    // Cover both a SQL request and rejection before any commit.
    for(bool rejectDuringPopulate:{false,true}) {
        adapter=std::make_unique<completion::WorldSvrRankUpAdapter>(OpenSession,nullptr,bind);
        diamond_v20::binding=&adapter->Binding();
        nextState=gu::GameActionState::CommittedPendingSaveProof;
        auto* concurrentUninit=Create();
        assert(Append(concurrentUninit,OriginalUninitialize));
        Write<std::uint8_t>(concurrentUninit,0x20,0);
        user[143]=concurrentUninit;
        assert(diamond_v291::lifecycle::Install(h,*adapter,OriginalUninitialize));
        static std::promise<void> cleanupStartedPromise,cleanupDonePromise;
        static std::future<void> cleanupStarted,cleanupDone;
        static std::thread cleanupThread;
        cleanupStartedPromise=std::promise<void>();
        cleanupDonePromise=std::promise<void>();
        cleanupStarted=cleanupStartedPromise.get_future();
        cleanupDone=cleanupDonePromise.get_future();
        const auto beforeConcurrentMutation=nativeMutations;
        const auto beforeConcurrentSql=bridgeCalls;
        const auto waitForCleanup=[]() noexcept {
            cleanupThread=std::thread([]() {
                cleanupStartedPromise.set_value();
                ContextPrefix context{nativeUninitUser,nullptr,0};
                assert(diamond_v291::lifecycle::Handle(nullptr,&context)==73);
                cleanupDonePromise.set_value();
            });
            cleanupStarted.wait();
            assert(cleanupDone.wait_for(std::chrono::milliseconds(50))==std::future_status::timeout);
        };
        populateSucceeds=!rejectDuringPopulate;
        if(rejectDuringPopulate)duringPopulate=waitForCleanup;
        else duringSql=waitForCleanup;
        assert(entry(nullptr,&c)==0);
        duringPopulate=nullptr;duringSql=nullptr;
        cleanupThread.join();
        populateSucceeds=true;
        assert(nativeMutations==beforeConcurrentMutation+(rejectDuringPopulate?0:1));
        assert(bridgeCalls==beforeConcurrentSql+(rejectDuringPopulate?0:1));
        assert(adapter->PendingCount()==(rejectDuringPopulate?0u:1u));
        assert(adapter->SaveRouted(owner,0x802,100,0)==(rejectDuringPopulate?
               completion::Result::IgnoredEvent:completion::Result::WrongPhase));
        assert(Read<std::uint8_t>(concurrentUninit,0x20)==0);
        Destroy(concurrentUninit);user[143]=nullptr;
        diamond_v291::lifecycle::adapter=nullptr;
        diamond_v291::lifecycle::original=nullptr;
    }
    for(int failure=0;failure<4;++failure) {
        adapter=std::make_unique<completion::WorldSvrRankUpAdapter>(OpenSession,nullptr,bind);
        diamond_v20::binding=&adapter->Binding();
        nextState=gu::GameActionState::CommittedPendingSaveProof;
        duringPublish=[]() noexcept {
            assert(adapter->SaveRouted({5005,24055,77,998877},0x802,100,0)==
                   completion::Result::SaveObserved);
        };
        assert(entry(nullptr,&c)==0);
        duringPublish=nullptr;
        auto* failureAck=Create();assert(Append(failureAck,OriginalSaveAck));
        other[diamond_v291::save_ack::kSaveAck]=failureAck;
        assert(diamond_v291::save_ack::Install(h,*adapter,OriginalSaveAck));
        auto failedFrame=ack;
        queued={{c.user,failedFrame.data(),failedFrame.size()},77};
        const auto oldReads=sqlReadbacks,oldReleases=nativeReleases,oldAckCalls=nativeAckCalls;
        if(failure==0)ackObservationSucceeds=false;
        if(failure==1)nativeAckResult=53;
        if(failure==2)duringNativeAck=[]() noexcept {adapter->Interrupt({5005,24055,77,998877});};
        if(failure==3)duringNativeAck=[]() noexcept {
            // The dispatcher can release or reuse its frame after processing.
            // Completion must use its own copy of the delivered packet.
            std::memset(dispatchedAckPacket,0,18);
        };
        dispatchedAckPacket=failedFrame.data();
        assert(diamond_v291::save_ack::Handle(nullptr,&queued.prefix)==nativeAckResult);
        assert(nativeAckCalls==oldAckCalls+1);
        assert(sqlReadbacks==oldReads+(failure==3?1:0));
        assert(nativeReleases==oldReleases+(failure==3?1:0));
        assert(adapter->PendingCount()==(failure==3?0u:1u));
        if(failure==3)assert((failedFrame==std::array<unsigned char,18>{}));
        ackObservationSucceeds=true;nativeAckResult=0;duringNativeAck=nullptr;
        Destroy(failureAck);other[diamond_v291::save_ack::kSaveAck]=nullptr;
        diamond_v291::save_ack::adapter=nullptr;diamond_v291::save_ack::original=nullptr;
    }
    Destroy(user[kDiamond]);user[kDiamond]=nullptr;diamond_v20::binding=nullptr;
    // The combined startup entry restores both native handlers when rank-up
    // registration encounters a collision or cannot allocate its map.
    auto* startupCleanup=Create();assert(Append(startupCleanup,OriginalUninitialize));
    Write<std::uint8_t>(startupCleanup,0x20,0);
    auto* startupAck=Create();assert(Append(startupAck,OriginalSaveAck));
    user[143]=startupCleanup;other[2032]=startupAck;
    user[2032]=&a; // ACK installation must use the OTHER registry.
    auto installRuntime=[&](const Host& host) {
        return diamond_v291::InstallNativeRuntime(host,*adapter,OriginalUninitialize,OriginalSaveAck);
    };
    auto routesOriginal=[&]() {
        assert(*Read<Handler*>(startupCleanup,0)==OriginalUninitialize);
        assert(*Read<Handler*>(startupAck,0)==OriginalSaveAck);
        assert(!diamond_v291::lifecycle::adapter && !diamond_v291::save_ack::adapter);
        assert(!diamond_v20::binding && !user[kDiamond] && user[2032]==&a);
    };
    other[kDiamond]=&a;
    assert(installRuntime(h)==Status::Collision);routesOriginal();
    other[kDiamond]=nullptr;
    auto allocationFailure=h;allocationFailure.createMap=[]() noexcept -> void* {return nullptr;};
    assert(installRuntime(allocationFailure)==Status::AllocationFailed);routesOriginal();
    assert(installRuntime(h)==Status::Installed);
    assert(*Read<Handler*>(startupCleanup,0)==diamond_v291::lifecycle::Handle);
    assert(*Read<Handler*>(startupAck,0)==diamond_v291::save_ack::Handle);
    assert(user[kPlatinum]==&a && user[kPlatinumCancel]==&b && user[2032]==&a);
    assert(Read<std::uint8_t>(startupCleanup,0x20)==0 && Read<std::uint8_t>(startupAck,0x20)==1);
    Destroy(user[kDiamond]);user[kDiamond]=nullptr;diamond_v20::binding=nullptr;
    Destroy(startupCleanup);user[143]=nullptr;
    Destroy(startupAck);other[2032]=nullptr;user[2032]=nullptr;
    diamond_v291::lifecycle::adapter=nullptr;diamond_v291::lifecycle::original=nullptr;
    diamond_v291::save_ack::adapter=nullptr;diamond_v291::save_ack::original=nullptr;
    std::puts("NATIVE_LOCKING_ZERO_CLEANUP_WAITS_FOR_ACTIVE_REQUEST=PASS");
    std::puts("SYNCHRONOUS_SAVE_ROUTE_BEFORE_FINISH=PASS");
    std::puts("REGISTERED_OWNER_SAVE_ACK_TO_COMPLETION=PASS");
    std::puts("NATIVE_ACK_FAILURE_RETAINS_RECOVERY_SESSION=PASS");
    std::puts("COMBINED_STARTUP_RESTORES_ROUTES_ON_FAILURE=PASS");
    std::puts("HOST_BEGIN_FINISH_AND_QUEUED_EVENTS=PASS");
    std::puts("PENDING_SESSION_AND_RECOVERY_OWNERSHIP=PASS");
    std::puts("NATIVE_SESSION_FACTORY_AND_SQL_SUBSTITUTED=YES");

}
