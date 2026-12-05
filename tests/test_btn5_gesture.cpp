#include "external_power_key.h"
#include "sleep_cancel_policy.h"
#include <cassert>
#include <cstring>
#include <cstdio>
using ExternalKey::Action;
struct Fixture {
    ExternalKey::Gesture key; uint32_t ms=0; unsigned sleeps=0, fives=0;
    void sample(bool pressed, uint32_t length) {
        for(uint32_t i=0;i<length;i+=10) {
            auto a=key.sample(ms,pressed);
            if(a==Action::Sleep) ++sleeps;
            if(a==Action::Five) ++fives;
            ms+=10;
        }
    }
};
int main(){
    {Fixture f; f.sample(false,100);f.sample(true,2000);f.sample(false,100);assert(!f.sleeps);}
    {Fixture f; f.sample(false,100);f.sample(true,3010);assert(!f.sleeps);f.sample(true,100);f.sample(false,100);assert(f.sleeps==1 && !f.fives);}
    {Fixture f; f.sample(false,100);f.sample(true,12000);f.sample(false,200);assert(f.sleeps==1 && !f.fives);}
    {Fixture f; f.sample(true,8000);f.sample(false,100);assert(!f.sleeps&&!f.fives);f.sample(true,3500);f.sample(false,100);assert(f.sleeps==1);}
    {Fixture f;f.sample(false,100);for(int i=0;i<5;i++){f.sample(true,120);f.sample(false,180);}assert(f.fives==1&&!f.sleeps);}
    {Fixture f; f.sample(false,100);f.sample(true,100);f.sample(false,150);f.sample(true,3500);f.sample(false,100);assert(!f.sleeps&&!f.fives);}
    {Fixture f; f.sample(false,100);f.sample(true,3200);f.ms+=100;f.sample(true,4000);f.sample(false,100);assert(!f.sleeps);}
    {Fixture f;f.ms=UINT32_MAX-1500;f.sample(false,100);f.sample(true,3500);f.sample(false,100);assert(f.sleeps==1);}
    using namespace SleepCancelPolicy;
    assert(!blockReason(true,false,true,false,false));
    assert(!strcmp(blockReason(true,false,true,true,true),"CANCEL ACK PENDING"));
    assert(!strcmp(blockReason(true,true,true,true,true),"SOS ACTIVE"));
    assert(!strcmp(blockReason(true,false,false,true,true),"NVS UNSAFE"));
    assert(!strcmp(blockReason(true,false,true,true,false),"CANCEL NOT SAVED"));
    assert(!strcmp(blockReason(false,false,true,false,false),"IDENTITY NOT READY"));
    for(unsigned n=0;n<=4;n++){
        auto s=F05Recovery::make(2,1,0,16,n,F05Recovery::kCancelPending);
        assert(F05Recovery::valid(s,2,17));assert(matchesPending(s,16,n));
        // Even 4/4 stays blocked until the retry deadline and durable terminal save.
        assert(!strcmp(blockReason(true,false,true,true,matchesPending(s,16,n)),"CANCEL ACK PENDING"));
        assert(!matchesPending(s,15,n));assert(!matchesPending(s,16,n+1));
        s.activeId=17;assert(!matchesPending(s,16,n));
    }
    auto unconfirmed=F05Recovery::make(2,1,0,16,4,F05Recovery::kCancelUnconfirmed);
    assert(F05Recovery::valid(unconfirmed,2,17));assert(!matchesPending(unconfirmed,16,4));
    assert(!blockReason(true,false,true,false,false)); // durable UNCONFIRMED, pending cleared
    auto ack=F05Recovery::make(2,2,0,0,0,F05Recovery::kCancelNone);
    assert(F05Recovery::valid(ack,2,17));assert(!blockReason(true,false,true,false,false));
    assert(!strcmp(blockReason(true,true,true,false,false),"SOS ACTIVE"));
    assert(!strcmp(blockReason(true,false,false,false,false),"NVS UNSAFE"));
    std::puts("BTN5R2 host gesture + cancellation policy PASS");
}
