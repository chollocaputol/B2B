#pragma once
#include <stdint.h>
namespace StudyRecovery {
constexpr unsigned kMaxAttempts=3;
// A failed write is uncertain until the exact original range is checked.
// Negative start means no write was attempted by append().
enum class Tail { Retry, Verify, Reject };
inline Tail tail(long start,long end,unsigned length){
 if(end<0 || !length)return Tail::Reject;
 if(start<0 || end==start)return Tail::Retry;
 if(end>start && uint64_t(end-start)==uint64_t(length)+1U)return Tail::Verify;
 return Tail::Reject;
}
inline bool maySleep(bool released,bool netOff,bool uncertain,bool queuesEmpty){
 return released&&netOff&&!uncertain&&queuesEmpty;
}
}
