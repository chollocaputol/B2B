#pragma once
#include <stdint.h>
namespace Btn2 {
// The single SD owner evaluates this only between completed file operations.
enum class State : uint8_t { Running, Requested, Ready, Failed };
enum class Action : uint8_t { Drain, Quiesce, Fail };
inline Action next(bool storageOK, bool researchOK, bool queuesEmpty) {
  if(!storageOK)return Action::Fail;
  if(!queuesEmpty)return Action::Drain;
  return researchOK ? Action::Quiesce : Action::Fail;
}
inline bool admission(State s){return s==State::Running;}
}
