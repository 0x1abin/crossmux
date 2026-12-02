#include "HalPowerManager.h"

#include <BoardConfig.h>
#if FREEINK_DEVICE_METALIO_EINK4
#include <MetalioEInk4Board.h>
#endif
#if FREEINK_DEVICE_READPICO
#include <BoardReadPico.h>
#endif
#include <Logging.h>
#include <PowerManager.h>
#include <WiFi.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <soc/soc_caps.h>

#include <cassert>

#if CONFIG_IDF_TARGET_ESP32C3 && FREEINK_CAP_BLE_HID_HOST
#include <BleKeyboardHost.h>
#endif

#include <HalFrontlight.h>

#include "HalGPIO.h"
#include "Waveshare397Power.h"

#if FREEINK_DEVICE_PAPERMONO
#include <M5Pm1.h>
#endif

HalPowerManager powerManager;  // Singleton instance

// GPIO13 is the existing Xteink C3 deep-sleep shutdown signal; the X3 profile
// also identifies it as the SD power rail. Its X4 hardware role is unverified.
// Other boards use it for unrelated signals, including X4 Pro display CS.
static constexpr gpio_num_t XTEINK_C3_GPIO13 = GPIO_NUM_13;

namespace {
#if !FREEINK_DEVICE_READPICO
struct StandbyRetention {
  int8_t pin;
  int activeLevel;
};

StandbyRetention standbyRetention() {
  const auto& board = BoardConfig::ACTIVE;
  switch (board.board) {
    case BoardConfig::Board::XteinkX4:
      return {board.power.latch0, HIGH};
    case BoardConfig::Board::XteinkX3:
    case BoardConfig::Board::XteinkX3Uc8279:
      return {board.sd.powerEnable, board.sd.powerActiveHigh ? HIGH : LOW};
    default:
      // All other profiles remain unvalidated.
      return {BoardConfig::PIN_UNASSIGNED, LOW};
  }
}
#endif  // !FREEINK_DEVICE_READPICO

#if FREEINK_DEVICE_READPICO
// Read Pico turns "off" through the CW32L010 PMU, not through the ESP: there is
// no ESP-side deep-sleep wake source on this board (the FCA9555 INT# on GPIO41
// and the CST836U INT# on GPIO43 are not RTC-capable pads, and the real wake
// events — PMU key, AC-in, RTC alarm — belong to the PMU; read-pico.md B9/B10).
// Installing this hook is what keeps freeink::PowerManager::deepSleep() from
// calling esp_deep_sleep_start() and stranding the chip with nothing able to
// wake it. Signature is void() while the board calls return bool, so the failure
// is logged here; a returned hook means the PMU never cut the rail, and the SDK
// then idles instead of sleeping.
void readPicoHostShutdown() {
  // The sleep-screen path: HOST_SOFT_SLEEP asks the PMU to drop the host EN rail
  // (same endpoint as the reference firmware's APP_SLEEP_DEEP). It only accepts
  // the request from RUNNING, which it re-establishes internally.
  if (BoardReadPico::pmuSoftSleep()) return;

  LOG_ERR("PWR", "PMU soft-sleep handoff failed; requesting a full power-off");
  if (BoardReadPico::pmuPowerOff()) return;

  // Nothing else can turn this board off, and there is no wake source to arm, so
  // report it and let the SDK idle rather than entering a wake-less deep sleep.
  LOG_ERR("PWR", "PMU power-off handoff failed; no ESP wake source, idling");
}

// Read Pico light sleep: one LEVEL wake on the FCA9555 INT# (GPIO41, active-low)
// plus the timer, armed through the board-agnostic freeink::PowerManager
// primitives. GPIO41 is a plain digital pad with no RTC capability, which is
// exactly why this is a light-sleep source and can never be a deep-sleep one
// (read-pico.md B9; PowerManager.h isDeepSleepWakePin()).
//
// The accelerometer INT1 (GPIO1, wake-high) is deliberately NOT armed. The
// SC7A20H only asserts INT1 after AOI1/HPIS1 pickup-wake configuration, and
// nothing programs those registers: the SDK IMU exposes begin/read/sleep/wake
// only (Imu.h), CrossMux has no pickup-to-wake feature, and CTRL3 (INT1_CFG)
// stays 0, so INT1 can never assert. Arming a level trigger on a line nothing
// drives would be dead configuration pretending to be a wake source; the
// primitive takes the high mask whenever a pickup-wake feature lands.
HalPowerManager::LightSleepWakeReason lightSleepReadPico(const uint32_t seconds) {
  using LightSleepWakeReason = HalPowerManager::LightSleepWakeReason;
  constexpr uint64_t kIoeIntMask = 1ULL << READPICO_IOE_INT;

  if (seconds == 0) {
    LOG_ERR("PWR", "Invalid light-sleep request: seconds=0");
    return LightSleepWakeReason::Failed;
  }
  if (!BoardReadPico::ready()) {
    // Without the expander the INT# net has no driver and no reader, so there is
    // no wake source to arm and no way to attribute a wake.
    LOG_ERR("PWR", "FCA9555 is not up; no light-sleep wake source available");
    return LightSleepWakeReason::Failed;
  }

  // Release a pending assertion first: the expander's INT# is open-drain and NOT
  // latched, and reading its Input register is what releases it (fca9555.h).
  // Leaving a stale low on the line would end the sleep immediately.
  BoardReadPico::clearIoeInt();

  if (!freeink::PowerManager::armLightSleepWakeupLevels(kIoeIntMask, 0)) {
    LOG_ERR("PWR", "Failed to arm the GPIO%d light-sleep wake", READPICO_IOE_INT);
    return LightSleepWakeReason::Failed;
  }
  const esp_err_t timerError = esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(seconds) * 1000000ULL);
  if (timerError != ESP_OK) {
    freeink::PowerManager::clearLightSleepWakeup(kIoeIntMask);
    LOG_ERR("PWR", "Failed to arm the light-sleep timer: %d", static_cast<int>(timerError));
    return LightSleepWakeReason::Failed;
  }

