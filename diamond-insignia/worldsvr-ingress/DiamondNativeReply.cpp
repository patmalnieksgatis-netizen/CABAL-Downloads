#include "DiamondNativeReply.h"
#include <array>
#include <cstring>

namespace diamond_v291::native_reply {
namespace {
template<class T> T Field(const void* data,std::size_t offset) noexcept {
    T value{};
    std::memcpy(&value,static_cast<const unsigned char*>(data)+offset,sizeof(value));
    return value;
}
}
bool AbiMatches(const Binding& binding) noexcept {
    if(!completion::RankUpCompletion::CloneEnabled() || !binding.user ||
       binding.readableUserBytes<0x230 || !binding.send)return false;
    constexpr std::uintptr_t table=0x10135e8;
    if(Field<std::uintptr_t>(binding.user,0)!=table)return false;
    // Five targets were read from the active operator session. The sender
    // target is also checked against its slot in the matched executable.
    constexpr std::array<std::array<std::uintptr_t,2>,6> callbacks{{
        {0x58,0xb433b0},{0x88,0x411c90},{0x128,0xb3fce0},
        {0x138,0xb3fb40},{0x150,0xb3c570},{0x168,0xb30de0}}};
    for(const auto& callback:callbacks) {
        if(Field<std::uintptr_t>(reinterpret_cast<const void*>(table),callback[0])
           !=callback[1])return false;
    }
    return true;
}
completion::ReplyConnection Connection(const Binding& binding,const void* data,
        std::size_t readableDataBytes,const completion::Identity& owner) noexcept {
    using completion::ReplyConnection;
    if(!AbiMatches(binding) || !data || readableDataBytes<0xa28 ||
       !owner.userNum || !owner.characterIdx || !owner.sessionGeneration ||
       Field<std::uint32_t>(binding.user,0xe4)!=owner.sessionGeneration ||
       Field<const void*>(binding.user,0xe8)!=data ||
       Field<std::uint32_t>(data,0x890)!=owner.userNum ||
       Field<std::uint32_t>(data,0xa24)!=owner.characterIdx)
        return ReplyConnection::Unknown;
    const auto state=Field<std::uint32_t>(binding.user,0x104);
    const auto socket=Field<std::int32_t>(binding.user,0xb0);
    // B3F6A0 closes the stream before the later OTHER2 queue changes state.
    // In that interval the observed active state 5 can have a closed socket.
    if((state==2 || state==5 || state==6) && socket==-1)
        return ReplyConnection::Closed;
    if(state==5 && socket>=0)return ReplyConnection::Open;
    return ReplyConnection::Unknown;
}
bool Send(const Binding& binding,const void* data,std::size_t readableDataBytes,
        const completion::Identity& owner,const std::array<std::uint8_t,7>& packet) noexcept {
    constexpr std::array<std::uint8_t,7> success{0xe2,0xb7,7,0,0xda,0x0b,1};
    if(packet!=success ||
       Connection(binding,data,readableDataBytes,owner)!=completion::ReplyConnection::Open)
        return false;
    try {
        // 75D4E0 dispatches through USERCONTEXT vtable +168 to B30DE0.
        // B30DE0 supplies encryption mode 1 to B3E460, whose Boolean result
        // distinguishes acceptance (1) from failure (0).
        // Preserve the staged reply if an existing PRE callback or encoder
        // transforms its caller-owned outgoing buffer.
        auto outgoing=packet;
        const bool accepted=binding.send(binding.user,outgoing.data(),outgoing.size());
        return accepted &&
               Connection(binding,data,readableDataBytes,owner)==completion::ReplyConnection::Open;
    } catch(...) {
        return false;
    }
}
} // namespace diamond_v291::native_reply
