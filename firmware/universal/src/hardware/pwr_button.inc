// Option A: IO2 external key. No PMU gesture task or software PMU cutoff.
#include "../../../shared/hardware/external_power_key.h"
#include <esp_sleep.h>
#include <esp_attr.h>
#include <driver/rtc_io.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <atomic>
#ifndef THESIS_BTN4_IO2_SOS_LIVE
#define THESIS_BTN4_IO2_SOS_LIVE 0
#endif
#ifndef THESIS_BTN4_IO2_SLEEP_LIVE
#define THESIS_BTN4_IO2_SLEEP_LIVE 0
#endif
#if (THESIS_BTN4_IO2_SOS_LIVE != 0 && THESIS_BTN4_IO2_SOS_LIVE != 1) || (THESIS_BTN4_IO2_SLEEP_LIVE != 0 && THESIS_BTN4_IO2_SLEEP_LIVE != 1)
#error "Invalid BTN4 setting"
#endif
#if (THESIS_BTN4_IO2_SOS_LIVE || THESIS_BTN4_IO2_SLEEP_LIVE) && THESIS_STUDY_SF_UNIVERSAL_OFFLINE != 1
#error "BTN4 live mode requires shared study profile"
#endif
#if THESIS_BTN4_IO2_SLEEP_LIVE && THESIS_V003_F13_LIVE_OUTPUTS
#error "BTN4B needs a reviewed indicator off/hold strategy before combining live indicator outputs with sleep"
#endif
#if THESIS_BTN1_PWR_SOS_LIVE || THESIS_BTN2_CONTROLLED_SHUTDOWN_LIVE
#error "Old PMU live modes retired in Option A"
#endif
namespace ExternalButton {
#if THESIS_STUDY_SF_UNIVERSAL_OFFLINE == 1
static constexpr gpio_num_t pin=GPIO_NUM_2;
static_assert(SOS_BUTTON_GPIO==2,"IO2 previous pin assignment changed");
struct Event{uint32_t ms,epoch;ExternalKey::Action action;};
static QueueHandle_t events=nullptr;
static std::atomic<uint32_t> epoch{0};
static std::atomic<bool> fault{false};
static bool previewActive=false,waiting=false,terminal=false,reported=false;
static uint64_t context=0;
static uint32_t requested=0;
static bool setupOK=false;
// Temporary rejection only; no boot, hold-ready or successful-shutdown overlay.
static const char* powerNotice=nullptr;
static uint32_t noticeAt=0;
static void notifyPower(const char* reason){powerNotice=reason;noticeAt=millis();}
static const char* powerStatus(){
 if(powerNotice && uint32_t(millis()-noticeAt)<4000U)return powerNotice;
 return nullptr;
}
// Wake is a new boot. Restore only the operator's selected recording mode,
// not stale weather history, a previous network grant, or an emergency state.
RTC_DATA_ATTR static uint32_t sleepModeCookie=0;
RTC_DATA_ATTR static uint32_t sleepContinuous=0;
static bool restoreContinuous=false, resumeContinuous=false;
static constexpr uint32_t kSleepCookie=0x42543442UL;
static bool railBootOK=false;
// AXP2101 LDO enable register: ALDO1..4 and BLDO1..2 are bits 0..5.
// Checked I2C read distinguishes a bus failure from a zero enable mask.
static bool readLdoMask(uint8_t& value){
 PMUWire.beginTransmission(0x34);PMUWire.write(uint8_t(0x90));
 if(PMUWire.endTransmission(false)!=0)return false;
 if(PMUWire.requestFrom(uint8_t(0x34),uint8_t(1))!=1 || !PMUWire.available())return false;
 const int b=PMUWire.read();if(b<0)return false;value=uint8_t(b);return true;
}
static bool restoreRails(){
#if THESIS_BTN4_IO2_SLEEP_LIVE == 1
 // Existing initialization enables ALDO1, ALDO4 and BLDO2; the worker
 // owns BLDO1. Explicitly restore ALDO2 (onboard sensors) and ALDO3 (radio).
 uint8_t initial=0;if(!readLdoMask(initial))return false;
 const bool a=pmu.setALDO2Voltage(3300)&&pmu.enableALDO2();
 const bool b=pmu.setALDO3Voltage(3300)&&pmu.enableALDO3();
 delay(100);uint8_t mask=0;
 railBootOK=a&&b&&readLdoMask(mask)&&((mask&0x2f)==0x2f);
 Serial.printf("[BTN4B] RAIL_RESTORE ready=%u mask=%02X\n",unsigned(railBootOK),unsigned(mask));
 return railBootOK;
#else
 return true;
#endif
}
static void restoreRecording(bool workerStarted){
 if(workerStarted&&restoreContinuous){thesisStudySfSetContinuous(true);Serial.printf("[BTN4B] WAKE_RECORD_MODE=%s; storage startup still asynchronous\n",thesisStudySfIsContinuous()?"CONTINUOUS":"SOS_ARMED");}
 restoreContinuous=false;
}
#if THESIS_BTN4_IO2_SLEEP_LIVE == 1
static void restartAfterRailFailure(){
 sleepModeCookie=0;Serial.println("[BTN4B] RAIL_QUIESCE_FAILED; restarting to restore operational rails and storage");
 ESP.restart();
}
static bool isolatePeripherals(){
 // Called only on the main loop after worker unmount and radio sleep.
 // Release signals before removing their supplies, reducing back-power risk.
 if(oledAvailable)u8g2.setPowerSave(1);
 GPSSerial.end();Wire.end();
 const int pins[]={GPS_EN_PIN,GPS_RX_PIN,GPS_TX_PIN,GPS_PPS_PIN,
   LORA_SCK,LORA_MISO,LORA_MOSI,LORA_CS,LORA_DIO1,LORA_RST,LORA_BUSY,
   OLED_SDA_PIN,OLED_SCL_PIN,21,48,34,35,36,37,47,3};
 for(int p:pins)pinMode(p,INPUT);
 // No writes to charger controls, DC1, PMU shutdown, or uncertain M.2 rails.
 bool ok=true;
 ok=pmu.disableBLDO1()&&ok;ok=pmu.disableBLDO2()&&ok;
 ok=pmu.disableALDO4()&&ok;ok=pmu.disableALDO3()&&ok;
 ok=pmu.disableALDO1()&&ok;ok=pmu.disableALDO2()&&ok;
 uint8_t mask=0;const bool verified=readLdoMask(mask);
 Serial.printf("[BTN4B] LDO_OFF writes=%u read=%u mask=%02X; charger/DC1 untouched\n",unsigned(ok),unsigned(verified),unsigned(mask));
 return ok&&verified&&(mask&0x3f)==0;
}
#endif
static void capture(void*){
 ExternalKey::Gesture key;uint32_t seen=epoch.load();
 for(;;){
  uint32_t current=epoch.load();if(current!=seen){key.reset();seen=current;}
  const uint32_t now=millis();const auto action=key.sample(now,digitalRead(pin)==LOW);
  if(action!=ExternalKey::Action::None){Event e{now,seen,action};if(xQueueSend(events,&e,0)!=pdTRUE){fault.store(true);break;}}
  const TickType_t ticks=pdMS_TO_TICKS(10);vTaskDelay(ticks?ticks:1);
 }
 vTaskDelete(nullptr);
}
static void prepare(){
 // EXT0 leaves the pad in RTC mode after wake; return it to digital input.
 restoreContinuous=esp_sleep_get_wakeup_cause()==ESP_SLEEP_WAKEUP_EXT0 && sleepModeCookie==kSleepCookie && sleepContinuous==1;
 sleepModeCookie=0;sleepContinuous=0;
 setupOK=rtc_gpio_deinit(pin)==ESP_OK;
 if(setupOK)pinMode(pin,INPUT_PULLUP);
}
static void begin(){
 if(!setupOK||!VesselIdentity::ready()){Serial.println("[BTN4] UNAVAILABLE setup/identity");return;}
 context=localSOSGestureContext();events=xQueueCreate(8,sizeof(Event));
 if(!events){Serial.println("[BTN4] UNAVAILABLE queue");return;}
 if(xTaskCreate(capture,"io2-key",4096,nullptr,2,nullptr)!=pdPASS){vQueueDelete(events);events=nullptr;Serial.println("[BTN4] UNAVAILABLE task");return;}
 Serial.printf("[BTN4] READY IO2 SOS_LIVE=%u SLEEP_LIVE=%u wake=%d; release to arm\n",unsigned(THESIS_BTN4_IO2_SOS_LIVE),unsigned(THESIS_BTN4_IO2_SLEEP_LIVE),int(esp_sleep_get_wakeup_cause()));
#if THESIS_BTN4_IO2_SLEEP_LIVE == 1
 Serial.println("[BTN5R2] hold >=3s then release; active SOS/pending cancel block sleep");
 if(hasRecoveredPendingCancel())Serial.println("[BTN5R2] RECOVERED CANCEL: five taps resume prior cancellation; no automatic TX");
#endif
}
static bool emergency(){
#if THESIS_BTN4_IO2_SLEEP_LIVE == 1
 return thesisExternalSleepBlockReason()!=nullptr;
#else
 return localSOSGestureContext()!=0||getActiveSOSCount()>0;
#endif
}
static void resetInput(){epoch.fetch_add(1);Event e;while(xQueueReceive(events,&e,0)==pdTRUE){}}
static void requestSleep(){
 if(emergency()||fault.load()){
#if THESIS_BTN4_IO2_SLEEP_LIVE == 1
  const char* reason=fault.load()?"INPUT FAULT":thesisExternalSleepBlockReason();
  notifyPower(reason);Serial.printf("[BTN5R2] SLEEP_BLOCKED %s\n",reason);
#else
  Serial.println("[BTN4] SLEEP_BLOCKED emergency/input");
#endif
  return;
 }
#if THESIS_OLED_INDICATOR_TEST
 f13Indicators.cancelBench();
#endif
#if THESIS_BTN4_IO2_SLEEP_LIVE == 1
 if(terminal){Serial.println("[BTN4] RESTART_REQUEST to restore recording");ESP.restart();return;}
 if(!railBootOK){notifyPower("RAIL NOT READY");Serial.println("[BTN4B] SLEEP_BLOCKED rail boot verification");return;}
 resumeContinuous=thesisStudySfIsContinuous();
 if(!thesisStudySfRequestShutdown()){
  const char* reason=thesisStudySfShutdownBlockReason();
  notifyPower(reason?reason:"SD REJECT UNKNOWN");
  Serial.printf("[BTN5R1] SLEEP_BLOCKED %s\n",reason?reason:"SD REJECT UNKNOWN");return;
 }
 // Active/pending SOS was rejected before requesting the irreversible SD barrier.
 // No auto-sleep, no retry suspension, no routine display overlay.
 powerNotice=nullptr;
 waiting=true;requested=millis();Serial.println("[BTN4] QUIESCE_REQUESTED");
#else
 Serial.println("[BTN4] SLEEP_PREVIEW NO_SD_ACTION NO_SLEEP_ACTION");
#endif
}
static void serviceSleep(){
#if THESIS_BTN4_IO2_SLEEP_LIVE == 1
 const auto s=thesisStudySfShutdownState();
 if(fault.load()||emergency()||s==0||s>=3||uint32_t(millis()-requested)>=30000U){waiting=false;terminal=true;notifyPower("HOLD TO RESTART");Serial.println("[BTN4] SLEEP_BLOCKED; storage may be quiesced; long hold to restart when emergency clear");return;}
 if(s!=2||digitalRead(pin)==LOW)return;
 // Keep radio ownership in the main loop; no SPI from the capture task.
 if(!thesisExternalSleepRadio())return;
 waiting=false;terminal=true;
 const bool wakeOK=esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH,ESP_PD_OPTION_ON)==ESP_OK &&
  rtc_gpio_pullup_en(pin)==ESP_OK && rtc_gpio_pulldown_dis(pin)==ESP_OK && esp_sleep_enable_ext0_wakeup(pin,0)==ESP_OK;
 if(!wakeOK||digitalRead(pin)==LOW||fault.load()||emergency()){
  (void)esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT0);(void)rtc_gpio_deinit(pin);pinMode(pin,INPUT_PULLUP);startReceive();
  notifyPower("HOLD TO RESTART");Serial.println("[BTN4] SLEEP_BLOCKED wake/final gate; long hold to restart when emergency clear");return;}
 // The same main-loop indicator owner drives and holds the three outputs LOW.
 // No further indicator tick occurs before sleep or restart.
