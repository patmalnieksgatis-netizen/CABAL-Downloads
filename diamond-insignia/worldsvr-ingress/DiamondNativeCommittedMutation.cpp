#include "DiamondNativeCommittedMutation.h"
#include <algorithm>
#include <array>
#include <bitset>
#include <cstring>

namespace diamond_v291::native_mutation {
#ifdef DIAMOND_ENABLE_0BDA_CLONE_TRIAL
namespace {
constexpr std::size_t kInventory=0x6508,kStride=48,kSlots=522,kRow=30;
constexpr std::size_t kNativeBytes=kInventory+kStride*kSlots;
constexpr std::uint32_t kTicket=33554961;
template<class T> T Field(const void* data,std::size_t offset) noexcept {
    T value{};std::memcpy(&value,static_cast<const unsigned char*>(data)+offset,sizeof(value));
    return value;
}
template<class T> void Store(void* data,std::size_t offset,T value) noexcept {
    std::memcpy(static_cast<unsigned char*>(data)+offset,&value,sizeof(value));
}
bool SameLedger(const real_gamedata::WarExpLedger& a,
                const real_gamedata::WarExpLedger& b) noexcept {
    return a.current==b.current && a.earned==b.earned && a.used==b.used;
}
real_gamedata::WarExpLedger Ledger(const void* data) noexcept {
    return {Field<std::int64_t>(data,0x16e0),Field<std::int64_t>(data,0x16e8),
            Field<std::int64_t>(data,0x16f0)};
}
bool MatchesInventory(const unsigned char* inventory,
                      const std::vector<std::uint8_t>& saved) noexcept {
    if(saved.empty() || saved.size()%kRow || saved.size()>kSlots*kRow)return false;
    std::bitset<512> seen;
    std::size_t used=0;
    for(std::size_t index=0;index<kSlots;++index) {
        const auto* entry=inventory+index*kStride;
        const auto occupied=Field<std::uint32_t>(entry,4);
        if(!occupied)continue;
        const auto slot=Field<std::uint32_t>(entry,0);
        if(occupied!=1 || slot<47 || slot>511 || seen.test(slot))return false;
        seen.set(slot);++used;
        bool found=false;
        for(std::size_t at=0;at<saved.size();at+=kRow) {
            const auto* row=saved.data()+at;
            if(Field<std::uint16_t>(row,24)!=slot)continue;
            if(found || std::memcmp(entry+8,row,24) ||
               Field<std::uint32_t>(entry,32)!=Field<std::uint32_t>(row,26))
                return false;
            found=true;
        }
        if(!found)return false;
    }
    return used==saved.size()/kRow;
}
}
#endif
Outcome ApplyCommitted(void* userData,std::size_t readableBytes,
        const real_gamedata::RankUpCommitRecord& record,ConsumeItems consume) noexcept {
#ifndef DIAMOND_ENABLE_0BDA_CLONE_TRIAL
    (void)userData;(void)readableBytes;(void)record;(void)consume;
    return Outcome::RejectedBeforeMutation;
#else
    const auto reject=Outcome::RejectedBeforeMutation;
    if(!userData || readableBytes<kNativeBytes || !consume)return reject;
    const auto& operation=record.operation;
    const auto& plan=record.ticketDebit;
    const auto debit=real_gamedata::PlanWarExpDebit(operation.beforeWexp,30000);
    if(!operation.userNum || !operation.characterIdx || !operation.durableIntent ||
       !record.sessionGeneration || operation.command!=1 || operation.newBadgeGrade!=2 ||
       !debit.valid || !SameLedger(debit.after,operation.afterWexp) ||
       Field<std::uint32_t>(userData,0xa24)!=operation.characterIdx ||
       !SameLedger(Ledger(userData),operation.beforeWexp) ||
       plan.status!=gradeup0bda::SelectionVerdict::ExactDebitPlan ||
       plan.exactPlannedDebit!=100 || !plan.selectedCount ||
       plan.selectedCount>plan.slots.size() ||
       record.selectedSlots.size()!=plan.selectedCount ||
       record.inventoryBefore.size()!=record.inventoryAfter.size())
        return reject;
    auto* inventory=static_cast<unsigned char*>(userData)+kInventory;
    if(!MatchesInventory(inventory,record.inventoryBefore))return reject;

    std::array<std::uint16_t,gradeup0bda::kMaxAttestableEntries> slots{};
    std::bitset<kSlots> selected;
    std::uint32_t planned=0;
    // Validate the complete expected SQL delta before calling native code.
    // The current SQL backend supports partial stacks for this operation.
    try {
        auto expected=record.inventoryBefore;
        for(std::size_t i=0;i<plan.selectedCount;++i) {
            const auto& item=plan.slots[i];
            const auto& mapping=record.selectedSlots[i];
            if(item.slot>=kSlots || selected.test(item.slot) ||
               mapping.selectedWorldSlot!=item.slot || !mapping.persistedSerial ||
               !item.debitPlanned || item.availableBefore>999 ||
               item.debitPlanned!=std::min(100-planned,item.availableBefore) ||
               item.debitPlanned>=item.availableBefore || item.removeEmptyRecord ||
               item.expectedRemaining!=item.availableBefore-item.debitPlanned)
                return reject;
            selected.set(item.slot);slots[i]=item.slot;
            planned+=item.debitPlanned;
            const auto* entry=inventory+item.slot*kStride;
            if(Field<std::uint32_t>(entry,0)!=mapping.persistedPhysicalSlot ||
               Field<std::uint64_t>(entry,8)!=kTicket ||
               Field<std::uint64_t>(entry,16)!=mapping.persistedSerial ||
               Field<std::uint64_t>(entry,24)!=item.availableBefore)
                return reject;
            bool found=false;
            for(std::size_t at=0;at<expected.size();at+=kRow) {
                auto* row=expected.data()+at;
                if(Field<std::uint16_t>(row,24)!=mapping.persistedPhysicalSlot)continue;
                if(found)return reject;
                Store(row,16,static_cast<std::uint64_t>(item.expectedRemaining));
                found=true;
            }
            if(!found)return reject;
        }
        if(planned!=100 || expected!=record.inventoryAfter)return reject;
    } catch(...) {
        return reject;
    }
    // Original 846E20 owns native dirty flags and item notifications. A void
    // return cannot attest completion, so independently inspect the outcome.
    Store(userData,0x16e0,operation.afterWexp.current);
    Store(userData,0x16f0,operation.afterWexp.used);
    try {
        consume(userData,0xc834,kTicket,1,100,slots.data(),plan.selectedCount);
    } catch(...) {
        return Outcome::RecoveryRequired;
    }
    if(!MatchesInventory(inventory,record.inventoryAfter) ||
       !SameLedger(Ledger(userData),operation.afterWexp))
        return Outcome::RecoveryRequired;
    return Outcome::Applied;
#endif
}
} // namespace diamond_v291::native_mutation
