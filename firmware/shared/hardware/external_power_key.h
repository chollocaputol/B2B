#pragma once
#include <stdint.h>
namespace ExternalKey {
enum class Action:uint8_t { None, Five, Sleep };
class Gesture {
 bool init_=false,raw_=false,stable_=false,armed_=false;
 uint32_t last_=0,changed_=0,down_=0,first_=0,release_=0;
 unsigned count_=0;
 public:
 void reset(){*this=Gesture{};}
 Action sample(uint32_t now,bool pressed){
  if(!init_ || uint32_t(now-last_)>80U){reset();init_=true;raw_=pressed;changed_=now;last_=now;return Action::None;}
  last_=now;
  if(pressed!=raw_){raw_=pressed;changed_=now;}
  if(uint32_t(now-changed_)<40U)return Action::None;
  if(!armed_){if(!raw_){armed_=true;stable_=false;}return Action::None;}
  if(raw_==stable_){if(!stable_ && count_ && uint32_t(now-release_)>1200U)count_=0;return Action::None;}
  stable_=raw_;
  if(stable_){down_=now;if(count_ && uint32_t(now-release_)>1200U)count_=0;return Action::None;}
  const uint32_t duration=now-down_;
  if(duration>=2000U && duration<=5000U){const bool clean=count_==0;count_=0;return clean?Action::Sleep:Action::None;}
  if(duration<50U || duration>600U){count_=0;return Action::None;}
  if(count_ && (uint32_t(now-release_)<120U || uint32_t(now-first_)>5000U)){count_=0;return Action::None;}
  if(!count_)first_=now;
  release_=now;
  if(++count_==5){count_=0;return Action::Five;}
  return Action::None;
 }
};
}
