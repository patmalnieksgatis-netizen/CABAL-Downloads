#include "DiamondNativeCommittedMutation.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <stdexcept>
namespace n=diamond_v291::native_mutation;
namespace rg=diamond_v291::real_gamedata;
namespace gu=diamond_v291::gradeup0bda;
template<class T> void put(void* raw,std::size_t at,T value) {
    std::memcpy(static_cast<unsigned char*>(raw)+at,&value,sizeof(value));
}
template<class T> T get(const void* raw,std::size_t at) {
    T value;std::memcpy(&value,static_cast<const unsigned char*>(raw)+at,sizeof(value));return value;
}
static unsigned calls=0;
static int fault=0;
static void Consume(void* data,int reason,std::uint32_t item,std::uint32_t mode,
                    std::uint32_t quantity,std::uint16_t* slots,int count) {
    ++calls;
    assert(reason==0xc834 && item==33554961 && mode==1 && quantity==100 && count==1);
    assert(slots[0]==3);
    assert(get<std::int64_t>(data,0x16e0)==5000);
    assert(get<std::int64_t>(data,0x16f0)==30007);
    if(fault==1)return;
    put(data,0x6508+48*3+24,std::uint64_t{899});
    if(fault==2) {
        put(data,0x6508+48*3+24,std::uint64_t{949});
        throw std::runtime_error("partial native consumption");
    }
    if(fault==3)put(data,0x16e8,std::int64_t{0});
    if(fault==4)put(data,0x6508+48*9+16,std::uint64_t{99});
}
static rg::RankUpCommitRecord Record(std::vector<unsigned char>& data) {
    data.assign(0x6508+48*522,0);
    put(data.data(),0xa24,std::uint32_t{24055});
    put(data.data(),0x16e0,std::int64_t{35000});
    put(data.data(),0x16e8,std::int64_t{90000});
    put(data.data(),0x16f0,std::int64_t{7});
    rg::RankUpCommitRecord record;
    auto& o=record.operation;
    o.userNum=5005;o.characterIdx=24055;o.durableIntent=9;
    o.command=1;o.newBadgeGrade=2;o.beforeWexp={35000,90000,7};o.afterWexp={5000,90000,30007};
    record.sessionGeneration=77;
    record.ticketDebit.status=gu::SelectionVerdict::ExactDebitPlan;
    record.ticketDebit.exactPlannedDebit=100;record.ticketDebit.selectedCount=1;
    record.ticketDebit.selectedUnits=999;
    record.ticketDebit.slots[0]={3,999,100,899,false};
    record.ticketDebit.slots[1]={9,950,0,950,false};
    record.selectedSlots={{3,47,101}};
    const std::array<diamond_v291::inventory::B0WorldToPersistedSlot,2> mappings{{{3,47,101},{9,82,102}}};
    record.inventoryBefore.resize(60);
    for(std::size_t i=0;i<2;++i) {
        auto* entry=data.data()+0x6508+48*mappings[i].selectedWorldSlot;
        put(entry,0,std::uint32_t{mappings[i].persistedPhysicalSlot});
        put(entry,4,std::uint32_t{1});put(entry,8,std::uint64_t{33554961});
        put(entry,16,mappings[i].persistedSerial);
        put(entry,24,std::uint64_t{record.ticketDebit.slots[i].availableBefore});
        auto* row=record.inventoryBefore.data()+30*i;
        std::memcpy(row,entry+8,24);
        put(row,24,mappings[i].persistedPhysicalSlot);
    }
    record.inventoryAfter=record.inventoryBefore;
    put(record.inventoryAfter.data(),16,std::uint64_t{899});
    return record;
}
int main() {
    std::vector<unsigned char> data;
    auto record=Record(data);
#ifndef DIAMOND_ENABLE_0BDA_CLONE_TRIAL
    const auto before=data;
    assert(n::ApplyCommitted(data.data(),data.size(),record,Consume)==n::Outcome::RejectedBeforeMutation);
    assert(calls==0 && data==before);
    std::cout<<"DEFAULT_NATIVE_MUTATION_DISABLED=PASS\n";
    return 0;
#endif
    assert(n::ApplyCommitted(data.data(),data.size(),record,Consume)==n::Outcome::Applied);
    assert(calls==1 && get<std::int64_t>(data.data(),0x16e0)==5000);
    assert(get<std::int64_t>(data.data(),0x16e8)==90000);
    assert(get<std::int64_t>(data.data(),0x16f0)==30007);
    assert(n::ApplyCommitted(data.data(),data.size(),record,Consume)==n::Outcome::RejectedBeforeMutation);
    for(int invalid=0;invalid<10;++invalid) {
        record=Record(data);const auto before=calls;
        switch(invalid) {
            case 0:put(data.data(),0xa24,std::uint32_t{2});break;
            case 1:put(data.data(),0x16f0,std::int64_t{8});break;
            case 2:record.selectedSlots[0].persistedSerial=900;break;
            case 3:
                record.ticketDebit.selectedCount=2;
                record.ticketDebit.slots[1]=record.ticketDebit.slots[0];
                record.selectedSlots.push_back(record.selectedSlots[0]);
                break;
            case 4:record.inventoryAfter[16]=2;break;
            case 5:record.operation.afterWexp.earned++;break;
            case 6:record.ticketDebit.slots[0].removeEmptyRecord=true;break;
            case 7:record.inventoryBefore[24]=0;break;
            case 8:put(data.data(),0x6508+48*9+24,std::uint64_t{951});break;
            case 9:
                // Native consumption exhausts the requested quantity in slot
                // order. A fabricated 50/50 split must fail before mutation.
                record.ticketDebit.selectedCount=2;
                record.ticketDebit.slots[0]={3,999,50,949,false};
                record.ticketDebit.slots[1]={9,950,50,900,false};
                record.selectedSlots.push_back({9,82,102});
                put(record.inventoryAfter.data(),16,std::uint64_t{949});
                put(record.inventoryAfter.data()+30,16,std::uint64_t{900});
                break;
        }
        const auto snapshot=data;
        assert(n::ApplyCommitted(data.data(),data.size(),record,Consume)==n::Outcome::RejectedBeforeMutation);
        assert(calls==before && data==snapshot);
    }
    for(fault=1;fault<=4;++fault) {
        record=Record(data);
        assert(n::ApplyCommitted(data.data(),data.size(),record,Consume)==n::Outcome::RecoveryRequired);
        assert(get<std::int64_t>(data.data(),0x16e0)==5000);
        assert(get<std::int64_t>(data.data(),0x16f0)==30007);
    }
    record=Record(data);
    assert(n::ApplyCommitted(data.data(),data.size()-1,record,Consume)==n::Outcome::RejectedBeforeMutation);
    std::cout<<"NATIVE_COMMIT_BEFORE_AND_AFTER_STATE_VERIFIED=PASS\n"
             <<"NATIVE_PARTIAL_MUTATION_REQUIRES_RECOVERY=PASS\n";
}
