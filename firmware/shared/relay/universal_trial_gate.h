#pragma once
#include <stdint.h>
// MH1 role eligibility for ISOLATED research trials only. No radio operation,
// source authentication, end-to-end receipt or operational permission here.
#ifndef THESIS_MH1_TRIAL_RELAY_TX
#define THESIS_MH1_TRIAL_RELAY_TX 0
#endif
#ifndef THESIS_MH1_ISOLATED_TRIAL
#define THESIS_MH1_ISOLATED_TRIAL 0
#endif
#if (THESIS_MH1_TRIAL_RELAY_TX != 0 && THESIS_MH1_TRIAL_RELAY_TX != 1) || (THESIS_MH1_ISOLATED_TRIAL != 0 && THESIS_MH1_ISOLATED_TRIAL != 1)
#error "Invalid MH1 trial flag"
#endif
#if THESIS_MH1_TRIAL_RELAY_TX == 1 && (THESIS_MH1_ISOLATED_TRIAL != 1 || THESIS_STUDY_SF_UNIVERSAL_OFFLINE != 1 || THESIS_STUDY_SF_CLOUD == 1 || THESIS_LAB_RELAY_TX == 1)
#error "MH1 relay TX requires an isolated offline trial, never legacy or cloud relay"
#endif
namespace MH1Trial {
inline bool validNode(uint32_t id){return id>=1U && id<=9999U;}
inline bool permits(bool identityReady,uint32_t self,uint32_t origin,uint32_t event,
                    uint8_t outgoingHops,uint8_t maxHops,bool eligibleType,bool validPayload){
 return identityReady && validNode(self) && validNode(origin) && self!=origin && event!=0U &&
        outgoingHops>0U && outgoingHops<=maxHops && eligibleType && validPayload;
}
}
