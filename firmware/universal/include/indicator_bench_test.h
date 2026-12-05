#pragma once
#include <stdint.h>

// Pure, volatile bench selection. Never modifies actual weather or SOS.
namespace IndicatorBench {
enum class Pattern : uint8_t { Off, Front, Squall, SOS };
class Session {
 public:
  static constexpr uint32_t kDurationMs = 6000U;
  void cancel() { selected_ = Pattern::Off; active_ = false; }
  Pattern cycle(uint32_t now, bool eligible) {
    if (!eligible) { cancel(); return selected_; }
    selected_ = static_cast<Pattern>((static_cast<uint8_t>(selected_) + 1U) % 4U);
    started_ = now;
    active_ = selected_ != Pattern::Off;
    return selected_;
  }
  Pattern tick(uint32_t now, bool eligible) {
    if (!eligible) { cancel(); return Pattern::Off; }
    if (active_ && uint32_t(now - started_) >= kDurationMs) active_ = false;
    return active_ ? selected_ : Pattern::Off;
  }
  bool active() const { return active_; }
  Pattern selected() const { return selected_; }
 private:
  Pattern selected_ = Pattern::Off;
  bool active_ = false;
  uint32_t started_ = 0;
};
inline const char* name(Pattern p) {
  switch (p) {
    case Pattern::Front: return "FRONT";
    case Pattern::Squall: return "SQUALL";
    case Pattern::SOS: return "SOS PATTERN";
    default: return "OFF";
  }
}
}
