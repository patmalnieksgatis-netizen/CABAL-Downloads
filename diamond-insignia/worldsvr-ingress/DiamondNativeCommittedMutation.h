#pragma once
#include "../native/real-gamedata-transaction/DiamondRankUpCommitRecord.h"
#include <cstddef>
#include <cstdint>

namespace diamond_v291::native_mutation {
// A41694..A416CD debits current WExp, credits used WExp and invokes 846E20.
// R8D is the required count. Its seventh argument is a stack DWORD.
// Call only under the provider's verified native lifetime and mutation lease.
using ConsumeItems=void (*)(void* data,int reason,std::uint32_t item,
    std::uint32_t mode,std::uint32_t quantity,std::uint16_t* slots,int count);
enum class Outcome { RejectedBeforeMutation, Applied, RecoveryRequired };
// Bounds establish readable native storage. Ownership/exclusivity is supplied
// by NativeSession, which must retain recovery ownership on any partial result.
// This helper changes native inventory/WExp only after SQL commit evidence.
Outcome ApplyCommitted(void* userData,std::size_t readableBytes,
    const real_gamedata::RankUpCommitRecord& committed,ConsumeItems consume) noexcept;
inline ConsumeItems OriginalConsumeItems() noexcept {
    return reinterpret_cast<ConsumeItems>(0x846e20);
}
} // namespace diamond_v291::native_mutation