  const esp_err_t sleepError = esp_light_sleep_start();
  const esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  freeink::PowerManager::clearLightSleepWakeup(kIoeIntMask);
  const esp_err_t timerCleanupError = esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);

  if (sleepError != ESP_OK) {
    LOG_ERR("PWR", "Light sleep failed: %d", static_cast<int>(sleepError));
    return LightSleepWakeReason::Failed;
  }
  if (timerCleanupError != ESP_OK) {
    LOG_ERR("PWR", "Failed to clean up the light-sleep timer: %d", static_cast<int>(timerCleanupError));
    return LightSleepWakeReason::Failed;
  }

  switch (cause) {
    case ESP_SLEEP_WAKEUP_TIMER:
      return LightSleepWakeReason::Timer;
    case ESP_SLEEP_WAKEUP_GPIO:
      // The armed line is the expander INT#, i.e. the PMU's own interrupt (power
      // key, AC-in, RTC alarm) or any other expander input change (card detect,
      // PGOOD). Reported as PowerButton because that is the only "an external
      // event ended the sleep" value the enum has; StandbyActivity leaves
      // immersive standby on it, which is the correct response to any of them.
      // No waitForPowerButtonRelease(): the key is PMU-owned and there is no GPIO
      // to poll.
      return LightSleepWakeReason::PowerButton;
    default:
      LOG_ERR("PWR", "Unexpected light-sleep wake cause: %d", static_cast<int>(cause));
      return LightSleepWakeReason::Failed;
  }
}
#endif  // FREEINK_DEVICE_READPICO
}  // namespace

void HalPowerManager::begin() {
#if FREEINK_DEVICE_READPICO
  // Board-owned shutdown path, installed once the board is up (HalGPIO::begin()
  // ran before this). Every other target leaves the hook unset and keeps the
  // existing esp_deep_sleep_start() behaviour byte-for-byte.
  freeink::PowerManager::setHostShutdownHook(&readPicoHostShutdown);
#endif
#if FREEINK_DEVICE_WAVESHARE_EPAPER_397
  if (!Waveshare397Power::begin()) LOG_ERR("PWR", "AXP2101 initialization failed");
#endif
  if (BoardConfig::ACTIVE.batteryAdc >= 0) {
    pinMode(BoardConfig::ACTIVE.batteryAdc, INPUT);
  }
  // Board charger setup (Picco SGM41562: stock charge voltage and limits); a
  // no-op on boards without a configurable charger.
  if (BatteryMonitor::configureCharger()) LOG_INF("PWR", "Charger configured");
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  if (!setCpuFrequencyMhz(320)) LOG_ERR("PWR", "Could not set the 320 MHz EPDiy clock");
#endif
  normalFreq = getCpuFrequencyMhz();
  modeMutex = xSemaphoreCreateMutex();
  assert(modeMutex != nullptr);
}

