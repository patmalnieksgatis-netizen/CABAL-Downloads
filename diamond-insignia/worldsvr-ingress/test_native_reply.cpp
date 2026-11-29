#include "DiamondWorldSvrRankUpAdapter.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <sys/mman.h>
#include <type_traits>
namespace c=diamond_v291::completion;
namespace n=diamond_v291::native_reply;
template<class T> void Put(void* data,std::size_t at,T value) {
    std::memcpy(static_cast<unsigned char*>(data)+at,&value,sizeof(value));
}
static std::array<unsigned char,0x230> user{};
static std::array<unsigned char,0xa28> data{};
static const c::Identity owner{1004,16067,18,77};
static const std::array<std::uint8_t,7> success{0xe2,0xb7,7,0,0xda,0x0b,1};
static int sends=0,accepted=1;
static bool changeGeneration=false,reenter=false,transformOutgoing=false;
static c::NativeSession* active=nullptr;
static bool Send(void* context,const void* packet,std::size_t bytes) {
    assert(context==user.data() && bytes==7);
    assert(std::memcmp(packet,success.data(),7)==0);
    ++sends;
    if(transformOutgoing)static_cast<unsigned char*>(const_cast<void*>(packet))[0]^=1;
    if(changeGeneration)Put(user.data(),0xe4,std::uint32_t{19});
    if(reenter) {
        assert(active);
        assert(!active->SendRankUpSuccess(owner,success));
    }
    return accepted==1;
}
struct Session final:c::NativeSession {
    bool held=true;
    Session():NativeSession({data.data(),data.size(),nullptr},{user.data(),user.size(),Send}){}
    c::Identity Owner() const noexcept override{return owner;}
    bool HeldSessionMatches(const c::Identity& id) noexcept override {
        return held && id.userNum==owner.userNum && id.characterIdx==owner.characterIdx &&
               id.sessionGeneration==owner.sessionGeneration && id.intent==owner.intent;
    }
    bool Populate(diamond_v291::real_gamedata::RealServer01OdbcContext&,
                  diamond_v291::real_gamedata::Real0BDAHost&) noexcept override{return false;}
    bool ReserveSave(c::SaveReservation&) noexcept override{return false;}
    bool PublishSave(const c::SaveReservation&) noexcept override{return false;}
    bool ObserveSaveAck(c::NativeAckObservation&) noexcept override{return false;}
    void CancelBeforeCommit() noexcept override{held=false;}
    void ReleaseAfterReconciliation(const c::Identity&) noexcept override{held=false;}
};
static_assert(!std::is_copy_constructible_v<Session>);
static_assert(!std::is_copy_assignable_v<Session>);
static void Reset() {
    user.fill(0);data.fill(0);
    Put(user.data(),0,std::uintptr_t{0x10135e8});
    Put(user.data(),0xe4,std::uint32_t{18});
    Put(user.data(),0xe8,static_cast<void*>(data.data()));
    Put(user.data(),0xb0,std::int32_t{42});
    Put(user.data(),0x104,std::uint32_t{5});
    Put(data.data(),0x890,owner.userNum);Put(data.data(),0xa24,owner.characterIdx);
    accepted=1;changeGeneration=false;reenter=false;transformOutgoing=false;
}
int main() {
    Reset();
    n::Binding binding{user.data(),user.size(),Send};
#ifndef DIAMOND_ENABLE_0BDA_CLONE_TRIAL
    assert(!n::AbiMatches(binding));
    assert(n::Connection(binding,data.data(),data.size(),owner)==c::ReplyConnection::Unknown);
    assert(!n::Send(binding,data.data(),data.size(),owner,success) && sends==0);
    std::cout<<"DEFAULT_BOUND_NATIVE_REPLY_DISABLED=PASS\n";
    return 0;
#endif
    void* mapping=mmap(reinterpret_cast<void*>(0x1013000),4096,PROT_READ|PROT_WRITE,
                       MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    assert(mapping==reinterpret_cast<void*>(0x1013000));
    auto* table=reinterpret_cast<void*>(0x10135e8);
    for(const auto& entry:std::array<std::array<std::uintptr_t,2>,6>{{
            {0x58,0xb433b0},{0x88,0x411c90},{0x128,0xb3fce0},
            {0x138,0xb3fb40},{0x150,0xb3c570},{0x168,0xb30de0}}})
        Put(table,entry[0],entry[1]);
    assert(n::AbiMatches(binding));
    assert(n::Connection(binding,data.data(),data.size(),owner)==c::ReplyConnection::Open);
    {
        Session session;active=&session;
        assert(session.ReplyAbiVerified() && session.ConnectionForReply(owner)==c::ReplyConnection::Open);
        auto foreign=owner;foreign.intent++;
        assert(session.ConnectionForReply(foreign)==c::ReplyConnection::Unknown);
        assert(!session.SendRankUpSuccess(foreign,success) && sends==0);
        assert(session.SendRankUpSuccess(owner,success) && sends==1);
        assert(!session.SendRankUpSuccess(owner,success) && sends==1);
    }
    Reset();transformOutgoing=true;
    const auto input=success;
    assert(n::Send(binding,data.data(),data.size(),owner,success));
    assert(success==input);
    for(auto state:{2u,5u,6u}) {
        Reset();Put(user.data(),0x104,state);Put(user.data(),0xb0,std::int32_t{-1});
        assert(n::Connection(binding,data.data(),data.size(),owner)==c::ReplyConnection::Closed);
        const auto before=sends;
        assert(!n::Send(binding,data.data(),data.size(),owner,success) && sends==before);
    }
    for(int invalid=0;invalid<9;++invalid) {
        Reset();
        switch(invalid) {
            case 0:Put(user.data(),0xe4,std::uint32_t{19});break;
            case 1:Put(user.data(),0xe8,static_cast<void*>(nullptr));break;
            case 2:Put(data.data(),0x890,std::uint32_t{1});break;
            case 3:Put(data.data(),0xa24,std::uint32_t{1});break;
            case 4:Put(user.data(),0x104,std::uint32_t{0});break;
            case 5:Put(user.data(),0x104,std::uint32_t{4});break;
            case 6:Put(user.data(),0,std::uintptr_t{0});break;
            case 7:binding.readableUserBytes=0x100;break;
            case 8:Put(user.data(),0x104,std::uint32_t{2});break;
        }
        assert(n::Connection(binding,data.data(),data.size(),owner)==c::ReplyConnection::Unknown);
        const auto before=sends;
        assert(!n::Send(binding,data.data(),data.size(),owner,success) && sends==before);
        binding.readableUserBytes=user.size();
    }
    Reset();Put(table,0x150,std::uintptr_t{0});
    assert(!n::AbiMatches(binding));
    Put(table,0x150,std::uintptr_t{0xb3c570});
    for(int scenario=0;scenario<3;++scenario) {
        Reset();Session session;active=&session;
        accepted=scenario==0?0:1;changeGeneration=scenario==1;reenter=scenario==2;
        const auto before=sends;
        assert(!session.SendRankUpSuccess(owner,success) && sends==before+1);
        assert(!session.SendRankUpSuccess(owner,success) && sends==before+1);
    }
    Reset();Session session;session.held=false;
    assert(session.ConnectionForReply(owner)==c::ReplyConnection::Unknown);
    const auto before=sends;
    assert(!session.SendRankUpSuccess(owner,success) && sends==before);
    assert(munmap(mapping,4096)==0);
    std::cout<<"BOUND_NATIVE_REPLY_PROFILE_IDENTITY_AND_ACCEPTANCE=PASS\n"
             <<"BOUND_NATIVE_REPLY_REENTRANCE_AND_STALE_GENERATION=PASS\n";
}
