#include "indicator_bench_test.h"
#include <cassert>
#include <cstdio>
using namespace IndicatorBench;
int main() {
  Session s;
  assert(!s.active() && s.tick(0,true)==Pattern::Off);
  assert(s.cycle(10,false)==Pattern::Off);
  assert(s.cycle(10,true)==Pattern::Front);
  assert(s.tick(6009,true)==Pattern::Front);
  assert(s.tick(6010,true)==Pattern::Off && !s.active());
  assert(s.cycle(6011,true)==Pattern::Squall);
  assert(s.cycle(6012,true)==Pattern::SOS);
  assert(s.cycle(6013,true)==Pattern::Off && !s.active());
  assert(s.cycle(8000,true)==Pattern::Front);
  assert(s.tick(8001,false)==Pattern::Off && !s.active());
  assert(s.tick(8002,true)==Pattern::Off);
  assert(s.cycle(9000,true)==Pattern::Front);
  s.cancel(); assert(!s.active() && s.selected()==Pattern::Off);
  assert(s.cycle(UINT32_MAX-100,true)==Pattern::Front);
  assert(s.tick(5898,true)==Pattern::Front);
  assert(s.tick(5899,true)==Pattern::Off);
  puts("INDICATOR BENCH SESSION PASS: cycle, timeout, eligibility, cancel, wrap");
}