#if THESIS_V003_F13_SUPERVISED_DRIVER == 1
 if(!f13Indicators.prepareSleep()){Serial.println("[GPIO2] INDICATOR_SLEEP_FAILED");restartAfterRailFailure();return;}
#endif
 // Once power rails are touched, do not resume the loop with half-powered devices.
 // The normal boot path restores rails and mounts the permanently installed SD.
 if(!isolatePeripherals()){restartAfterRailFailure();return;}
 if(digitalRead(pin)==LOW || fault.load()){restartAfterRailFailure();return;}
 sleepContinuous=resumeContinuous?1U:0U;sleepModeCookie=kSleepCookie;
 Serial.println("[BTN4B] DEEP_SLEEP_REQUEST; IO2 wake only; six LDO enable bits off; charger unchanged");
#if THESIS_V003_F13_SUPERVISED_DRIVER == 1
 V003F13Indicators::Controller::armGlobalSleepHold();
#endif
 esp_deep_sleep_start();
#endif
}
static void poll(){
 if(!events)return;
 if(waiting){serviceSleep();if(!waiting)resetInput();return;}
 if(fault.load()){if(!reported){reported=true;notifyPower("INPUT FAULT");Serial.println("[BTN4] DISABLED capture fault");}return;}
 const uint64_t current=localSOSGestureContext();
 if(context!=current){context=current;resetInput();return;}
 Event e;
 while(xQueueReceive(events,&e,0)==pdTRUE){
  if(fault.load()||e.epoch!=epoch.load()||uint32_t(millis()-e.ms)>1000U||localSOSGestureContext()!=current){resetInput();return;}
  if(e.action==ExternalKey::Action::Sleep){resetInput();requestSleep();return;}
  if(e.action!=ExternalKey::Action::Five)continue;
#if THESIS_BTN4_IO2_SOS_LIVE == 1
  // Recovered cancellation retains deliberate operator resume through five presses.
  if(hasActiveLocalSOS()||hasRecoveredPendingCancel()){Serial.println("[BTN4] CANCEL_REQUEST");cancelActiveSOS();}
  else if(current==0){Serial.println("[BTN4] START_REQUEST");SOSControls::noteLocalSOS();transmitSOS();}
  else Serial.println("[BTN4] SOS_BLOCKED cancellation pending");
#else
  previewActive=!previewActive;Serial.printf("[BTN4] FIVE_PRESS_PREVIEW_%s NO_RF_ACTION\n",previewActive?"START":"CANCEL");
#endif
  context=localSOSGestureContext();resetInput();return;
 }
}
#endif
}
