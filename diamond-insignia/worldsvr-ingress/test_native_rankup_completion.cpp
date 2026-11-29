// Completion ordering/identity/recovery fixtures. SQL and native actions are
// explicitly substituted; this test is not a live WorldSvr integration test.
#include "DiamondNativeRankUpCompletion.h"
#include <cassert>
#include <iostream>
#include <utility>
#include <vector>
namespace c=diamond_v291::completion;
namespace rg=diamond_v291::real_gamedata;
static bool readback=true,changeSessionOnRead=false;
static int reads=0;
static std::vector<int> events;
struct Port final:c::NativePort {
    bool held=true,apply=true,reserve=true,publish=true,abi=true,send=true;
    unsigned flags=0x802,outstanding=0,sends=0,releases=0;
    c::RankUpCompletion* operation=nullptr;
    int interruptAt=0;
    void Event(int step) {
        events.push_back(step);
        if(interruptAt==step)operation->MarkInDoubt();
    }
    bool HeldSessionMatches(const c::Identity& id) noexcept override {
        return held && id.userNum==5005 && id.characterIdx==24055 &&
               id.sessionGeneration==77 && id.intent==998877;
    }
    bool ApplyCommitted(const rg::RankUpCommitRecord& r) noexcept override {
        assert(held && r.operation.afterWexp.used==30007);
        Event(1);return apply;
    }
    bool ReserveSave(c::SaveReservation& r) noexcept override {
        assert(held);Event(2);r={flags,outstanding,100};return reserve;
    }
    bool PublishSave(const c::SaveReservation& r) noexcept override {
        assert(held && r.epoch==100);Event(3);return publish;
    }
    c::ReplyConnection connection=c::ReplyConnection::Open;
    c::ReplyConnection ConnectionForReply(const c::Identity&) noexcept override{return connection;}
    bool ReplyAbiVerified() const noexcept override{return abi;}
    bool SendRankUpSuccess(const c::Identity&,const std::array<std::uint8_t,7>& b) noexcept override {
        assert(held && reads>0);
        assert((b==std::array<std::uint8_t,7>{0xe2,0xb7,7,0,0xda,0x0b,1}));
        Event(5);++sends;return send;
    }
    void ReleaseAfterReconciliation(const c::Identity&) noexcept override {
        assert(held && (sends==1 || connection==c::ReplyConnection::Closed));events.push_back(6);++releases;held=false;
    }
};
static Port* currentPort=nullptr;
namespace diamond_v291::real_gamedata {
bool VerifySavedRankUpServer01(const std::string& connection,
                              const RankUpCommitRecord& r) noexcept {
    assert(connection=="fixture-no-connection" && currentPort && currentPort->held);
    assert(r.operation.characterIdx==24055 && r.inventoryAfter.size()==30);
    ++reads;currentPort->Event(4);
    if(changeSessionOnRead)currentPort->held=false;
    return readback;
}
}
static c::Identity identity(){return {5005,24055,77,998877};}
static std::unique_ptr<rg::RankUpCommitRecord> record(){
    auto r=std::make_unique<rg::RankUpCommitRecord>();
    r->sessionGeneration=77;
    auto& o=r->operation;
    o.durableIntent=998877;o.userNum=5005;o.characterIdx=24055;
    o.expectedRevision=5;o.appliedRevision=6;o.command=1;o.newBadgeGrade=2;
    o.beforeWexp={35000,90000,7};o.afterWexp={5000,90000,30007};
    o.newTickets=899;r->inventoryBefore.resize(30);r->inventoryAfter.resize(30);
    return r;
}
static std::array<unsigned char,18> ack(){
    std::array<unsigned char,18> a{0xe2,0xb7,18,0,0,0,0,0,47,0};
    const std::uint32_t ch=24055,flags=0x802;
    for(int i=0;i<4;++i){a[10+i]=ch>>(8*i);a[14+i]=flags>>(8*i);}
    return a;
}
static std::vector<unsigned char> nativeSave() {
    std::vector<unsigned char> packet(0x5433);
    const auto put=[&](std::size_t offset,std::uint64_t value,std::size_t n) {
        for(std::size_t i=0;i<n;++i)packet[offset+i]=value>>(8*i);
    };
    put(0,0xc8f3,2);put(4,packet.size(),4);put(12,46,2);
    put(14,69328,4); // Native field +0x1560 is independent of character ID.
    put(14+0x0d,24055,4);put(14+0x15ec,0x802,4);
    put(14+0x99,5000,8);put(14+0xa1,90000,8);put(14+0xa9,30007,8);
    return packet;
}
int main(){
    const auto packet=ack();
    {
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
#ifndef DIAMOND_ENABLE_0BDA_CLONE_TRIAL
        assert(!x.ReadyForCommit());
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::RecoveryRequired);
        assert(events.empty() && p.held && p.releases==0 && p.sends==0);
        std::cout<<"NATIVE_COMPLETION_PRODUCTION_DISABLED=PASS\n";
        return 0;
#else
        assert(x.ReadyForCommit());
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::WaitingForAck);
        assert(x.OnSaveRouted(identity(),0x802,100,0)==c::Result::SaveObserved);
        assert((events==std::vector<int>{1,2,3}) && reads==0 && p.sends==0);
        auto foreign=identity();foreign.sessionGeneration++;
        assert(x.OnSaveAck(foreign,packet.data(),18,101,1)==c::Result::IgnoredAck);
        assert(x.OnSaveAck(identity(),packet.data(),18,100,1)==c::Result::IgnoredAck);
        auto bad=packet;bad[10]++;
        assert(x.OnSaveAck(identity(),bad.data(),18,101,1)==c::Result::IgnoredAck);
        assert(reads==0 && p.sends==0);
        assert(x.OnSaveAck(identity(),packet.data(),18,101,1)==c::Result::Completed);
        assert((events==std::vector<int>{1,2,3,4,5,6}));
        assert(p.sends==1 && p.releases==1 && !p.held);
        assert(x.OnSaveAck(identity(),packet.data(),18,102,1)==c::Result::WrongPhase);
        assert(p.sends==1 && p.releases==1);
