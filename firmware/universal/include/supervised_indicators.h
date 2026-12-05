#pragma once
#include <Arduino.h>
#include <stdint.h>
#include <driver/gpio.h>
#include "weather_indicator_policy.h"

// F13, Vessel-003-only supervised physical weather/SOS adapter.
// Existing production PhysicalIndicators remains DISABLED. F12 micro watch
// remains VIRTUAL, never automatically drives the physical buzzer or LEDs.
// A separate LIVE build profile is required to make any pinMode/GPIO writes.
#ifndef THESIS_V003_F13_SUPERVISED_DRIVER
#define THESIS_V003_F13_SUPERVISED_DRIVER 0
#endif
#ifndef THESIS_V003_F13_LIVE_OUTPUTS
#define THESIS_V003_F13_LIVE_OUTPUTS 0
#endif
#ifndef THESIS_V003_F13_EXPLICIT_OPT_IN
#define THESIS_V003_F13_EXPLICIT_OPT_IN 0
#endif
#ifndef THESIS_V003_F13_HARDWARE_REVIEWED
#define THESIS_V003_F13_HARDWARE_REVIEWED 0
#endif
#if (THESIS_V003_F13_SUPERVISED_DRIVER != 0 && THESIS_V003_F13_SUPERVISED_DRIVER != 1) || \
    (THESIS_V003_F13_LIVE_OUTPUTS != 0 && THESIS_V003_F13_LIVE_OUTPUTS != 1) || \
    (THESIS_V003_F13_EXPLICIT_OPT_IN != 0 && THESIS_V003_F13_EXPLICIT_OPT_IN != 1) || \
    (THESIS_V003_F13_HARDWARE_REVIEWED != 0 && THESIS_V003_F13_HARDWARE_REVIEWED != 1)
#error "Invalid F13 indicator driver flag"
#endif
#if THESIS_V003_F13_SUPERVISED_DRIVER == 1 && \
    (THESIS_V003_F12_INDICATOR_PREVIEW != 1 || THESIS_V003_F12_INDICATOR_PREVIEW_OPT_IN != 1 || \
     THESIS_V003_F11_MACRO_FIVE_MEDIAN != 1 || THESIS_V003_F10_MICRO_NOWCAST != 1 || \
     THESIS_V003_F09_SHARED_SENSOR_BUS != 1 || WEATHER_FAST_TEST != 0)
#error "F13 requires real-time F09/F10/F11/F12 preview profile"
#endif
#if THESIS_V003_F13_LIVE_OUTPUTS == 1 && \
    (THESIS_V003_F13_SUPERVISED_DRIVER != 1 || THESIS_V003_F13_EXPLICIT_OPT_IN != 1 || \
     THESIS_V003_F13_HARDWARE_REVIEWED != 1)
#error "F13 physical GPIO needs explicit opt-in and reviewed wiring"
#endif