void HalPowerManager::setPowerSaving(bool enabled) {
#if FREEINK_DEVICE_MURPHY_M4 || FREEINK_DEVICE_METALIO_EINK4_PLUS
  // Keep the S31 LCD feed stable and avoid changing clocks during background touch on Murphy.
  (void)enabled;
  return;
#else
  if (normalFreq <= 0) {
    return;  // invalid state
  }

  auto wifiMode = WiFi.getMode();
  if (wifiMode != WIFI_MODE_NULL) {
    // Wifi is active, force disabling power saving
    enabled = false;
  }
#if CONFIG_IDF_TARGET_ESP32C3 && FREEINK_CAP_BLE_HID_HOST
  // Manual 10 MHz downclocking bypasses the controller's IDF power locks.
  // Protect the entire host lifetime, including scans and reconnect attempts.
  if (BleHid.isRunning()) enabled = false;
#endif

  // Serialize the entire clock transition: Arduino's APB callbacks retain SPI
  // locks between BEFORE/AFTER, so concurrent frequency changes can deadlock.
  xSemaphoreTake(modeMutex, portMAX_DELAY);
  const bool targetLowPower = enabled && currentLockMode == None;
  if (isLowPower != targetLowPower) {
    const int targetFrequency = targetLowPower ? LOW_POWER_FREQ : normalFreq;
    if (setCpuFrequencyMhz(targetFrequency)) {
      isLowPower = targetLowPower;
      LOG_DBG("PWR", "CPU frequency now %u MHz", getCpuFrequencyMhz());
    } else {
      LOG_DBG("PWR", "Failed to set CPU frequency = %d MHz", targetFrequency);
    }
  }

  xSemaphoreGive(modeMutex);
#endif
}

#if FREEINK_DEVICE_METALIO_EINK4_PLUS
bool HalPowerManager::waitForMetalioStandbyWake(const bool retainMemory) const {
  using namespace freeink::metalioplus;
  constexpr uint64_t wakeMask = 1ULL << EXPANDER_INT_GPIO;
  constexpr uint16_t powerKeyMask = 1u << PIN_POWER_KEY;
  if (!prepareKeyWake()) {
    LOG_ERR("PWR", "Metalio Plus standby: expander interrupt did not clear");
    return false;
  }
  // The live frame, cached layout and font data are in PSRAM. Keep its supply
  // on through light sleep, then return to the normal policy after waking.
  if (retainMemory && esp_sleep_pd_config(ESP_PD_DOMAIN_VDDSDIO, ESP_PD_OPTION_ON) != ESP_OK) {
    LOG_ERR("PWR", "Metalio Plus standby: could not retain PSRAM power");
    return false;
  }
  const auto armResult = esp_sleep_enable_ext1_wakeup_io(wakeMask, ESP_EXT1_WAKEUP_ANY_LOW);
  if (armResult != ESP_OK) {
    if (retainMemory) esp_sleep_pd_config(ESP_PD_DOMAIN_VDDSDIO, ESP_PD_OPTION_AUTO);
    LOG_ERR("PWR", "Metalio Plus standby: EXT1 setup failed (%d)", static_cast<int>(armResult));
    return false;
  }

  LOG_DBG("PWR", "Entering Metalio Plus standby (retained=%d)", retainMemory);
  unsigned rejectedSleeps = 0;
  bool pressed = false;
  for (;;) {
    const auto result = esp_light_sleep_start();
    uint16_t inputs = 0;
    if (!readInputs(inputs)) {
      LOG_ERR("PWR", "Metalio Plus standby: wake key read failed");
      break;
    }
    if ((inputs & powerKeyMask) == 0) {
      pressed = true;
      break;
    }
    if (digitalRead(EXPANDER_INT_GPIO) == LOW) {
      LOG_ERR("PWR", "Metalio Plus standby: shared wake line stayed low");
      break;
    }
    if (result == ESP_OK) {
      rejectedSleeps = 0;
    } else if (result == ESP_ERR_SLEEP_REJECT && ++rejectedSleeps < 3) {
      delay(10);
    } else {
      LOG_ERR("PWR", "Metalio Plus light sleep failed (%d)", static_cast<int>(result));
      break;
    }
  }
  esp_sleep_disable_ext1_wakeup_io(wakeMask);
  if (retainMemory) esp_sleep_pd_config(ESP_PD_DOMAIN_VDDSDIO, ESP_PD_OPTION_AUTO);
  return pressed;
}
#endif