#endif
    }
    {
        events.clear();
        reads=0;
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        p.flags=0x800;
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::RecoveryRequired);
        assert((events==std::vector<int>{1,2}) && x.HasRetainedEvidence());
        assert(reads==0 && p.sends==0 && p.releases==0);
    }
    {
        events.clear();
        reads=0;
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::WaitingForAck);
        assert(x.OnSaveRouted(identity(),0x802,100,0)==c::Result::SaveObserved);
        p.held=false; // Disconnect while the native save is in flight.
        assert(x.OnSaveAck(identity(),packet.data(),18,101,1)==c::Result::RecoveryRequired);
        assert(x.HasRetainedEvidence() && reads==0 && p.sends==0 && p.releases==0);
    }
    {
        events.clear();reads=0;
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        x.MarkInDoubt(); // Lifecycle callback during the SQL commit.
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::RecoveryRequired);
        assert(x.HasRetainedEvidence());
        assert(events.empty() && reads==0 && p.sends==0 && p.releases==0);
        assert(!x.ReadyForCommit());
    }
    // The host can synchronously report teardown from within a callback.
    // Returning success from the callback must not undo that interruption.
    for(int step=1;step<=5;++step) {
        events.clear();reads=0;
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        p.operation=&x;p.interruptAt=step;
        auto result=x.AcceptCommitted(record(),"fixture-no-connection");
        if(step>=4) {
            assert(result==c::Result::WaitingForAck);
            assert(x.OnSaveRouted(identity(),0x802,100,0)==c::Result::SaveObserved);
            result=x.OnSaveAck(identity(),packet.data(),packet.size(),101,1);
        }
        assert(result==c::Result::RecoveryRequired && x.HasRetainedEvidence());
        assert(events.size()==static_cast<std::size_t>(step) && events.back()==step);
        assert(p.releases==0 && p.sends==(step==5?1u:0u));
    }
    for(auto connection:{c::ReplyConnection::Closed,c::ReplyConnection::Unknown,c::ReplyConnection::Open}) {
        events.clear();reads=0;
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        p.connection=connection;p.send=false;
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::WaitingForAck);
        assert(x.FinishDisconnectedTeardown()==c::Result::WrongPhase && p.held);
        assert(x.OnSaveRouted(identity(),0x802,100,0)==c::Result::SaveObserved);
        const auto result=x.OnSaveAck(identity(),packet.data(),18,101,1);
        if(connection==c::ReplyConnection::Closed) {
            assert(result==c::Result::Completed && reads==1 && p.sends==0);
        } else {
            assert(result==c::Result::RecoveryRequired && p.held);
            assert(x.FinishDisconnectedTeardown()==c::Result::RecoveryRequired);
            p.connection=c::ReplyConnection::Closed;
            readback=false;
            assert(x.FinishDisconnectedTeardown()==c::Result::RecoveryRequired && p.held);
            readback=true;
            assert(x.FinishDisconnectedTeardown()==c::Result::Completed && reads==3);
        }
        assert(x.FinishDisconnectedTeardown()==c::Result::Completed);
        assert(p.sends==(connection==c::ReplyConnection::Open?1u:0u) && p.releases==1);
    }
    for(unsigned invalid=0;invalid<10;++invalid) {
        events.clear();reads=0;
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::WaitingForAck);
        auto packed=nativeSave();
        std::size_t size=packed.size();
        switch(invalid) {
            case 0:packed[0]=0;break;
            case 1:packed[4]++;break;
            case 2:packed[12]=47;break;
            case 3:packed[14+0x0d]++;break;
            case 4:packed[14+0x99]++;break;
            case 5:packed[14+0xa1]++;break;
            case 6:packed[14+0xa9]++;break;
            case 7:packed[14+0x15ec]=0;break;
            case 8:size=20;break;
            case 9:size=0x4d001;break;
        }
        assert(x.OnNativeSaveRouted(identity(),packed.data(),size,100,0)==c::Result::RecoveryRequired);
        assert(x.HasRetainedEvidence() && p.sends==0 && p.releases==0 && reads==0);
    }
    {
        events.clear();reads=0;
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::WaitingForAck);
        const auto packed=nativeSave();
        assert(x.OnNativeSaveRouted(identity(),packed.data(),packed.size(),100,0)==c::Result::SaveObserved);
        assert(x.OnSaveAck(identity(),packet.data(),packet.size(),101,1)==c::Result::Completed);
        assert(p.sends==1 && p.releases==1 && reads==1);
    }
    {
        events.clear();reads=0;
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::WaitingForAck);
        auto packed=nativeSave();
        // A matching value in the unrelated first body field cannot attest
        // a different character serialized in the actual character field.
        for(int i=0;i<4;++i)packed[14+i]=24055u>>(8*i);
        packed[14+0x0d]++;
        assert(x.OnNativeSaveRouted(identity(),packed.data(),packed.size(),100,0)==c::Result::RecoveryRequired);
        assert(x.HasRetainedEvidence() && p.sends==0 && p.releases==0 && reads==0);
    }
    for (bool sameFlags : {false,true}) {
        // A newer save for this character can replace WExp even when its
        // flags omit inventory. A later expected ACK cannot restore ordering.
        events.clear();
        reads=0;
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::WaitingForAck);
        assert(x.OnSaveRouted(identity(),0x802,100,0)==c::Result::SaveObserved);
        auto otherSave=packet;
        auto source=identity();
        if (sameFlags) ++source.intent; // Host associated this ACK with another request.
        else otherSave[14]=0; // 0x800 instead of the reserved 0x802.
        assert(x.OnSaveAck(source,otherSave.data(),otherSave.size(),100,1)==c::Result::IgnoredAck);
        assert(x.OnSaveAck(source,otherSave.data(),otherSave.size(),102,1)==c::Result::RecoveryRequired);
        assert(x.OnSaveAck(identity(),packet.data(),packet.size(),103,1)==c::Result::WrongPhase);
        assert(x.HasRetainedEvidence() && reads==0 && p.sends==0 && p.releases==0);
    }
    {
        events.clear();
        reads=0;
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::WaitingForAck);
        assert(x.OnSaveRouted(identity(),0x802,100,0)==c::Result::SaveObserved);
        auto itc=packet;
        itc[8]=0xf0;itc[9]=7;
        const auto original=itc;
        assert(x.OnItcSaveAck(identity(),packet.data(),packet.size(),101,1)==c::Result::IgnoredAck);
        assert(x.OnSaveAck(identity(),itc.data(),itc.size(),101,1)==c::Result::IgnoredAck);
        assert(x.OnItcSaveAck(identity(),itc.data(),itc.size()-1,101,1)==c::Result::IgnoredAck);
        auto foreign=identity();++foreign.sessionGeneration;
        assert(x.OnItcSaveAck(foreign,itc.data(),itc.size(),101,1)==c::Result::IgnoredAck);
        assert(reads==0 && p.sends==0);
        assert(x.OnItcSaveAck(identity(),itc.data(),itc.size(),101,1)==c::Result::Completed);
        assert(itc==original && p.sends==1 && p.releases==1);
        assert(x.OnItcSaveAck(identity(),itc.data(),itc.size(),102,1)==c::Result::WrongPhase);
    }
    for (int conflict=0;conflict<6;++conflict) {
        events.clear();
        reads=0;
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::WaitingForAck);
        if(conflict==0) { // An ACK alone does not prove our route occurred.
            assert(x.OnSaveAck(identity(),packet.data(),18,101,1)==c::Result::RecoveryRequired);
        } else {
            auto sender=identity();
            auto unrelated=sender;++unrelated.characterIdx;
            assert(x.OnSaveRouted(unrelated,0x802,101,0)==c::Result::IgnoredEvent);
            assert(x.OnSaveRouted(sender,0x802,99,0)==c::Result::IgnoredEvent);
            assert(x.OnSaveRouted(sender,0x802,100,0)==c::Result::SaveObserved);
            if(conflict==1)++sender.intent;
            if(conflict==2)++sender.sessionGeneration;
            const auto epoch=conflict==3?100:101;
            const auto flags=conflict==4?0x800:0x802;
            const auto outstanding=conflict==5?1:0;
            assert(x.OnSaveRouted(sender,flags,epoch,outstanding)==c::Result::RecoveryRequired);
        }
        // The competing save need not have delivered an ACK yet.
        assert(x.OnSaveAck(identity(),packet.data(),18,103,1)==c::Result::WrongPhase);
        assert(x.HasRetainedEvidence() && reads==0 && p.sends==0 && p.releases==0);
    }
    for(int failure=0;failure<10;++failure){
        events.clear();reads=0;readback=true;changeSessionOnRead=false;
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        auto r=record();
        if(failure==0)r->sessionGeneration++;
        if(failure==1)p.apply=false;
        if(failure==2)p.reserve=false;
        if(failure==3)p.outstanding=1;
        if(failure==4)p.publish=false;
        if(failure==5)readback=false;
        if(failure==6)changeSessionOnRead=true;
        if(failure==7)p.send=false;
        auto started=x.AcceptCommitted(std::move(r),"fixture-no-connection");
        c::Result result=started;
        if(started==c::Result::WaitingForAck){
            assert(x.OnSaveRouted(identity(),0x802,100,0)==c::Result::SaveObserved);
            if(failure==8)p.abi=false;
            result=x.OnSaveAck(identity(),packet.data(),18,101,failure==9?2:1);
        }
        assert(result==(failure==8?c::Result::ReplyBlocked:c::Result::RecoveryRequired));
        assert(p.releases==0 && p.sends==(failure==7?1u:0u));
        // Failed/ambiguous send, timeout, bad readback or new session may not
        // be retried by delivering the same ACK again.
        assert(x.OnSaveAck(identity(),packet.data(),18,102,1)==c::Result::WrongPhase);
        assert(p.releases==0 && p.sends==(failure==7?1u:0u));
    }
    {
        Port p;currentPort=&p;c::RankUpCompletion x(p,identity());
        p.abi=false;assert(!x.ReadyForCommit());
        p.abi=true;p.held=false;assert(!x.ReadyForCommit());
        p.held=true;x.MarkInDoubt();assert(!x.ReadyForCommit());
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::RecoveryRequired);
        assert(x.HasRetainedEvidence());
        // A repeated result cannot replace retained recovery evidence.
        assert(x.AcceptCommitted(record(),"fixture-no-connection")==c::Result::WrongPhase);
        assert(p.sends==0 && p.releases==0);
    }
    std::cout<<"SQL_NATIVE_SAVE_RECONCILE_SINGLE_REPLY_ORDER=PASS\n"
             <<"SESSION_GENERATION_AND_AMBIGUOUS_SAVE_GATES=PASS\n"
             <<"UNCERTAIN_COMPLETION_RETAINS_FENCE=PASS\n"
             <<"REAL_NATIVE_PORT_AND_SQL_SUBSTITUTED=YES\n";
}
