#include "../firmware/shared/storage/sd_recovery_policy.h"
#include <cassert>
int main(){using namespace StudyRecovery;
 assert(kMaxAttempts==3);
 assert(tail(-1,0,10)==Tail::Retry);
 assert(tail(100,100,10)==Tail::Retry);
 assert(tail(100,111,10)==Tail::Verify);
 assert(tail(100,105,10)==Tail::Reject);
 assert(tail(100,112,10)==Tail::Reject);
 assert(tail(100,99,10)==Tail::Reject);
 assert(tail(-1,-1,10)==Tail::Reject);
 assert(tail(0,0,0)==Tail::Reject);
 for(unsigned n=0;n<16;++n)assert(maySleep(n&1,n&2,n&4,n&8)==(n==11));
}
