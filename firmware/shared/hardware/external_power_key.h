#pragma once
#include <stdint.h>
namespace ExternalKey {
enum class Action:uint8_t { None, Five, Sleep };
class Gesture {
 bool init_=false,raw_=false,stable_=false,armed_=false;
 uint32_t last_=0,changed_=0,down_=0,first_=0,lastStart_=0,release_=0;
 unsigned count_=0;
 static constexpr uint32_t kDebounce=40U,kMaxStartGap=500U,kWindow=2500U,kSleepHold=3000U;
 public:
 void reset(){*this=Gesture{};}
 Action sample(uint32_t now,bool pressed){
  if(!init_ || uint32_t(now-last_)>80U){reset();init_=true;raw_=pressed;changed_=now;last_=now;return Action::None;}
  last_=now;
  if(pressed!=raw_){raw_=pressed;changed_=now;}
  if(uint32_t(now-changed_)<kDebounce)return Action::None;
  if(!armed_){if(!raw_){armed_=true;stable_=false;}return Action::None;}
  if(raw_==stable_){if(!stable_ && count_ && uint32_t(now-lastStart_)>kMaxStartGap)count_=0;return Action::None;}
  stable_=raw_;
  if(stable_){
   down_=now;
   if(count_ && (uint32_t(now-lastStart_)>kMaxStartGap || uint32_t(now-release_)>500U))count_=0;
   return Action::None;
  }
  const uint32_t duration=now-down_;
  if(duration>=kSleepHold){const bool clean=count_==0;count_=0;return clean?Action::Sleep:Action::None;}
  if(duration<50U || duration>400U){count_=0;return Action::None;}
  if(count_ && (uint32_t(now-release_)<120U || uint32_t(now-first_)>kWindow)){count_=0;return Action::None;}
  if(!count_)first_=down_;
  lastStart_=down_;release_=now;
  if(++count_==5){count_=0;return Action::Five;}
  return Action::None;
 }
};
}