// GPIO2 fleet extension: keep the legacy F13 live profile separate and OFF.
#ifndef THESIS_GPIO2_FLEET_OUTPUTS
#define THESIS_GPIO2_FLEET_OUTPUTS 0
#endif
#ifndef THESIS_GPIO2_WIRING_REVIEWED
#define THESIS_GPIO2_WIRING_REVIEWED 0
#endif
#if (THESIS_GPIO2_FLEET_OUTPUTS != 0 && THESIS_GPIO2_FLEET_OUTPUTS != 1) || (THESIS_GPIO2_WIRING_REVIEWED != 0 && THESIS_GPIO2_WIRING_REVIEWED != 1)
#error "Invalid GPIO2 flags"
#endif
#if THESIS_GPIO2_FLEET_OUTPUTS && (THESIS_GPIO2_WIRING_REVIEWED != 1 || THESIS_STUDY_SF_UNIVERSAL_OFFLINE != 1 || THESIS_V003_F13_SUPERVISED_DRIVER != 1 || THESIS_V003_F13_LIVE_OUTPUTS || THESIS_V003_F13_EXPLICIT_OPT_IN || THESIS_V003_F13_HARDWARE_REVIEWED || THESIS_FLEET_USB_ENROLLMENT || THESIS_F22_FLEET_OPERATIONAL || THESIS_F22R3A_STANDARD_FLEET_PREVIEW || THESIS_F22R2_PASSIVE_CAPABILITY_OBSERVER || THESIS_F23D_PHYSICAL_CANDIDATE || THESIS_F23D_SD_EVIDENCE || THESIS_V003_F08_INDICATOR_BENCH || THESIS_V003_F14_INDICATOR_PROBE || THESIS_LAB_RELAY_TX)
#error "GPIO2 requires independently reviewed fleet wiring and exclusive GPIO ownership"
#endif
#ifndef THESIS_OLED_INDICATOR_TEST
#define THESIS_OLED_INDICATOR_TEST 0
#endif
#if THESIS_OLED_INDICATOR_TEST != 0 && THESIS_OLED_INDICATOR_TEST != 1
#error "Invalid OLED indicator test flag"
#endif
#if THESIS_OLED_INDICATOR_TEST && (!THESIS_GPIO2_FLEET_OUTPUTS || !THESIS_V003_F13_SUPERVISED_DRIVER || !THESIS_V003_F19_DUAL_DISPLAY || !THESIS_V003_F09_SHARED_SENSOR_BUS)
#error "OLED test needs reviewed fleet output owner and shared sensor wiring"
#endif
#if THESIS_OLED_INDICATOR_TEST
#include "indicator_bench_test.h"
#endif
namespace V003F13Indicators {
static constexpr int kYellowPin = 39;
static constexpr int kRedPin = 44;
static constexpr int kBuzzerDriverPin = 38;
static constexpr bool kLegacyOutputsEnabled = THESIS_V003_F13_SUPERVISED_DRIVER == 1 &&
    THESIS_V003_F13_LIVE_OUTPUTS == 1 && THESIS_V003_F13_EXPLICIT_OPT_IN == 1 &&
    THESIS_V003_F13_HARDWARE_REVIEWED == 1;
static constexpr bool kFleetOutputsEnabled = THESIS_GPIO2_FLEET_OUTPUTS == 1;
static constexpr bool kPhysicalOutputsEnabled = kLegacyOutputsEnabled || kFleetOutputsEnabled;
static_assert(kYellowPin == 39 && kRedPin == 44 && kBuzzerDriverPin == 38,
              "Vessel-003 F08-reviewed pins must remain unchanged");

class Controller {
 public:
  // Only the fleet owner uses digital-pad retention. Global sleep hold is
  // released early on wake; individual low holds remain until authorized begin.
  static void releaseGlobalSleepHold() {
    if constexpr (kFleetOutputsEnabled) gpio_deep_sleep_hold_dis();
  }
  static void armGlobalSleepHold() {
    if constexpr (kFleetOutputsEnabled) gpio_deep_sleep_hold_en();
  }
  bool prepareSleep() {
    if constexpr (!kFleetOutputsEnabled) return !kLegacyOutputsEnabled;
    if (!authorized_) return false;
    const int pins[] = {kYellowPin, kRedPin, kBuzzerDriverPin};
    bool ok = true;
    for (int p : pins) ok = (gpio_set_level(static_cast<gpio_num_t>(p), 0) == ESP_OK) && ok;
    if (!ok) return false;
#if THESIS_OLED_INDICATOR_TEST
    bench_.cancel(); benchPolicy_ = WeatherIndicators::Policy{}; benchDriving_ = false;
#endif
    previous_ = WeatherIndicators::Outputs{};
    applied_ = WeatherIndicators::Outputs{};
    policy_ = WeatherIndicators::Policy{};
    for (int p : pins) ok = (gpio_hold_en(static_cast<gpio_num_t>(p)) == ESP_OK) && ok;
    if (!ok) return false; // caller restarts; no half-held loop resume
    return true;
  }

  // PMU's isEnableBLDO2() is the rail *enable bit*, NOT measured voltage.
  // Caller must check persistent ID 3 and F09 sensor authorization first.
  void begin(bool vessel003Authorized, bool pmuBldo2EnableBit) {
    authorized_ = vessel003Authorized && pmuBldo2EnableBit;
    railLost_ = false;
#if THESIS_OLED_INDICATOR_TEST
    bench_.cancel(); benchPolicy_ = WeatherIndicators::Policy{}; benchDriving_ = false;
#endif
    previous_ = WeatherIndicators::Outputs{};
    applied_ = WeatherIndicators::Outputs{};
    policy_ = WeatherIndicators::Policy{};
    if (!authorized_) return; // wrong ID / disabled rail -> zero GPIO calls
    if constexpr (kPhysicalOutputsEnabled) {
      // Dedicated transistor pulldown keeps buzzer OFF before GPIO setup.
      // Configure outputs before writing LOW (Arduino-ESP32 3.x).
      if constexpr (kFleetOutputsEnabled) {
        // Preload the LOW output latch and configure direction before releasing
        // retained pads. External active-HIGH driver pulldowns are mandatory.
        const int pins[] = {kYellowPin, kRedPin, kBuzzerDriverPin};
        bool ok = true;
        for (int p : pins) {
          const auto gpio = static_cast<gpio_num_t>(p);
          ok = (gpio_set_level(gpio, 0) == ESP_OK) && ok;
          pinMode(p, OUTPUT);
          ok = (gpio_set_level(gpio, 0) == ESP_OK) && ok;
        }
        if (ok) for (int p : pins) ok = (gpio_hold_dis(static_cast<gpio_num_t>(p)) == ESP_OK) && ok;
        if (!ok) { authorized_ = false; railLost_ = true; }
      } else {
        pinMode(kYellowPin, OUTPUT); digitalWrite(kYellowPin, LOW);
        pinMode(kRedPin, OUTPUT); digitalWrite(kRedPin, LOW);
        pinMode(kBuzzerDriverPin, OUTPUT); digitalWrite(kBuzzerDriverPin, LOW);
      }
    }
  }

