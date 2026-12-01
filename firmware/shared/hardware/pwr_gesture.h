#pragma once
#include <stdint.h>
namespace Btn1 {
// Observed AXP2101 key status: falling edge alone, then rising + short.
// Ambiguous, long, lost, stale or unpaired events never count.
struct Gesture {
  bool down=false; uint32_t downAt=0,first=0,last=0; uint8_t count=0;
  void reset(){down=false;downAt=first=last=0;count=0;}
  void tick(uint32_t now){
    if((down && uint32_t(now-downAt)>700U) ||
       (count && (uint32_t(now-last)>1200U || uint32_t(now-first)>5000U)))reset();
  }
  bool event(uint32_t now,uint8_t key,bool gapBad){
    tick(now);
    if(gapBad){reset();return false;}
    if(key==0x02){if(down)reset();down=true;downAt=now;return false;}
    if(key!=0x09 || !down){reset();return false;}
    const uint32_t held=now-downAt;down=false;
    if(held<40U || held>700U || (count && uint32_t(now-last)<120U)){reset();return false;}
    if(!count)first=now;
    last=now;
    if(++count==5){reset();return true;}
    return false;
  }
};
}
