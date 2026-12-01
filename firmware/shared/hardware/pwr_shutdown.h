#pragma once
#include <stdint.h>
namespace Btn2 {
// Proposed release-based controlled shutdown. Native 6s hold remains forced off.
// A long IRQ, independently observed falling edge and rising edge are required.
struct Hold {
 bool down=false, longSeen=false; uint32_t at=0;
 void reset(){down=longSeen=false;at=0;}
 void tick(uint32_t now){if(down && uint32_t(now-at)>4000U)reset();}
 bool event(uint32_t now,uint8_t key,bool bad){
  tick(now);
  if(bad){reset();return false;}
  if(key==2){if(down){reset();return false;}down=true;at=now;return false;}
  if(!down){reset();return false;}
  if(key==4){if(longSeen){reset();return false;}longSeen=true;return false;}
  if(key==1 || key==5){const uint32_t duration=now-at;
   const bool ok=(longSeen || key==5) && duration>=1000U && duration<=4000U;
   reset();return ok;}
  reset();return false;
 }
};
enum class Decision:uint8_t {Wait, Block, PowerOff};
inline Decision decide(uint8_t workerState,bool emergency,bool pmuFault,uint32_t elapsed){
 if(emergency || pmuFault || elapsed>=30000U || workerState==0 || workerState>=3)return Decision::Block;
 return workerState==2?Decision::PowerOff:Decision::Wait;
}
}
