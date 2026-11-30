#pragma once
#include <stdint.h>
#include <math.h>
// WXALG1: selected 100-minute adaptation, not validated maritime forecast skill.
namespace Zambretti100 {
constexpr float kThresholdHpa=0.8889f; // 1.6 * 100/180, rounded to four decimals
 enum class Branch : uint8_t { Falling, Steady, Rising };
 enum class Status : uint8_t { Valid, Nonfinite, OutOfDomain, Unmapped };
 struct Result { Branch branch; Status status; float raw; uint8_t index; };
 inline Result evaluate(float p,float dp) {
   Result r{Branch::Steady,Status::Nonfinite,NAN,0};
   if(!isfinite(p)||!isfinite(dp))return r;
   r.branch=dp<=-kThresholdHpa?Branch::Falling:dp>=kThresholdHpa?Branch::Rising:Branch::Steady;
   const bool falling=r.branch==Branch::Falling, rising=r.branch==Branch::Rising;
   r.raw=falling?127.0f-0.12f*p:rising?185.0f-0.16f*p:144.0f-0.13f*p;
   const float lo=falling?985.0f:rising?947.0f:960.0f, hi=falling?1050.0f:rising?1030.0f:1033.0f;
   if(p<lo||p>hi){r.status=Status::OutOfDomain;return r;}
   const int z=int(roundf(r.raw));
   if(z<(falling?1:rising?20:10)||z>(falling?9:rising?32:19)){r.status=Status::Unmapped;return r;}
   r.status=Status::Valid;r.index=uint8_t(z);return r;
 }
 inline const char* statusText(Status s){switch(s){case Status::Valid:return "VALID";case Status::OutOfDomain:return "OUT_OF_DOMAIN";case Status::Unmapped:return "UNMAPPED";default:return "NONFINITE";}}
 inline const char* branchText(Branch b){return b==Branch::Falling?"FALLING":b==Branch::Rising?"RISING":"STEADY";}
 inline const char* description(uint8_t z){
  static const char* const text[]={
    "UNMAPPED",
    "SETTLED FINE",
    "FINE WEATHER",
    "FINE, BECOMING LESS SETTLED",
    "FAIRLY FINE, SHOWERY LATER",
    "SHOWERY, BECOMING MORE UNSETTLED",
    "UNSETTLED, RAIN LATER",
    "RAIN AT TIMES, WORSE LATER",
    "RAIN AT TIMES, BECOMING VERY UNSETTLED",
    "VERY UNSETTLED, RAIN",
    "SETTLED FINE",
    "FINE WEATHER",
    "FINE, POSSIBLY SHOWERS",
    "FAIRLY FINE, SHOWERS LIKELY",
    "SHOWERY, BRIGHT INTERVALS",
    "CHANGEABLE, SOME RAIN",
    "UNSETTLED, RAIN AT TIMES",
    "RAIN AT FREQUENT INTERVALS",
    "VERY UNSETTLED, RAIN",
    "STORMY, MUCH RAIN",
    "SETTLED FINE",
    "FINE WEATHER",
    "BECOMING FINE",
    "FAIRLY FINE, IMPROVING",
    "FAIRLY FINE, POSSIBLY SHOWERS EARLY",
    "SHOWERY EARLY, IMPROVING",
    "CHANGEABLE, MENDING",
    "RATHER UNSETTLED, CLEARING LATER",
    "UNSETTLED, PROBABLY IMPROVING",
    "UNSETTLED, SHORT FINE INTERVALS",
    "VERY UNSETTLED, FINER AT TIMES",
    "STORMY, POSSIBLY IMPROVING",
    "STORMY, MUCH RAIN"
  };
  static_assert(sizeof(text)/sizeof(text[0])==33,"Z lookup length");
  return text[z<=32?z:0];
 }
}
