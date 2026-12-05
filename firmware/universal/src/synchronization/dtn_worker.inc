// Included in sd_storage_backend.cpp to reuse its existing private SPI3 mount.
// CLOUD4 candidate preserves offline defaults and the existing private bench profile.
#include "dtn_worker.h"
#include "../../../shared/storage/research_export.h"
#include "../../../shared/storage/shutdown_barrier.h"
#include "../../../shared/storage/dtn_journal.h"
#include <WiFi.h>
#include <esp_http_client.h>
#include <esp_random.h>
#include <freertos/queue.h>
#include <time.h>
#include <atomic>
#if THESIS_STUDY_SF_CLOUD == 1
#include <esp_crt_bundle.h>
#include "cloud_auth.h"
#include "shore_sync.h"
#if THESIS_STUDY_SF_UNIVERSAL_OFFLINE != 1
#error "Cloud sync requires the accepted universal study profile"
#endif
#endif
namespace {
struct StudyConfig {bool authorized;const char* ssid;const char* password;const char* url;const char* bearer;const char* apikey;const char* ca;const char* ntp;};
// No runtime override, serial command, secrets or production URL. Separate approval required.
#if THESIS_STUDY_SF_CLOUD == 1
// One source/profile for all enrolled vessels. Each private build holds only its own credentials.
struct StudyCloudConfig {uint32_t node;const char* ssid;const char* wifiPassword;const char* email;const char* devicePassword;const char* apikey;};
#if __has_include("study_sf_cloud_config.generated.h")
#include "study_sf_cloud_config.generated.h"
#else
const StudyCloudConfig cloudConfig{0,nullptr,nullptr,nullptr,nullptr,nullptr};
#endif
const StudyConfig studyConfig{true,cloudConfig.ssid,cloudConfig.wifiPassword,"https://twqumqiplqqfhixjvxeo.supabase.co/functions/v1/ingest-study-sf",nullptr,cloudConfig.apikey,nullptr,"pool.ntp.org"};
#else
#if THESIS_STUDY_SF_SYNC_V003 == 1
#include "study_sf_local_config.generated.h"
#else
const StudyConfig studyConfig{false,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr};
#endif
#endif
bool usable(const StudyConfig& c){
#if THESIS_STUDY_SF_CLOUD == 1
 return c.authorized&&cloudConfig.node>=1&&cloudConfig.node<=9999&&c.ssid&&*c.ssid&&c.password&&cloudConfig.email&&*cloudConfig.email&&cloudConfig.devicePassword&&*cloudConfig.devicePassword&&c.apikey&&!strncmp(c.apikey,"sb_publishable_",15);
#else
 return c.authorized&&c.ssid&&*c.ssid&&c.password&&c.url&&!strncmp(c.url,"https://",8)&&c.bearer&&*c.bearer&&c.apikey&&*c.apikey&&c.ca&&*c.ca&&c.ntp&&*c.ntp;
#endif
}
// This opt-in bench profile permits storage only; the original config stays empty.
bool storageUsable(const StudyConfig& c){
#if THESIS_STUDY_SF_OFFLINE_V003 == 1
 return true;
#elif THESIS_STUDY_SF_UNIVERSAL_OFFLINE == 1
 return true;
#else
 return usable(c);
#endif
}
StudySF::Encoder studyEncoder;
// Volatile manual recording mode; no persistence or new storage owner.
std::atomic<bool> studyContinuous{false};
std::atomic<bool> studyStorageReady{false};
// BTN2: one-way quiesce request, issued ONLY by the application loop.
// The worker is the sole authority to mark Ready after unmount.
std::atomic<Btn2::State> studyShutdown{Btn2::State::Running};
std::atomic<bool> studyWorkerDead{false};
// Set only by the sole worker after a clean pre-mount timeout and bus release.
std::atomic<bool> studyStartupUnavailableClean{false};
#if THESIS_STUDY_SF_UNIVERSAL_OFFLINE == 1
std::atomic<bool> studyRecovering{false},studyUncertainWrite{false};
// A failed dequeued record is retained in RAM; never silently discard it.
StudySF::Record studyUncertainRecord{};
#endif
bool shutdownRequested(){return studyShutdown.load()==Btn2::State::Requested;}
bool captureOpen(){return Btn2::admission(studyShutdown.load());}
#if THESIS_STUDY_SF_CLOUD == 1
std::atomic<uint32_t> shorePermitStamp{0};
std::atomic<uint8_t> studyNetState{0};
bool shorePermitFresh(){const uint32_t stamp=shorePermitStamp.load();return StudyShore::permitFresh(stamp,millis());}
#endif
QueueHandle_t studyQueue=nullptr;
// Separate bounded research queue. Never consumes a DTN slot or owns another mount.
QueueHandle_t researchQueue=nullptr;
QueueHandle_t exportQueue=nullptr;
std::atomic<uint32_t> researchAttempted[2]{{0},{0}}, researchLost[2]{{0},{0}}, researchWritten[2]{{0},{0}};
std::atomic<bool> researchFault[2]{{false},{false}};
uint32_t studyNode=0;char studyBoot[37]{};
void researchSubmit(ResearchLog::Row& row,uint32_t ms,const char* utc,bool encoded){
 if(!captureOpen()||!studyContinuous.load())return;
 const unsigned i=unsigned(row.stream);
 row.ms=ms;row.number=researchAttempted[i].fetch_add(1)+1;row.lost=researchLost[i].load();
 if(StudySF::utcValid(utc))memcpy(row.utc,utc,21);
 if(!encoded||!researchQueue||!studyStorageReady.load()||researchFault[i].load()||xQueueSend(researchQueue,&row,0)!=pdTRUE){
  const uint32_t lost=researchLost[i].fetch_add(1)+1;
  if(lost==1||lost%100==0)Serial.printf("[RESEARCH] LOSS stream=%u count=%lu\n",i,(unsigned long)lost);
 }
}
bool exportAllowed(){
 if(!captureOpen()||studyContinuous.load()||!studyStorageReady.load()||!studyQueue||uxQueueMessagesWaiting(studyQueue)||!researchQueue||uxQueueMessagesWaiting(researchQueue))return false;
#if THESIS_STUDY_SF_CLOUD == 1
 if(shorePermitFresh()||studyNetState.load()!=0)return false;
#endif
 return true;
}
void exportPoll(const char* root){
 ResearchExport::Request request;
 if(!exportQueue||xQueueReceive(exportQueue,&request,0)!=pdTRUE)return;
 if(!exportAllowed()){Serial.println("[REX] BUSY RECORDING_OR_SHORE");return;}
 char reply[512];if(!ResearchExport::reply(root,studyNode,request,reply,sizeof(reply)))Serial.println("[REX] ERROR READ_FAILED");
 else Serial.printf("%s\n",reply);
}
void researchPoll(const char* root){
 static ResearchLog::Writer writers[2];static bool started[2]{};static uint32_t last=0;
 static uint32_t recordingNumber=0;static bool allocationAttempted=false;
 ResearchLog::Row row;
 // One bounded write per pass, after the existing DTN capture has been serviced.
 if(researchQueue && xQueueReceive(researchQueue,&row,0)==pdTRUE){
  const unsigned i=unsigned(row.stream);bool ok=!researchFault[i].load();
  if(ok&&!allocationAttempted){allocationAttempted=true;if(!ResearchLog::nextRecordingNumber(root,studyNode,recordingNumber)){recordingNumber=0;Serial.println("[RESEARCH] NUMBER_ALLOCATION_FAILED; review retained files");}else Serial.printf("[RESEARCH] RECORDING_NUMBER=%02lu\n",(unsigned long)recordingNumber); }
  if(ok&&!started[i]){started[i]=recordingNumber!=0&&writers[i].begin(root,studyNode,studyBoot,row.stream,recordingNumber);ok=started[i];}
  if(ok)ok=writers[i].append(studyNode,studyBoot,row);
  if(ok)researchWritten[i].fetch_add(1);
  else {researchLost[i].fetch_add(1);if(!researchFault[i].exchange(true))Serial.printf("[RESEARCH] WRITE_FAILED stream=%u; review retained CSV\n",i);}
 }
 const uint32_t now=millis();
 if(uint32_t(now-last)>=30000U){last=now;
  for(unsigned i=0;i<2;++i)Serial.printf("[RESEARCH] stream=%u attempted=%lu written=%lu lost=%lu fault=%u pending_total=%u\n",i,
    (unsigned long)researchAttempted[i].load(),(unsigned long)researchWritten[i].load(),(unsigned long)researchLost[i].load(),
    unsigned(researchFault[i].load()),researchQueue?unsigned(uxQueueMessagesWaiting(researchQueue)):0U);
 }
}
void newUuid(char (&out)[37]){uint8_t bytes[16];esp_fill_random(bytes,sizeof(bytes));StudySF::uuidFromBytes(bytes,out);}
struct ResponseBuffer {char body[StudySF::MaxReply]{};size_t len=0;bool overflow=false;};
esp_err_t receiveResponse(esp_http_client_event_t* e){if(e->event_id==HTTP_EVENT_ON_DATA){auto* b=static_cast<ResponseBuffer*>(e->user_data);if(e->data_len<0||size_t(e->data_len)>=sizeof(b->body)-b->len||memchr(e->data,0,size_t(e->data_len))){b->overflow=true;return ESP_FAIL;}memcpy(b->body+b->len,e->data,size_t(e->data_len));b->len+=size_t(e->data_len);b->body[b->len]=0;}return ESP_OK;}
int upload(const StudyConfig& c,const StudySF::Batch& batch,ResponseBuffer& reply,const char* bearer=nullptr){if(!usable(c)||WiFi.status()!=WL_CONNECTED||time(nullptr)<1700000000)return 0;esp_http_client_config_t cfg{};cfg.url=c.url;cfg.cert_pem=c.ca;
#if THESIS_STUDY_SF_CLOUD == 1
 cfg.crt_bundle_attach=esp_crt_bundle_attach;
#endif
 cfg.timeout_ms=5000;cfg.buffer_size_tx=4096;cfg.disable_auto_redirect=true;cfg.event_handler=receiveResponse;cfg.user_data=&reply;cfg.transport_type=HTTP_TRANSPORT_OVER_SSL;auto client=esp_http_client_init(&cfg);if(!client)return 0;char auth[2048];int n=snprintf(auth,sizeof(auth),"Bearer %s",bearer?bearer:c.bearer);int status=0;if(n>0&&size_t(n)<sizeof(auth)&&esp_http_client_set_method(client,HTTP_METHOD_POST)==ESP_OK&&esp_http_client_set_header(client,"Authorization",auth)==ESP_OK&&esp_http_client_set_header(client,"apikey",c.apikey)==ESP_OK&&esp_http_client_set_header(client,"Content-Type","application/json")==ESP_OK&&esp_http_client_set_post_field(client,batch.body,int(strlen(batch.body)))==ESP_OK&&esp_http_client_perform(client)==ESP_OK&&!reply.overflow)status=esp_http_client_get_status_code(client);esp_http_client_cleanup(client);return status;}
#if THESIS_STUDY_SF_CLOUD == 1
// Supabase password grant; actual user role/node must match the enrolled device.
// No token, password, refresh token or response body is printed or written to SD.
struct CloudAuthReply {char body[8192]{};size_t len=0;bool overflow=false;};
esp_err_t receiveAuth(esp_http_client_event_t* e){
 if(e->event_id==HTTP_EVENT_ON_DATA){auto* b=static_cast<CloudAuthReply*>(e->user_data);
  if(e->data_len<0||size_t(e->data_len)>=sizeof(b->body)-b->len||memchr(e->data,0,size_t(e->data_len))){b->overflow=true;return ESP_FAIL;}
  memcpy(b->body+b->len,e->data,size_t(e->data_len));b->len+=size_t(e->data_len);b->body[b->len]=0;
 }return ESP_OK;
}
bool cloudLogin(const StudyConfig& c, StudyCloudAuth::Session& session){
 session.clear();
 if(!usable(c)||studyNode!=cloudConfig.node||WiFi.status()!=WL_CONNECTED||time(nullptr)<1700000000)return false;
 cJSON* json=cJSON_CreateObject();if(!json)return false;
 if(!cJSON_AddStringToObject(json,"email",cloudConfig.email)||!cJSON_AddStringToObject(json,"password",cloudConfig.devicePassword)){cJSON_Delete(json);return false;}
 char* body=cJSON_PrintUnformatted(json);cJSON_Delete(json);if(!body)return false;
 static CloudAuthReply reply;memset(&reply,0,sizeof(reply));
 esp_http_client_config_t cfg{};cfg.url="https://twqumqiplqqfhixjvxeo.supabase.co/auth/v1/token?grant_type=password";
 cfg.crt_bundle_attach=esp_crt_bundle_attach;cfg.timeout_ms=5000;cfg.disable_auto_redirect=true;
 cfg.event_handler=receiveAuth;cfg.user_data=&reply;cfg.transport_type=HTTP_TRANSPORT_OVER_SSL;
 auto client=esp_http_client_init(&cfg);int status=0;
 if(client){if(esp_http_client_set_method(client,HTTP_METHOD_POST)==ESP_OK&&esp_http_client_set_header(client,"apikey",c.apikey)==ESP_OK&&esp_http_client_set_header(client,"Content-Type","application/json")==ESP_OK&&esp_http_client_set_post_field(client,body,int(strlen(body)))==ESP_OK&&esp_http_client_perform(client)==ESP_OK&&!reply.overflow)status=esp_http_client_get_status_code(client);esp_http_client_cleanup(client);}
 memset(body,0,strlen(body));cJSON_free(body);
 bool ok=false;
 if(status==200){StudySF::Json response(reply.body);const auto* root=response.p;
  const auto* user=StudySF::field(root,"user");const auto* meta=StudySF::field(user,"app_metadata");
  const auto* ttl=StudySF::field(root,"expires_in");const auto* token=StudySF::field(root,"access_token");
  const double seconds=cJSON_IsNumber(ttl)?cJSON_GetNumberValue(ttl):0;
  const auto* tokenType=StudySF::field(root,"token_type");
  if(cJSON_IsObject(root)&&cJSON_IsObject(user)&&StudySF::strEq(StudySF::field(user,"email"),cloudConfig.email)&&
     cJSON_IsObject(meta)&&cJSON_IsTrue(StudySF::field(meta,"thesis_study_device"))&&!cJSON_IsTrue(StudySF::field(meta,"thesis_study_reviewer"))&&
     StudySF::numEq(StudySF::field(meta,"thesis_node_id"),studyNode)&&cJSON_IsString(token)&&StudySF::strEq(tokenType,"bearer")&&
     seconds>=60&&seconds<=86400&&seconds==double(uint32_t(seconds)))
   ok=session.accept(cJSON_GetStringValue(token),uint32_t(seconds),millis());
 }
 memset(&reply,0,sizeof(reply));
 Serial.printf("[STUDY-SF] CLOUD_AUTH status=%d ready=%u; credentials not logged\n",status,unsigned(ok));
 return ok;
}
#endif
#if THESIS_STUDY_SF_UNIVERSAL_OFFLINE == 1
// All filesystem and Wi-Fi cleanup stays in the single worker task.
static bool recoveryQueuesEmpty(){return studyQueue&&uxQueueMessagesWaiting(studyQueue)==0&&(!researchQueue||uxQueueMessagesWaiting(researchQueue)==0)&&(!exportQueue||uxQueueMessagesWaiting(exportQueue)==0);}
static bool recoveryNetworkOff(){
#if THESIS_STUDY_SF_CLOUD == 1
 shorePermitStamp.store(0);WiFi.persistent(false);WiFi.mode(WIFI_OFF);
 const bool ok=WiFi.getMode()==WIFI_OFF;studyNetState.store(ok?0:3);return ok;
#else
 return true;
#endif
}
static void parkStorage(EspMount& mount,bool released,const char* reason){
 studyStorageReady.store(false);
 const bool netOff=recoveryNetworkOff();
 const bool clean=released&&mount.released()&&netOff;
 studyStartupUnavailableClean.store(clean);
 studyRecovering.store(false);
 studyWorkerDead.store(true);
 const bool safe=StudyRecovery::maySleep(clean,netOff,studyUncertainWrite.load(),recoveryQueuesEmpty());
 Serial.printf("[BTN5R4] STORAGE_STOP %s released=%u wifiOff=%u uncertain=%u queuesEmpty=%u\n",reason,unsigned(clean),unsigned(netOff),unsigned(studyUncertainWrite.load()),unsigned(recoveryQueuesEmpty()));
 if(shutdownRequested())studyShutdown.store(safe?Btn2::State::Ready:Btn2::State::Failed);
 vTaskDelete(nullptr);
}
static bool retryMount(EspMount& mount,unsigned attempt,bool sameCard){
 Serial.printf("[BTN5R4] REMOUNT %u/%u\n",attempt,StudyRecovery::kMaxAttempts);
 if(!mount.resetReleased())return false;
 vTaskDelay(pdMS_TO_TICKS(500));
 if(!mount.mount()){(void)mount.releaseTimedOutMount();return false;}
 if(sameCard&&!mount.sameCard()){
  Serial.println("[BTN5R4] CARD IDENTITY CHANGED; STOP");(void)mount.unmount();return false;
 }
 return true;
}
#endif
void studyWorker(void* opaque){
 const auto* config=static_cast<const StudyConfig*>(opaque);
 if(!config||!storageUsable(*config)){vTaskDelete(nullptr);return;}
 // One worker is the sole study-file owner, never shares File handles with the loop.
 const auto& c=*config;
 static EspMount mount;static StudySF::Journal journal;
 // Only hosted cloud profile consumes acknowledged journals; offline and
 // historical bench profiles retain the existing non-destructive behavior.
#if THESIS_STUDY_SF_CLOUD == 1
 const bool reclaimAcknowledged=usable(c)&&studyNode==cloudConfig.node;
#else
 const bool reclaimAcknowledged=false;
#endif
#if THESIS_STUDY_SF_UNIVERSAL_OFFLINE == 1
 bool mounted=mount.mount();
 if(!mounted){
  studyRecovering.store(true);
  (void)mount.releaseTimedOutMount();
  for(unsigned a=1;a<=StudyRecovery::kMaxAttempts&&mount.released()&&!mounted;++a)mounted=retryMount(mount,a,false);
  if(!mounted){parkStorage(mount,mount.released(),"mount failed");return;}
  studyRecovering.store(false);
 }
 if(!mount.rememberCard()){parkStorage(mount,mount.unmount(),"identity unavailable");return;}
#else
 if(!mount.mount()){
   bool released=false;
#if THESIS_STUDY_SF_UNIVERSAL_OFFLINE == 1 && THESIS_STUDY_SF_CLOUD != 1
   released=mount.releaseTimedOutMount();
#endif
   studyWorkerDead.store(true);
   Serial.printf("[STUDY-SF] STORAGE_START_FAILED; cleanUnavailable=%u; no durability claim\n",unsigned(released));
   // Publish only after cleanup; no further storage calls on this path.
   studyStartupUnavailableClean.store(released);
   vTaskDelete(nullptr);return;
 }
#endif
 if(!journal.begin(mount.root(),studyNode,studyBoot,reclaimAcknowledged)){
#if THESIS_STUDY_SF_UNIVERSAL_OFFLINE == 1
   // An exclusive journal create may have partially succeeded. Do not reopen
   // or replace that file automatically. Release only via the sole owner.
   parkStorage(mount,mount.unmount(),"journal init failed");return;
#else
   studyWorkerDead.store(true);
   Serial.println("[STUDY-SF] STORAGE_START_FAILED journal; no durability claim");
   vTaskDelete(nullptr);return;
#endif
 }
 studyStorageReady.store(true);
#if THESIS_STUDY_SF_OFFLINE_V003 == 1 || (THESIS_STUDY_SF_UNIVERSAL_OFFLINE == 1 && THESIS_STUDY_SF_CLOUD != 1)
 Serial.printf("[STUDY-SF] OFFLINE_READY node=%lu path=/sd/study_sf/v%04lu/%s.jsonl; WIFI=DISABLED\n",(unsigned long)studyNode,(unsigned long)studyNode,studyBoot);
 // Read at most one existing batch on boot, without acknowledging or uploading it.
 // This is evidence of a readable retained prefix, not a full-card audit.
 char auditId[37];newUuid(auditId);const auto prior=journal.prepare(auditId);
 if(prior==StudySF::Journal::Next::Ready){
   Serial.printf("[STUDY-SF] RETAINED_PREFIX count=%u\n",unsigned(journal.batch().count));
   for(size_t i=0;i<journal.batch().count;++i)Serial.printf("[STUDY-SF] RETAINED_ID %s\n",journal.batch().ids[i]);
 }else Serial.printf("[STUDY-SF] RETAINED_PREFIX result=%u (0=Ready,1=Idle,2=Advanced,3=Torn,4=Fault)\n",unsigned(prior));
#else
 bool netStarted=false,clockStarted=false,syncStopped=false,online=false,clockReported=false;uint32_t lastConnect=0,lastUpload=0;
#if THESIS_STUDY_SF_CLOUD == 1
 const bool syncEnabled=usable(c)&&studyNode==cloudConfig.node;
 StudyCloudAuth::Session session;StudyCloudAuth::Retry authRetry;
 bool shoreWasAllowed=false;
 if(!syncEnabled){syncStopped=true;Serial.println("[STUDY-SF] CLOUD_CONFIG_UNAVAILABLE_OR_WRONG_NODE; WIFI=DISABLED; STORAGE ACTIVE");}
 else Serial.printf("[STUDY-SF] CLOUD_SYNC_READY node=%lu\n",(unsigned long)studyNode);
#else
 Serial.printf("[STUDY-SF] SYNC_READY node=%lu path=/sd/study_sf/v%04lu/%s.jsonl\n",(unsigned long)studyNode,(unsigned long)studyNode,studyBoot);
#endif
#endif
 for(;;){StudySF::Record record{};
  if(xQueueReceive(studyQueue,&record,0)==pdTRUE){if(!journal.append(record)){
#if THESIS_STUDY_SF_UNIVERSAL_OFFLINE == 1
    studyStorageReady.store(false);studyRecovering.store(true);
    studyUncertainRecord=record;studyUncertainWrite.store(true);
    Serial.println("[BTN5R4] APPEND FAILED; retained record; starting bounded recovery");
    // Never remount until the old VFS and SPI owner are demonstrably gone.
    bool released=mount.unmount(),recovered=false;
    for(unsigned a=1;a<=StudyRecovery::kMaxAttempts&&released;++a){
      if(!retryMount(mount,a,true)){released=mount.released();continue;}
      if(journal.recoverAppend(studyUncertainRecord)){recovered=true;break;}
      released=mount.unmount();
    }
    if(!recovered){parkStorage(mount,released,"uncertain append");return;}
    studyUncertainWrite.store(false);studyUncertainRecord=StudySF::Record{};
    studyStorageReady.store(true);studyRecovering.store(false);
    Serial.println("[BTN5R4] RECOVERED; original record checked; recording resumed");
#else
    studyStorageReady.store(false);studyWorkerDead.store(true);if(shutdownRequested())studyShutdown.store(Btn2::State::Failed);Serial.println("[STUDY-SF] STORAGE_WRITE_FAILED; STOP; review retained files");vTaskDelete(nullptr);return;
#endif
  }Serial.println("[STUDY-SF] APPEND_CHECKED");
#if THESIS_STUDY_SF_OFFLINE_V003 == 1 || THESIS_STUDY_SF_SYNC_V003 == 1 || THESIS_STUDY_SF_UNIVERSAL_OFFLINE == 1
  // Exact appended/read-back-checked record, for local serial evidence only.
  Serial.printf("[STUDY-SF] STORED %s\n",record.line);
#endif
  }
  // Same worker and native mount, with no research upload or reclamation path.
  researchPoll(mount.root());
  if(shutdownRequested()){
    // No new admission from the loop after the request. We are between
    // completed append operations; prior in-flight export/HTTP has returned.
    ResearchExport::Request discarded;
    if(exportQueue&&xQueueReceive(exportQueue,&discarded,0)==pdTRUE)
      Serial.println("[REX] BUSY SHUTDOWN_REQUESTED");
    // Missing optional queues cannot contain records. Still drain every
    // allocated queue and retain journal/research/Wi-Fi/unmount checks.
    const bool empty=uxQueueMessagesWaiting(studyQueue)==0 &&
       (!researchQueue || uxQueueMessagesWaiting(researchQueue)==0) &&
       (!exportQueue || uxQueueMessagesWaiting(exportQueue)==0);
    const auto action=Btn2::next(studyStorageReady.load()&&!journal.storageFault(),
       !researchFault[0].load()&&!researchFault[1].load(),empty);
    if(action==Btn2::Action::Drain){vTaskDelay(pdMS_TO_TICKS(20));continue;}
    // Never initiate another sync/export after noticing the request.
    // Existing append paths already fflush/fsync/readback/close every record.
    studyStorageReady.store(false);
    bool netOff=true;
#if THESIS_STUDY_SF_CLOUD == 1
    shorePermitStamp.store(0);WiFi.persistent(false);WiFi.mode(WIFI_OFF);
    netOff=WiFi.getMode()==WIFI_OFF;studyNetState.store(netOff?0:3);
#endif
    const bool unmounted=mount.unmount();
    const bool ready=action==Btn2::Action::Quiesce && netOff && unmounted;
    Serial.printf("[BTN2] QUIESCE ready=%u unmount=%u wifiOff=%u researchLostT=%lu researchLostW=%lu; reboot required\n",
       unsigned(ready),unsigned(unmounted),unsigned(netOff),(unsigned long)researchLost[0].load(),(unsigned long)researchLost[1].load());
    studyShutdown.store(ready?Btn2::State::Ready:Btn2::State::Failed);
    vTaskDelete(nullptr);return;
  }
  exportPoll(mount.root());
#if THESIS_STUDY_SF_OFFLINE_V003 != 1 && (THESIS_STUDY_SF_UNIVERSAL_OFFLINE != 1 || THESIS_STUDY_SF_CLOUD == 1)
  const uint32_t now=millis();
#if THESIS_STUDY_SF_CLOUD == 1
  const bool shoreAllowed=!syncStopped && shorePermitFresh();
  if(!shoreAllowed){
    // Storage is serviced above even when no network operation is admitted.
    if(shoreWasAllowed || netStarted || WiFi.getMode()!=WIFI_OFF){
      WiFi.persistent(false);WiFi.mode(WIFI_OFF);
      if(shoreWasAllowed)Serial.println("[SHORE] GATE=BLOCKED; retaining records; WIFI_OFF_REQUESTED");
    }
    studyNetState.store(WiFi.getMode()==WIFI_OFF?0:3);
    shoreWasAllowed=false;netStarted=false;online=false;clockStarted=false;clockReported=false;
    session.clear();authRetry=StudyCloudAuth::Retry{};
    vTaskDelay(pdMS_TO_TICKS(20));continue;
  }
  if(!shoreWasAllowed){shoreWasAllowed=true;Serial.println("[SHORE] GATE=ALLOWED; hosted sync permitted");}
  studyNetState.store(WiFi.status()==WL_CONNECTED?2:1);
#endif
  if(!syncStopped){
   if(WiFi.status()!=WL_CONNECTED){if(online){online=false;
#if THESIS_STUDY_SF_CLOUD == 1
 session.clear();
#endif
 Serial.println("[STUDY-SF] WIFI_DISCONNECTED; retaining records");}if(!netStarted||uint32_t(now-lastConnect)>=30000U){netStarted=true;lastConnect=now;WiFi.persistent(false);WiFi.mode(WIFI_STA);WiFi.begin(c.ssid,c.password);}}
   else {if(!online){online=true;Serial.printf("[STUDY-SF] WIFI_CONNECTED ip=%s\n",WiFi.localIP().toString().c_str());}if(!clockStarted){configTime(0,0,c.ntp);clockStarted=true;Serial.println("[STUDY-SF] SNTP_STARTED");}
    if(!clockReported&&time(nullptr)>=1700000000){clockReported=true;Serial.printf("[STUDY-SF] CLOCK_READY epoch=%lld\n",(long long)time(nullptr));}
    if(time(nullptr)>=1700000000&&uxQueueMessagesWaiting(studyQueue)==0&&uint32_t(now-lastUpload)>=1000U){lastUpload=now;char batchId[37];newUuid(batchId);auto next=journal.prepare(batchId);
     if(next==StudySF::Journal::Next::Ready){
#if THESIS_STUDY_SF_CLOUD == 1
      if(!shorePermitFresh()){vTaskDelay(pdMS_TO_TICKS(20));continue;}
      if(!session.valid(now)){session.clear();if(authRetry.ready(now)){authRetry.mark(now);if(shorePermitFresh())cloudLogin(c,session);}vTaskDelay(pdMS_TO_TICKS(20));continue;}
      if(!shorePermitFresh()){vTaskDelay(pdMS_TO_TICKS(20));continue;}
      ResponseBuffer reply;int status=upload(c,journal.batch(),reply,session.token);
#else
      ResponseBuffer reply;int status=upload(c,journal.batch(),reply);
#endif
if(journal.confirm(status,reply.body)){Serial.println("[STUDY-SF] BATCH_CONFIRMED");Serial.printf("[STUDY-SF] RECEIPT %s\n",reply.body);}else {Serial.printf("[STUDY-SF] UPLOAD_UNCONFIRMED status=%d; retained\n",status);
#if THESIS_STUDY_SF_CLOUD == 1
 if(status==401||status==403){session.clear();authRetry.mark(millis());}
 else if(status==400||status==409||status==422)syncStopped=true;
#else
 if(status==400||status==401||status==403||status==409||status==422)syncStopped=true;
#endif
}}
     else if(next==StudySF::Journal::Next::Reclaimed)Serial.println("[STUDY-SF] ACKNOWLEDGED_JOURNAL_RECLAIMED");
     else if(next==StudySF::Journal::Next::Torn)Serial.println("[STUDY-SF] TORN_PRIOR_TAIL; retained; trial incomplete");
     else if(next==StudySF::Journal::Next::Fault){syncStopped=true;if(journal.storageFault()){
#if THESIS_STUDY_SF_UNIVERSAL_OFFLINE == 1
       // Reclaim/recreate can have changed the file. Never retry blindly.
       studyStorageReady.store(false);parkStorage(mount,mount.unmount(),"journal reclaim fault");return;
#else
       studyStorageReady.store(false);
#endif
     }Serial.println("[STUDY-SF] SYNC_READ_OR_RECLAIM_FAILED; review required");}
    }
   }
  }
#endif
  vTaskDelay(pdMS_TO_TICKS(20));
 }
}
bool enqueue(const StudySF::Record& r,bool valid){if(!captureOpen())return false;if(studyWorkerDead.load()||studyStartupUnavailableClean.load()){Serial.println("[STUDY-SF] CAPTURE_NOT_QUEUED storage unavailable; no durability claim");return false;}if(!valid||!studyQueue||xQueueSend(studyQueue,&r,0)!=pdTRUE){Serial.println("[STUDY-SF] CAPTURE_NOT_QUEUED; trial loss");return false;}return true;}
} // namespace
// Keep the positive worker compiled and linked, but provide no runtime grant.
extern "C" {extern void (*const thesis_study_sf_link_anchor)(void*) __attribute__((used))=studyWorker;}
bool thesisResearchExportRequest(const char* line){
 ResearchExport::Request request;
 if(!ResearchExport::parse(line,request)){Serial.println("[REX] ERROR INVALID_COMMAND");return false;}
 if(!exportQueue||!exportAllowed()||xQueueSend(exportQueue,&request,0)!=pdTRUE){Serial.println("[REX] BUSY RECORDING_OR_SHORE");return false;}
 return true;
}
bool thesisStudySfConfigured(){return storageUsable(studyConfig);}
void thesisStudySfSetContinuous(bool continuous){if(captureOpen()&&thesisStudySfConfigured())studyContinuous.store(continuous);}
bool thesisStudySfIsContinuous(){return captureOpen()&&studyContinuous.load();}
bool thesisStudySfStorageReady(){return studyStorageReady.load();}
// Main-loop only. No serial override or live caller in this source stage.
// Request is irreversible until reboot; ready means quiesced, not lossless.
// Read and written by the main loop only. Literal strings have static lifetime.
static const char* studyShutdownBlockReason=nullptr;
const char* thesisStudySfShutdownBlockReason(){return studyShutdownBlockReason;}
#if THESIS_STUDY_SF_UNIVERSAL_OFFLINE == 1
static bool shutdownReject(const char* reason){
 studyShutdownBlockReason=reason;
 Serial.printf("[BTN5R1] REJECT %s ready=%u dead=%u state=%u queues=%u/%u/%u\n",
  reason,unsigned(studyStorageReady.load()),unsigned(studyWorkerDead.load()),
  unsigned(studyShutdown.load()),unsigned(studyQueue!=nullptr),
  unsigned(researchQueue!=nullptr),unsigned(exportQueue!=nullptr));
 return false;
}
#endif
bool thesisStudySfRequestShutdown(){
 studyShutdownBlockReason=nullptr;
#if THESIS_STUDY_SF_UNIVERSAL_OFFLINE != 1
 studyShutdownBlockReason="SD PATH DISABLED";return false;
#else
 if(!studyQueue)return shutdownReject("SD QUEUE MISSING");
 if(studyShutdown.load()!=Btn2::State::Running)return shutdownReject("SD STATE NOT RUNNING");
 if(!researchQueue||!exportQueue)Serial.printf("[BTN5R1] OPTIONAL_QUEUE missing research=%u export=%u; no pending data in absent queue\n",unsigned(!researchQueue),unsigned(!exportQueue));
 // No worker I/O can follow the published clean-release witness.
 if(studyRecovering.load())return shutdownReject("SD RECOVERING");
 if(studyUncertainWrite.load())return shutdownReject("SD PENDING RECORDS");
 // Never use !storageReady alone: it also means mounting or failed writes.
 if(studyStartupUnavailableClean.load() && studyWorkerDead.load() && !studyStorageReady.load()){
   if(uxQueueMessagesWaiting(studyQueue)||(researchQueue&&uxQueueMessagesWaiting(researchQueue))||(exportQueue&&uxQueueMessagesWaiting(exportQueue))){
     return shutdownReject("SD PENDING RECORDS");
   }
   Btn2::State expected=Btn2::State::Running;
   if(!studyShutdown.compare_exchange_strong(expected,Btn2::State::Requested))return shutdownReject("SD STATE NOT RUNNING");
   studyContinuous.store(false);
   Serial.println("[BTN5R4] QUIESCE ready=1 storage unavailable; SPI3 released; Wi-Fi off; no durability claim");
   studyShutdown.store(Btn2::State::Ready);return true;
 }
 if(studyWorkerDead.load())return shutdownReject("SD WORKER STOPPED");
 if(!studyStorageReady.load())return shutdownReject("SD FLAG NOT READY");
 Btn2::State expected=Btn2::State::Running;
 if(!studyShutdown.compare_exchange_strong(expected,Btn2::State::Requested))return shutdownReject("SD STATE NOT RUNNING");
 if(studyWorkerDead.load()){
  // Worker may have finished cleanup between the readiness test and CAS.
  if(StudyRecovery::maySleep(studyStartupUnavailableClean.load(),true,studyUncertainWrite.load(),recoveryQueuesEmpty())){
   studyContinuous.store(false);studyShutdown.store(Btn2::State::Ready);return true;
  }
  studyShutdown.store(Btn2::State::Failed);return shutdownReject("SD WORKER STOPPED");
 }
 studyContinuous.store(false);
#if THESIS_STUDY_SF_CLOUD == 1
 shorePermitStamp.store(0);
#endif
 return true;
#endif
}
uint8_t thesisStudySfShutdownState(){return uint8_t(studyShutdown.load());}
#if THESIS_STUDY_SF_CLOUD == 1
void thesisStudySfSetShoreAllowed(bool allowed){shorePermitStamp.store(captureOpen()&&allowed?millis():0U);}
uint8_t thesisStudySfNetworkState(){return studyNetState.load();}
#endif
bool thesisStudySfStart(uint32_t node){
#if THESIS_STUDY_SF_OFFLINE_V003 == 1 || THESIS_STUDY_SF_SYNC_V003 == 1
 if(node!=3U)return false;
#endif
 if(!thesisStudySfConfigured()||studyQueue||node<1||node>9999)return false;newUuid(studyBoot);if(!studyEncoder.begin(node,studyBoot))return false;studyNode=node;studyQueue=xQueueCreate(8,sizeof(StudySF::Record));if(!studyQueue)return false;
 exportQueue=xQueueCreate(1,sizeof(ResearchExport::Request));
 researchQueue=xQueueCreate(32,sizeof(ResearchLog::Row));
 if(!researchQueue)Serial.println("[RESEARCH] QUEUE_UNAVAILABLE; DTN unaffected");
 if(!exportQueue)Serial.println("[REX] QUEUE_UNAVAILABLE; DTN unaffected");
 if(xTaskCreate(studyWorker,"study-sf",32768,const_cast<StudyConfig*>(&studyConfig),1,nullptr)!=pdPASS){vQueueDelete(studyQueue);studyQueue=nullptr;if(researchQueue){vQueueDelete(researchQueue);researchQueue=nullptr;}if(exportQueue){vQueueDelete(exportQueue);exportQueue=nullptr;}return false;}return true;}