  void tick(uint32_t now, uint8_t macroState, bool macroInputsValid,
            bool localSOS, bool receivedSOS, bool pmuBldo2EnableBit,
            bool benchContext = false) {
#if !THESIS_OLED_INDICATOR_TEST
    (void)benchContext;
#endif
    if (!authorized_ || railLost_) return;
    if (!pmuBldo2EnableBit) {
      // Fail closed, latched until reboot: a dropped PMU enable state
      // must not automatically rearm outputs when the rail returns.
      railLost_ = true;
#if THESIS_OLED_INDICATOR_TEST
      bench_.cancel(); benchPolicy_ = WeatherIndicators::Policy{}; benchDriving_ = false;
#endif
      previous_ = WeatherIndicators::Outputs{};
      policy_ = WeatherIndicators::Policy{};
      if constexpr (kPhysicalOutputsEnabled) {
        digitalWrite(kYellowPin, LOW);
        digitalWrite(kRedPin, LOW);
        digitalWrite(kBuzzerDriverPin, LOW);
      }
      return;
    }
    // Real policy always evaluated first. F10 remains virtual-only.
    // The separate opt-in bench pattern never changes real weather/SOS state.
    previous_ = policy_.update(now, macroState, macroInputsValid,
                               localSOS, receivedSOS);
#if THESIS_OLED_INDICATOR_TEST
    const auto pattern = bench_.tick(now, benchContext && benchEligible());
    benchDriving_ = pattern != IndicatorBench::Pattern::Off;
    if (benchDriving_) {
      using P = IndicatorBench::Pattern;
      previous_ = benchPolicy_.update(now,
          pattern == P::Front ? WEATHER_FRONT : pattern == P::Squall ? WEATHER_SQUALL : WEATHER_NORMAL,
          true, pattern == P::SOS, false);
    } else benchPolicy_ = WeatherIndicators::Policy{};
#endif
    if constexpr (kPhysicalOutputsEnabled) {
      // Write only transitions: no continuous GPIO bus churn in the fast loop.
      if (previous_.yellow != applied_.yellow)
        digitalWrite(kYellowPin, previous_.yellow ? HIGH : LOW);
      if (previous_.red != applied_.red)
        digitalWrite(kRedPin, previous_.red ? HIGH : LOW);
      if (previous_.buzzer != applied_.buzzer)
        digitalWrite(kBuzzerDriverPin, previous_.buzzer ? HIGH : LOW);
      applied_ = previous_;
    }
  }

#if THESIS_OLED_INDICATOR_TEST
  bool benchEligible() const {
    return kFleetOutputsEnabled && authorized_ && !railLost_ &&
           policy_.mode() == WeatherIndicators::Mode::Off;
  }
  IndicatorBench::Pattern cycleBench(uint32_t now, bool context) {
    const auto p = bench_.cycle(now, context && benchEligible());
    benchPolicy_ = WeatherIndicators::Policy{};
    if (p == IndicatorBench::Pattern::Off) cancelBench();
    return p;
  }
  void cancelBench() {
    bench_.cancel(); benchPolicy_ = WeatherIndicators::Policy{};
    // The existing driver remains the sole owner of all output writes.
    // Only clear an actively applied test, never an actual warning.
    if (benchDriving_ && authorized_ && !railLost_ &&
        policy_.mode() == WeatherIndicators::Mode::Off) {
      digitalWrite(kYellowPin, LOW); digitalWrite(kRedPin, LOW);
      digitalWrite(kBuzzerDriverPin, LOW);
      previous_ = WeatherIndicators::Outputs{};
      applied_ = previous_;
    }
    benchDriving_ = false;
  }
  bool benchActive() const { return bench_.active(); }
  IndicatorBench::Pattern benchSelection() const { return bench_.selected(); }
#endif
  bool authorized() const { return authorized_; }
  bool railLost() const { return railLost_; }
  WeatherIndicators::Mode mode() const { return policy_.mode(); }
  WeatherIndicators::Outputs outputs() const { return previous_; }
 private:
#if THESIS_OLED_INDICATOR_TEST
  IndicatorBench::Session bench_{};
  WeatherIndicators::Policy benchPolicy_{};
  bool benchDriving_ = false;
#endif
  bool authorized_ = false;
  bool railLost_ = false;
  WeatherIndicators::Policy policy_{};
  WeatherIndicators::Outputs previous_{};
  WeatherIndicators::Outputs applied_{};
};
} // namespace V003F13Indicators