void HalPowerManager::startDeepSleep(HalGPIO& gpio, const bool wakeOnHeldButton,
                                    [[maybe_unused]] const bool allowShortPressWake) const {
  // Frontlight and touch may share I2C; turn the light off before releasing it.
  Frontlight.setOn(false);
#if FREEINK_DEVICE_WAVESHARE_EPAPER_397
  Waveshare397Power::waitForPowerButtonRelease();
#endif
#if defined(ENABLE_SERIAL_LOG) && !FREEINK_DEVICE_METALIO_EINK4 && !FREEINK_DEVICE_READPICO && \
    !FREEINK_DEVICE_METALIO_EINK4_PLUS
  // Tear down HWCDC so the host sees a clean disconnect and the peripheral
  // doesn't hold power domains that interfere with USB-powered GPIO wake.
  // logSerial is the raw HWCDC reference; Serial is the MySerialImpl proxy
  // (which doesn't expose end()).
  //
  // Metalio and Read Pico are excluded because neither has a USB-powered GPIO
  // wake to protect: their "off" is a board-owned shutdown (M5PM1 / the CW32L010
  // PMU) that drops the rail, and tearing HWCDC down first would swallow the very
  // handoff diagnostics those boards need when the shutdown fails.
  logSerial.end();
#endif

#if !SOC_PM_SUPPORT_EXT1_WAKEUP
  if (gpio.isXteinkDevice()) {
    // Keep the existing GPIO13 deep-sleep shutdown behavior unchanged while
    // its exact X4 hardware role remains unverified (the SDK still handles wake).
    // Release any surviving pad hold first: hold_en survives deep sleep via
    // the SDK's deepSleep() (esp_sleep_config_gpio_isolate +
    // gpio_deep_sleep_hold_en), and a held pad silently ignores the drive.
    gpio_hold_dis(XTEINK_C3_GPIO13);
    gpio_set_direction(XTEINK_C3_GPIO13, GPIO_MODE_OUTPUT);
    gpio_set_level(XTEINK_C3_GPIO13, 0);
    gpio_hold_en(XTEINK_C3_GPIO13);
  }
#endif

  // Hold every configured power-latch pin HIGH through deep sleep. These are
  // keep-alive enables (the X4 Pro's master peripheral rail on GPIO1, the
  // Sticky's PWR_HOLD/PWR_LOCK): deepSleep() isolates all pads
  // (esp_sleep_config_gpio_isolate), so a latch without an armed hold loses its
  // output driver and floats — on the X4 Pro the latch drops as soon as
  // external power leaves (serial/pogo adapter unplugged), and the next power-
  // button press cold-boots instead of fast-waking. holdPowerRails() asserted
  // the latches at boot but arms no sleep hold; arm it here instead. Skips
  // XTEINK_C3_GPIO13: it IS power.latch0 on the C3 Xteink boards, where the
  // block above drives it LOW on purpose (battery power-off).
  for (const int8_t pin : {BoardConfig::ACTIVE.power.latch0, BoardConfig::ACTIVE.power.latch1}) {
    if (pin < 0 || static_cast<gpio_num_t>(pin) == XTEINK_C3_GPIO13) continue;
    const auto g = static_cast<gpio_num_t>(pin);
    // Release any surviving pad hold first: a held pad silently ignores the
    // drive below (same trap as the GPIO13 block above).
    gpio_hold_dis(g);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, HIGH);
    gpio_hold_en(g);
  }

  // Cut the gated peripheral rails (touch/SD/EPD on boards like the Sticky) and
  // hold the enables off through deep sleep — otherwise the GT911 and SD card
  // stay powered all through "off" and drain the battery. No-op on boards with
  // no switched rails (X4/X3). Trade-off: no touch-to-wake; wake is the power
  // button. Must run after display.deepSleep() so the panel controller gets its
  // deep-sleep command while its rail is still up (enterDeepSleep() in main.cpp
  // guarantees that ordering).
  gpio.prepareForDeepSleep();
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  using namespace freeink::metalioplus;
  if (allowShortPressWake) {
    if (waitForMetalioStandbyWake(false)) gpio.restartFromStandby();
    LOG_ERR("PWR", "Metalio Plus standby unavailable; falling back to power off");
  }
  powerOff();
  constexpr auto wakePin = freeink::metalioplus::EXPANDER_INT_GPIO;
  if (esp_sleep_is_valid_wakeup_gpio(wakePin) && freeink::metalioplus::prepareKeyWake()) {
    freeink::PowerManager::armWakeOnPins(1ULL << wakePin);
    freeink::PowerManager::deepSleep();
  }
  freeink::metalioplus::waitForPowerKeyThenRestart();