void thesisResearchTelemetry(uint32_t ms,const char* utc,bool tx,const VesselPacket& p,int rc,
                             const char* rxResult,int rssi,double snr,bool positionValid,uint32_t duration){
 if(!thesisStudySfIsContinuous())return;
 ResearchLog::Row row;
 // Emergency evidence uses the existing telemetry CSV columns but distinct
 // labels, so ordinary TX/RX PDR denominators do not include control frames.
 const char* event=nullptr;
 if(p.packetType==PACKET_SOS)event=tx?(p.hopCount?"RELAY_SOS_TX":"SOS_TX"):"SOS_RX";
 else if(p.packetType==PACKET_SOS_CANCEL)event=tx?(p.hopCount?"RELAY_CANCEL_TX":"CANCEL_TX"):"CANCEL_RX";
 const bool ok=ResearchLog::telemetryPayload(row,tx,p.originNodeId,p.sequenceNumber,p.timestamp,rc,rxResult,rssi,snr,p.flags,p.hopCount,positionValid,p.latitude_e7,p.longitude_e7,duration,event);
 researchSubmit(row,ms,utc,ok);
}
void thesisResearchWeather(uint32_t ms,const char* utc,const ResearchLog::Weather& sample){
 if(!thesisStudySfIsContinuous())return;
 ResearchLog::Row row;const bool ok=ResearchLog::weatherPayload(row,sample);researchSubmit(row,ms,utc,ok);
}
bool thesisStudySfWeather(uint32_t ms,const char* utc,double t,double rh,double p,double trend,unsigned state,const char* micro,const char* pattern,bool valid,const char* macro){if(!thesisStudySfIsContinuous())return false;if(!studyQueue)return false;StudySF::Record r;return enqueue(r,studyEncoder.weather(r,ms,utc,t,rh,p,trend,state,micro,pattern,valid,macro));}
bool thesisStudySfGps(uint32_t ms,const char* utc,bool fix,double lat,double lon,int battery){if(!thesisStudySfIsContinuous())return false;if(!studyQueue)return false;StudySF::Record r;return enqueue(r,studyEncoder.gps(r,ms,utc,fix,lat,lon,battery));}
bool thesisStudySfControl(uint32_t ms,const char* utc,const VesselPacket& packet,uint8_t source){if(!studyQueue)return false;StudySF::Record r;return enqueue(r,studyEncoder.control(r,ms,utc,packet,source));}
