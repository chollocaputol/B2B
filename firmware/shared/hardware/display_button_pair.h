#pragma once
#include <stdint.h>
namespace DisplayButton {
// A single menu action on release. Require a stable idle period at boot.
// Overlapping buttons are discarded instead of combining two holds.
class Pair {
 uint8_t raw_=0, stable_=0, owner_=0;
 uint32_t changed_=0, started_=0;
 bool blocked_=true, initialized_=false;
 public:
 bool poll(uint32_t now,bool onboard,bool external,uint32_t debounce,uint32_t& duration){
  const uint8_t raw=uint8_t((onboard?1:0)|(external?2:0));
  if(!initialized_ || raw!=raw_){initialized_=true;raw_=raw;changed_=now;}
  if(raw==3 || (owner_ && raw && raw!=owner_)){blocked_=true;owner_=0;}
  if(uint32_t(now-changed_)<debounce)return false;
  if(blocked_){if(!raw){blocked_=false;stable_=0;}return false;}
  if(raw==stable_)return false;
  stable_=raw;
  if(raw){owner_=raw;started_=now;return false;}
  if(!owner_)return false;
  owner_=0;duration=uint32_t(now-started_);return true;
 }
};
}