#elif FREEINK_DEVICE_METALIO_EINK4
  // Keep USB diagnostics available if external power prevents the hardware cut.
  if (!freeink::metalio::powerOff()) LOG_ERR("PWR", "Metalio shutdown pulse failed; falling back to deep sleep");
  freeink::PowerManager::deepSleepUntilPowerButton();
#else
  freeink::PowerManager::powerDownRailsForSleep();

#if FREEINK_DEVICE_WAVESHARE_EPAPER_397
  // No AXP2101 soft-off: on this board it does not reliably cut MCU power, and the
  // power key (GPIO38) is not an RTC pin, so whichever state the cut landed in left
  // only one of PWR / confirm able to wake. Always ESP deep sleep, woken by any rotary
  // key; a long PWR hold remains the PMIC hard-off. GPIO0 is a strap, so not a wake pin.
  if (!Waveshare397Power::setDisplayPower(false) || !Waveshare397Power::setAudioPower(false)) {
    LOG_ERR("PWR", "AXP2101 rail shutdown failed before deep sleep");
  }
  constexpr int8_t WAKE_PINS[] = {4, 5, 6};
  uint64_t wakeMask = 0;
  for (const int8_t pin : WAKE_PINS) {
    pinMode(pin, INPUT_PULLUP);
    wakeMask |= 1ULL << pin;
  }
  const auto anyHeld = [&] {
    for (const int8_t pin : WAKE_PINS) {
      if (digitalRead(pin) == LOW) return true;
    }
    return false;
  };
  while (anyHeld()) delay(50);
  freeink::PowerManager::armWakeOnPins(wakeMask, true);
  freeink::PowerManager::deepSleep();
#elif FREEINK_DEVICE_PAPERMONO
  // Its power button is behind the M5PM1 PMIC rather than an ESP GPIO, so
  // normal GPIO deep sleep would have no wake source. Ask the PMIC to shut the
  // device down; a button click then restarts it through a cold boot.
  if (freeink::m5pm1::requestShutdown()) {
    delay(1000);  // allow the PMIC firmware time to drop power
  }
#endif

#if !FREEINK_DEVICE_WAVESHARE_EPAPER_397
  if (wakeOnHeldButton) {
    freeink::PowerManager::armPowerButtonWakeup();
    freeink::PowerManager::deepSleep();
  }
  // Waits for the power button to be physically released (so holding it doesn't
  // immediately wake the device again), then arms the wake source and sleeps.
  freeink::PowerManager::deepSleepUntilPowerButton();
#endif
#endif
}

bool HalPowerManager::canStandbyLightSleep(const HalGPIO& gpio) const {
#if FREEINK_DEVICE_READPICO
  // The power key is PMU-owned and has no GPIO, so the generic
  // powerPin/retention test below can never pass here. What this board has is a
  // LEVEL wake on the FCA9555 INT# (GPIO41) plus the sleep timer, and the
  // expander must have come up for that line to mean anything: without it the
  // INT# net is just a floating input and a wake could never be attributed.
  (void)gpio;
  return BoardReadPico::ready();
#else
  return gpio.isXteinkDevice() && BoardConfig::ACTIVE.input.power >= 0 && standbyRetention().pin >= 0;
#endif
}

