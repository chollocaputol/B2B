#pragma once
#if THESIS_STUDY_SF_BUILD_ONLY == 1
#include "../../shared/communication/packet_protocol.h"
#include <stdint.h>
#include "../../shared/storage/research_log.h"
// Capture-only interfaces; all filesystem operations remain in the SD worker.
void thesisResearchRadio(uint32_t ms,bool tx,const VesselPacket& packet,int rc,
                         const char* rxResult,int rssi,double snr,bool positionValid,uint32_t duration);
void thesisResearchTelemetry(uint32_t ms,const char* utc,bool tx,const VesselPacket& packet,int rc,
                             const char* rxResult,int rssi,double snr,bool positionValid,uint32_t duration);
void thesisResearchWeather(uint32_t ms,const char* utc,const ResearchLog::Weather& sample);
bool thesisResearchExportRequest(const char* line);
bool thesisStudySfConfigured();
bool thesisStudySfStart(uint32_t node);
void thesisStudySfSetContinuous(bool continuous);
bool thesisStudySfIsContinuous();
bool thesisStudySfStorageReady();
// Main-loop-only irreversible request. 0 running, 1 requested, 2 ready, 3 failed.
// No power-off authorization implied by this interface alone.
bool thesisStudySfRequestShutdown();
const char* thesisStudySfShutdownBlockReason();
uint8_t thesisStudySfShutdownState();
#if THESIS_STUDY_SF_CLOUD == 1
void thesisStudySfSetShoreAllowed(bool allowed);
uint8_t thesisStudySfNetworkState(); // 0 off, 1 connecting, 2 connected, 3 stop pending
#endif
bool thesisStudySfWeather(uint32_t ms,const char* utc,double t,double rh,double p,double trend,unsigned state,const char* micro=nullptr,const char* pattern=nullptr,bool valid=false,const char* macro="null");
bool thesisStudySfGps(uint32_t ms,const char* utc,bool fix,double lat,double lon,int battery=-1);
bool thesisStudySfControl(uint32_t ms,const char* utc,const VesselPacket&,uint8_t source);
#endif
