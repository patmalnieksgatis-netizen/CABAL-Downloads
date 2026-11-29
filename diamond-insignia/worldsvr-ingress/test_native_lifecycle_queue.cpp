#include "DiamondNativeLifecycleQueue.h"
#include <cassert>
#include <iostream>
#include <stdexcept>
namespace c=diamond_v291::completion;
namespace l=diamond_v291::lifecycle;
static std::array<unsigned char,64> allocation{};
static c::NativeQueuedContext captured{};
static int publications=0;
static bool failAllocation=false,throwAfterPublication=false;
static void* Allocate(std::size_t size) {
    assert(size<=allocation.size());
    return failAllocation?nullptr:allocation.data();
}
static void Enqueue(void* layer,const c::NativeQueuedContext* context,int priority) {
    assert(layer==&publications && priority==0);
    captured=*context;++publications;
    if(throwAfterPublication)throw std::runtime_error("publication uncertain");
}
int main() {
    l::NativeQueueApi api{Allocate,Enqueue};
    std::array<unsigned char,18> source{1,2,3};
    c::NativeQueuedContext ctx{{&api,source.data(),source.size()},77};
    ctx.routing.fill(0xa5);ctx.routing[32]=1;
    assert(l::ReplayNativeLifecycle(&api,&publications,c::LifecycleRoute::Disconnect,ctx)==c::QueueOutcome::Submitted);
    assert(captured.prefix.frame==allocation.data() && captured.prefix.frame!=source.data());
    assert(captured.routing==ctx.routing && captured.generation==77);
    assert(std::memcmp(allocation.data(),source.data(),source.size())==0);
    source[0]=9;assert(allocation[0]==1);
    failAllocation=true;
    assert(l::ReplayNativeLifecycle(&api,&publications,c::LifecycleRoute::Connect,ctx)==c::QueueOutcome::Rejected);
    assert(publications==1);
    failAllocation=false;throwAfterPublication=true;
    assert(l::ReplayNativeLifecycle(&api,&publications,c::LifecycleRoute::Connect,ctx)==c::QueueOutcome::Uncertain);
    assert(publications==2);
    ctx.prefix.length=0x4d001;
    assert(l::ReplayNativeLifecycle(&api,&publications,c::LifecycleRoute::Connect,ctx)==c::QueueOutcome::Rejected);
    assert(publications==2);
    std::cout<<"NATIVE_QUEUE_PACKET_OWNERSHIP_AND_CONTEXT_COPY=PASS\n";
}