HalPowerManager::LightSleepWakeReason HalPowerManager::lightSleepFor(const uint32_t seconds) const {
#if FREEINK_DEVICE_READPICO
  // Read Pico: no GPIO power key, no standby retention rail. The wake set is the
  // FCA9555 INT# (GPIO41) on the LOW level plus the timer, wired through the new
  // freeink::PowerManager light-sleep primitives. GPIO41 is NOT RTC-capable on
  // the S3, so it can only ever be a light-sleep source — never an ext1/deep-sleep
  // one (read-pico.md B9) — and the CST836U INT# (GPIO43) is deliberately NOT
  // armed: the reference firmware wakes on GPIO41 only, so a touch cannot wake
  // this board from light sleep. GPIO43 could technically be a light-sleep source
  // but nothing verifies that the CST836U holds INT# quiet while unread; leaving
  // it unarmed matches the verified behaviour instead of guessing.
  return lightSleepReadPico(seconds);
#else
  const int8_t powerPin = BoardConfig::ACTIVE.input.power;
  const StandbyRetention retention = standbyRetention();
  if (seconds == 0 || powerPin < 0 || retention.pin < 0) {
    LOG_ERR("PWR", "Invalid light-sleep request: seconds=%u powerPin=%d retentionPin=%d",
            static_cast<unsigned>(seconds), powerPin, retention.pin);
    return LightSleepWakeReason::Failed;
  }

  const bool activeHigh = BoardConfig::ACTIVE.input.powerActiveHigh;
  pinMode(powerPin, activeHigh ? INPUT_PULLDOWN : INPUT_PULLUP);
  if (digitalRead(powerPin) == (activeHigh ? HIGH : LOW)) {
    freeink::PowerManager::waitForPowerButtonRelease();
    return LightSleepWakeReason::PowerButton;
  }

  const gpio_num_t retentionPin = static_cast<gpio_num_t>(retention.pin);
  const auto cleanupLightSleep = [&] {
    esp_err_t cleanupError = gpio_wakeup_disable(static_cast<gpio_num_t>(powerPin));
    const auto keepFirstError = [&](const esp_err_t current) {
      if (cleanupError == ESP_OK && current != ESP_OK) cleanupError = current;
    };
    keepFirstError(gpio_set_intr_type(static_cast<gpio_num_t>(powerPin), GPIO_INTR_DISABLE));
    keepFirstError(esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO));
    keepFirstError(esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER));
    keepFirstError(gpio_sleep_sel_en(retentionPin));
    return cleanupError;
  };

  // ESP32-C3 isolates ordinary GPIOs in light sleep. Keep the X3 SD rail or
  // X4 battery latch actively driven instead of allowing GPIO13 to float.
  esp_err_t error = gpio_set_level(retentionPin, retention.activeLevel);
  if (error == ESP_OK) error = gpio_set_direction(retentionPin, GPIO_MODE_OUTPUT);
  if (error == ESP_OK) error = gpio_sleep_sel_dis(retentionPin);
  if (error == ESP_OK)
    error =
        gpio_wakeup_enable(static_cast<gpio_num_t>(powerPin), activeHigh ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL);
  if (error == ESP_OK) error = esp_sleep_enable_gpio_wakeup();
  if (error == ESP_OK) error = esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(seconds) * 1000000ULL);
  if (error != ESP_OK) {
    const esp_err_t cleanupError = cleanupLightSleep();
    LOG_ERR("PWR", "Failed to configure light sleep: %d", static_cast<int>(error));
    if (cleanupError != ESP_OK) LOG_ERR("PWR", "Failed to clean up light sleep: %d", static_cast<int>(cleanupError));
    return LightSleepWakeReason::Failed;
  }

  error = esp_light_sleep_start();
  const esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  const esp_err_t cleanupError = cleanupLightSleep();
  if (cause == ESP_SLEEP_WAKEUP_GPIO) freeink::PowerManager::waitForPowerButtonRelease();
  if (error != ESP_OK) {
    LOG_ERR("PWR", "Light sleep failed: %d", static_cast<int>(error));
    return LightSleepWakeReason::Failed;
  }
  if (cleanupError != ESP_OK) {
    LOG_ERR("PWR", "Failed to clean up light sleep: %d", static_cast<int>(cleanupError));
    return LightSleepWakeReason::Failed;
  }

  switch (cause) {
    case ESP_SLEEP_WAKEUP_TIMER:
      return LightSleepWakeReason::Timer;
    case ESP_SLEEP_WAKEUP_GPIO:
      return LightSleepWakeReason::PowerButton;
    default:
      LOG_ERR("PWR", "Unexpected light-sleep wake cause: %d", static_cast<int>(cause));
      return LightSleepWakeReason::Failed;
  }
#endif  // FREEINK_DEVICE_READPICO
}

#if FREEINK_DEVICE_PICCO
// ponytail: 30 s poll; the SGM41562 status is I2C-only, so USB unplug and
// charge progress are only seen when the timer fires.
static constexpr uint64_t USB_HOLD_POLL_US = 30ULL * 1000 * 1000;

bool HalPowerManager::holdWhileUsbPowered(HalGPIO& gpio, void (*onStatus)(bool charging, uint16_t percent)) const {
  if (!gpio.isUsbConnected()) return false;
  LOG_DBG("PWR", "USB power present, holding in light sleep");
  const auto powerPin = static_cast<gpio_num_t>(BoardConfig::ACTIVE.input.power);
  // The press that requested sleep may still be down; it must not end the hold.
  while (digitalRead(powerPin) == LOW) delay(10);  // Picco power button is active-low
  const BatteryMonitor battery;
  int lastCharging = -1;
  int lastPercent = -1;
  while (gpio.isUsbConnected()) {
    const bool charging = battery.isCharging();
    const uint16_t percent = getBatteryPercentage();
    if (static_cast<int>(charging) != lastCharging || percent != lastPercent) {
      lastCharging = charging;
      lastPercent = percent;
      onStatus(charging, percent);
    }
    esp_sleep_enable_timer_wakeup(USB_HOLD_POLL_US);
    gpio_wakeup_enable(powerPin, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    esp_light_sleep_start();
    gpio_wakeup_disable(powerPin);
    // gpio_wakeup_disable() keeps the LOW_LEVEL type, and a later pinMode() would
    // enable it as an interrupt that storms while the button is held.
    gpio_set_intr_type(powerPin, GPIO_INTR_DISABLE);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    if (digitalRead(powerPin) == LOW) return true;
  }
  return false;
}
#endif

uint16_t HalPowerManager::getBatteryPercentage() const {
#if FREEINK_DEVICE_WAVESHARE_EPAPER_397
  const unsigned long now = millis();
  if (_batteryLastPollMs != 0 && (now - _batteryLastPollMs) < BATTERY_POLL_MS) return _batteryCachedPercent;
  _batteryLastPollMs = now;
  uint16_t percent = 0;
  if (Waveshare397Power::readBatteryPercentage(percent)) _batteryCachedPercent = percent;
  return _batteryCachedPercent;
#endif

  static const BatteryMonitor battery;
  if (BoardConfig::ACTIVE.batteryGauge.gaugeAddr != 0) {
    const unsigned long now = millis();
    if (_batteryLastPollMs != 0 && (now - _batteryLastPollMs) < BATTERY_POLL_MS) {
      return _batteryCachedPercent;
    }

    _batteryLastPollMs = now;
    uint16_t percent = 0;
    if (!battery.readPercentageChecked(percent)) {
      return _batteryCachedPercent;
    }
    _batteryCachedPercent = percent;
    return _batteryCachedPercent;
  }

  // smooth the battery %.
  if (_batteryCachedPercent == 0) {
    _batteryCachedPercent = 10 * battery.readPercentage();
  } else {
    _batteryCachedPercent = (_batteryCachedPercent * 9 + battery.readPercentage() * 10) / 10;
  }
  return _batteryCachedPercent / 10;
}

HalPowerManager::Lock::Lock() {
  xSemaphoreTake(powerManager.modeMutex, portMAX_DELAY);
  // Current limitation: only one lock at a time
  if (powerManager.currentLockMode != None) {
    LOG_ERR("PWR", "Lock already held, ignore");
    valid = false;
  } else {
    powerManager.currentLockMode = NormalSpeed;
    valid = true;
  }
  xSemaphoreGive(powerManager.modeMutex);
  if (valid) {
    // Immediately restore normal CPU frequency if currently in low-power mode
    powerManager.setPowerSaving(false);
  }
}

HalPowerManager::Lock::~Lock() {
  xSemaphoreTake(powerManager.modeMutex, portMAX_DELAY);
  if (valid) {
    powerManager.currentLockMode = None;
  }
  xSemaphoreGive(powerManager.modeMutex);
}
