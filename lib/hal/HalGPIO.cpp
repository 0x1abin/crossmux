#include <BoardConfig.h>
#if FREEINK_DEVICE_METALIO_EINK4
#include <MetalioEInk4Board.h>
#endif
#if FREEINK_DEVICE_READPICO
#include <BoardReadPico.h>
#endif
#if FREEINK_DEVICE_LILYGO
#include <BoardT5S3.h>
#endif
#include <BatteryMonitor.h>
#include <HalGPIO.h>
#include <HapticManager.h>
#include <Logging.h>
#include <PowerManager.h>
#include <Preferences.h>
#include <SPI.h>
#include <XteinkDetect.h>
#include <driver/gpio.h>
#include <esp_attr.h>
#include <esp_sleep.h>
#include <esp_system.h>

#include "Waveshare397Power.h"

#if FREEINK_DEVICE_MURPHY_M4
#include "MurphyM4BatchPreference.h"
#endif

#if FREEINK_DEVICE_WAVESHARE_EPAPER_397 || FREEINK_DEVICE_METALIO_EINK4
#include <soc/usb_serial_jtag_reg.h>
#endif

#if FREEINK_DEVICE_LILYGO
#include <BoardT5S3.h>
#endif

// Global HalGPIO instance
HalGPIO gpio;

#if FREEINK_DEVICE_METALIO_EINK4_PLUS
namespace {
constexpr uint32_t kStandbyWakeMagic = 0x4D345057;
RTC_NOINIT_ATTR uint32_t standbyWakeMarker;
bool resumedFromStandby = false;
}  // namespace
#endif

#if FREEINK_DEVICE_READPICO
// --- Read Pico input model ---------------------------------------------------
//
// The board has NO GPIO buttons. Navigation comes from the CST836U
// two-point touch panel plus three capacitive key zones in the strip of the
// touch panel BELOW the drawn image (raw y > 1300 vs display y <= 1215;
// centres x = 80/240/400, pitch 160 — BoardReadPicoPins.h, main/ui/ui_menu.h).
// The board support library owns that hit test
// (BoardReadPico::keyStripHook(), installed on InputManager's button hook by
// BoardReadPico::begin()) because the SDK seam can only express `1 << BTN_*`,
// and it maps the zones as:
//
//   KEY1 (x = 80)  -> BTN_UP       -> Button::Up / Button::PageBack
//   KEY2 (x = 240) -> BTN_BACK     -> Button::Back   (返回上一级 / go back)
//   KEY3 (x = 400) -> BTN_DOWN     -> Button::Down / Button::PageForward
//
// Why this mapping and not the reference firmware's (KEY1 = previous page,
// KEY2 = full GC16 redraw, KEY3 = menu)?
//   * The `1 << BTN_*` seam cannot express "redraw" or "menu" — those are not
//     buttons, and inventing a BTN_* index for them would leak a device action
//     into the shared logical-button space (golden rule #7).
//   * Emitting exactly the indices the X3/X4 side rocker already drives makes
//     the strip keys interchangeable with it at the logical layer, so every
//     existing one-gesture/one-action barrier applies unchanged (golden rule
//     #13): MappedInputManager's longPressFiredButtons/suppressedReleaseButtons
//     release consumption, and ActivityManager's mainTabEntryReleasePending
//     held-key gate, both key off these buttons.
//   * The middle zone used to be BTN_CONFIRM, mirroring the X4's front confirm.
//     It is BTN_BACK now: the same index the X3/X4 back key drives, and the same
//     "leave this level" role eego-a4's Back plays. Selection moved to the touch
//     panel — a centre-third tap opens the reader menu (ReaderUtils.h
//     isTouchMenuTap) and list rows are tapped directly — so the middle zone no
//     longer has to be Confirm, and Back was otherwise unreachable from the
//     hardware. Key2 reaches SETTINGS.frontButtonBack = FRONT_HW_BACK =
//     BTN_BACK with no remap, exactly as Key2-as-Confirm used to reach
//     frontButtonConfirm.
//
// Back is now reachable from three places on this board: the middle strip zone
// above, the left-edge swipe MappedInputManager::wasPressed(Button::Back)
// accepts for every board, and the reader header tap
// (MappedInputManager::wasHeaderTapBack, enabled for this board alongside
// eego-a4).
//
// The gesture is a LEVEL from the chip (a zone reports held while the finger is
// on it), so it rides InputManager's ordinary debounce/edge machinery exactly
// like a GPIO button: one press edge, one release edge, held time tracked by
// getHeldTime(). No HAL-side latch is layered on top — a second barrier here
// would suppress the release that MappedInputManager is already tracking.
static_assert(InputManager::BTN_UP == HalGPIO::BTN_UP && InputManager::BTN_CONFIRM == HalGPIO::BTN_CONFIRM &&
                  InputManager::BTN_DOWN == HalGPIO::BTN_DOWN,
              "Read Pico strip keys must use the same BTN_* indices HalGPIO re-exports");
static_assert(HalGPIO::BTN_UP != HalGPIO::BTN_CONFIRM && HalGPIO::BTN_CONFIRM != HalGPIO::BTN_DOWN,
              "Each Read Pico key zone must land on its own logical button");
#endif

namespace {
constexpr char HW_NAMESPACE[] = "cphw";
constexpr char NVS_KEY_DEV_OVERRIDE[] = "dev_ovr";  // 0=auto, 1=x4, 2=x3
constexpr char NVS_KEY_DEV_CACHED[] = "dev_det";    // 0=unknown, 1=x4, 2=x3
#if FREEINK_DEVICE_MURPHY_M4
constexpr char NVS_KEY_M4_BATCH[] = "m4_batch_v3";
#endif

#if FREEINK_DEVICE_WAVESHARE_EPAPER_397
uint8_t wavesharePowerButtonHook() {
  return Waveshare397Power::powerButtonPressed() ? static_cast<uint8_t>(1u << HalGPIO::BTN_POWER) : 0;
}
#endif

enum class NvsDeviceValue : uint8_t { Unknown = 0, X4 = 1, X3 = 2 };

uint8_t readNvsUChar(const char* key, const uint8_t defaultValue) {
  Preferences prefs;
  if (!prefs.begin(HW_NAMESPACE, true)) return defaultValue;
  const uint8_t value = prefs.getUChar(key, defaultValue);
  prefs.end();
  return value;
}

bool writeNvsUChar(const char* key, const uint8_t value) {
  Preferences prefs;
  if (!prefs.begin(HW_NAMESPACE, false)) return false;
  const bool written = prefs.putUChar(key, value) == sizeof(value);
  prefs.end();
  return written;
}

NvsDeviceValue readNvsDeviceValue(const char* key, NvsDeviceValue defaultValue) {
  const uint8_t raw = readNvsUChar(key, static_cast<uint8_t>(defaultValue));
  if (raw > static_cast<uint8_t>(NvsDeviceValue::X3)) {
    return defaultValue;
  }
  return static_cast<NvsDeviceValue>(raw);
}

void writeNvsDeviceValue(const char* key, NvsDeviceValue value) { writeNvsUChar(key, static_cast<uint8_t>(value)); }

HalGPIO::DeviceType nvsToDeviceType(NvsDeviceValue value) {
  return value == NvsDeviceValue::X3 ? HalGPIO::DeviceType::X3 : HalGPIO::DeviceType::X4;
}

HalGPIO::DeviceType detectDeviceTypeWithFingerprint() {
  // Explicit override for recovery/support:
  // 0 = auto, 1 = force X4, 2 = force X3
  const NvsDeviceValue overrideValue = readNvsDeviceValue(NVS_KEY_DEV_OVERRIDE, NvsDeviceValue::Unknown);
  if (overrideValue == NvsDeviceValue::X3 || overrideValue == NvsDeviceValue::X4) {
    LOG_INF("HW", "Device override active: %s", overrideValue == NvsDeviceValue::X3 ? "X3" : "X4");
    return nvsToDeviceType(overrideValue);
  }

  const NvsDeviceValue cachedValue = readNvsDeviceValue(NVS_KEY_DEV_CACHED, NvsDeviceValue::Unknown);
  if (cachedValue == NvsDeviceValue::X3 || cachedValue == NvsDeviceValue::X4) {
    LOG_INF("HW", "Using cached device type: %s", cachedValue == NvsDeviceValue::X3 ? "X3" : "X4");
    return nvsToDeviceType(cachedValue);
  }

  // No cache yet: use FreeInk's canonical two-pass X3 fingerprint and persist
  // only confirmed results. Inconclusive probes deliberately remain uncached.
  uint8_t score1 = 0;
  uint8_t score2 = 0;
  const freeink::XteinkVerdict verdict = freeink::detectXteinkVerdict(&score1, &score2);
  LOG_INF("HW", "Xteink probe scores: pass1=%u pass2=%u verdict=%u", score1, score2, static_cast<unsigned>(verdict));

  if (verdict == freeink::XteinkVerdict::X3Confirmed) {
    writeNvsDeviceValue(NVS_KEY_DEV_CACHED, NvsDeviceValue::X3);
    return HalGPIO::DeviceType::X3;
  }

  if (verdict == freeink::XteinkVerdict::X4Confirmed) {
    writeNvsDeviceValue(NVS_KEY_DEV_CACHED, NvsDeviceValue::X4);
    return HalGPIO::DeviceType::X4;
  }

  // Conservative fallback for first boot with inconclusive probes.
  return HalGPIO::DeviceType::X4;
}

#if FREEINK_DEVICE_MURPHY_M4
freeink::MurphyM4Batch loadMurphyM4Batch() {
  const uint8_t stored =
      readNvsUChar(NVS_KEY_M4_BATCH, MurphyM4BatchPreference::encode(freeink::MurphyM4Batch::Second));
  return MurphyM4BatchPreference::decode(stored);
}
#endif

}  // namespace

void HalGPIO::begin() {
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  resumedFromStandby = esp_reset_reason() == ESP_RST_SW && standbyWakeMarker == kStandbyWakeMagic;
  standbyWakeMarker = 0;
  if (resumedFromStandby) LOG_DBG("PWR", "Woke from Metalio Plus standby by power tap");
  if (!freeink::metalioplus::ensureBooted()) {
    LOG_ERR("HW", "Metalio Plus expander initialization failed");
  } else if (esp_reset_reason() == ESP_RST_DEEPSLEEP && !freeink::metalioplus::powerKeyHeld()) {
    // The expander shares INT with volume keys and the IMU.
    constexpr auto wakePin = freeink::metalioplus::EXPANDER_INT_GPIO;
    if (esp_sleep_is_valid_wakeup_gpio(wakePin) && freeink::metalioplus::prepareKeyWake()) {
      freeink::PowerManager::armWakeOnPins(1ULL << wakePin);
      freeink::PowerManager::deepSleep();
    }
    freeink::metalioplus::waitForPowerKeyThenRestart();
  }
#endif
#if FREEINK_MCU_C3
  _deviceType = detectDeviceTypeWithFingerprint();
  BoardConfig::selectDevice(deviceIsX3() ? BoardConfig::Board::XteinkX3 : BoardConfig::Board::XteinkX4);

  // Probe the controller before SPI owns the pins; OEM NVS is diagnostic only.
  // Preserve the X3 UC8279 sibling through setDisplayX3().
  freeink::applyXteinkDisplayController();
  if (deviceIsX3() && BoardConfig::ACTIVE.displayController == BoardConfig::DisplayController::UC8279) {
    BoardConfig::selectDevice(BoardConfig::Board::XteinkX3Uc8279);
  }

  SPI.begin(EPD_SCLK, SPI_MISO, EPD_MOSI, EPD_CS);

  if (deviceIsX4()) {
    pinMode(BAT_GPIO0, INPUT);
    pinMode(UART0_RXD, INPUT);
  }
#else
  _deviceType = DeviceType::X4;
#endif
#if FREEINK_DEVICE_READPICO
  // BOARD PHASE, before anything else on this board: shared I2C (SDA39/SCL40,
  // 400 kHz), the FCA9555 expander self-test + Port-0 configuration, the
  // MODE/TP_RST preload, the CST836U reset pulse, the CW32L010 PMU handshake and
  // the accelerometer identity probe. Everything downstream is gated by that
  // expander — P0.3 SY_EN and P0.4 VCOM_EN (EPD rails), P0.1 XOE, P0.7 touch
  // reset, P0.6 card detect — and a CST836U that went to its own deep sleep is
  // reachable only through the P0.7 pulse, so this has to run first
  // (read-pico.md 1.4/1.6). BoardReadPico::begin() also registers the
  // InputManager strip-key hook, the BatteryMonitor PMU hook and the Rtc PMU
  // time hooks, so battery/time/keys are only meaningful after it returns.
  //
  // A board that never answered is reported and the boot continues: the panel
  // stays dark, keys/touch are dead and the PMU reports no battery, but nothing
  // aborts. Do NOT call InputManager::setButtonHook() anywhere in this file for
  // this device — BoardReadPico::begin() owns that single hook slot for the
  // three capacitive key zones, and any later registration would replace it.
  if (!BoardReadPico::begin()) {
    LOG_ERR("HW", "Read Pico board bring-up failed: FCA9555 did not answer");
  }
  // INPUT PHASE is deferred to beginInput(), which src/main.cpp calls right after
  // the panel is up. The panel's power sequence (SY7636A writes + PGOOD polling)
  // owns the shared I2C bus while it runs, and the reference firmware also
  // initialises the EPD before the touch driver (read_pico_init.c: epd_init then
  // cst836u_init). Sequencing, not a hard electrical dependency: the CST836U is
  // always powered and its reset already ran above.
  return;
#endif
#if FREEINK_DEVICE_WAVESHARE_EPAPER_397
  InputManager::setButtonHook(wavesharePowerButtonHook);
#endif
#if FREEINK_DEVICE_MURPHY_M4
  _murphyM4Batch = loadMurphyM4Batch();
  LOG_INF("HW", "Murphy M4 batch %u selected", _murphyM4Batch == freeink::MurphyM4Batch::First ? 1U : 2U);
  inputMgr.setMurphyM4Batch(_murphyM4Batch);
#endif
#if FREEINK_DEVICE_METALIO_EINK4
  if (!freeink::metalio::ensureBooted()) LOG_ERR("HW", "Metalio power/expander initialization failed");
#endif
#if FREEINK_DEVICE_LILYGO
  BoardT5S3::begin();
  if (!BoardT5S3::pca9535Present()) LOG_ERR("HW", "LilyGo board bring-up failed: expander did not answer");
#endif
  inputMgr.begin();
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  if (!inputMgr.beginBufferedTouch()) LOG_ERR("GPIO", "Touch sampler unavailable; using main-loop polling");
#endif
  inputBegun = true;
}

void HalGPIO::beginInput() {
  // Idempotent: begin() already did it on every target that does not defer, and
  // main.cpp's post-display call plus the safety net in update() can both reach
  // this point on the target that does.
  if (inputBegun) return;
  inputBegun = true;
  LOG_INF("HW", "Starting input backends");
  inputMgr.begin();
#if FREEINK_DEVICE_LILYGO
  // T5S3 IO48 key sits behind the PCA9535 expander. Mirrors BoardT5S3::begin(), which also
  // re-inits I2C/SPI and is unsafe to call here. inputMgr.begin() has started Wire.
  if (BoardConfig::ACTIVE.board == BoardConfig::Board::LilyGoT5S3) {
    BoardT5S3::setPca9535PinMode(PCA9535_IO12_BUTTON, INPUT);
    InputManager::setButtonHook(
        []() -> uint8_t { return BoardT5S3::readButton() ? static_cast<uint8_t>(1U << InputManager::BTN_DOWN) : 0; });
  }
#endif
}

#if FREEINK_DEVICE_MURPHY_M4
bool HalGPIO::saveMurphyM4Batch(const freeink::MurphyM4Batch batch) {
  if (writeNvsUChar(NVS_KEY_M4_BATCH, MurphyM4BatchPreference::encode(batch))) return true;
  LOG_ERR("HW", "Failed to save Murphy M4 batch");
  return false;
}
#endif

void HalGPIO::update() {
#if FREEINK_DEVICE_READPICO
  // Safety net for the deferred INPUT PHASE (see begin()): a consumer that polls
  // input before the panel came up gets the touch backend started here rather
  // than silently reading nothing. Not an ordering bug worth aborting over — the
  // whole point of the deferral is an electrical preference, not a requirement.
  beginInput();
#endif
  inputMgr.update();
  const uint8_t pageButtons = inputMgr.capacitivePageButtonMask();
  capacitivePagePressed = (pageButtons & ~previousCapacitivePageButtons) != 0;
  previousCapacitivePageButtons = pageButtons;
  const bool connected = isUsbConnected();
  usbStateChanged = (connected != lastUsbConnected);
  lastUsbConnected = connected;
}

bool HalGPIO::wasUsbStateChanged() const { return usbStateChanged; }

bool HalGPIO::isPressed(uint8_t buttonIndex) const { return inputMgr.isPressed(buttonIndex); }

bool HalGPIO::wasPressed(uint8_t buttonIndex) const { return inputMgr.wasPressed(buttonIndex); }

uint8_t HalGPIO::physicalPressedMask() const { return inputMgr.physicalPressedMask(); }

bool HalGPIO::wasAnyPressed() const { return inputMgr.wasAnyPressed(); }

bool HalGPIO::wasReleased(uint8_t buttonIndex) const { return inputMgr.wasReleased(buttonIndex); }

bool HalGPIO::wasAnyReleased() const { return inputMgr.wasAnyReleased(); }

bool HalGPIO::rawInputActive() {
  if (inputMgr.isPowerButtonPhysicallyPressed()) return true;
#if FREEINK_DEVICE_LILYGO
  if (BoardConfig::ACTIVE.board == BoardConfig::Board::LilyGoT5S3 && BoardT5S3::readButton()) return true;
#endif
  InputManager::ButtonAdcSample g1{}, g2{};
  inputMgr.readButtonAdc(g1, g2);
  // The Xteink ladder idles at the ADC full-scale rail (~4095); every button band sits below 3900.
  constexpr int kIdleRailMin = 4000;
  return (g1.raw >= 0 && g1.raw < kIdleRailMin) || (g2.raw >= 0 && g2.raw < kIdleRailMin);
}

unsigned long HalGPIO::getHeldTime() const { return inputMgr.getHeldTime(); }

unsigned long HalGPIO::getPowerButtonHeldTime() const { return inputMgr.getPowerButtonHeldTime(); }

bool HalGPIO::hasTouch() const { return inputMgr.hasTouch(); }

bool HalGPIO::hasHomeKey() const { return BoardConfig::hasHomeKey(); }

bool HalGPIO::wasHomeKeyPressed() const { return inputMgr.wasHomeKeyPressed(); }

bool HalGPIO::wasHomeKeyTapped() const { return inputMgr.wasHomeKeyTapped(); }

bool HalGPIO::hasToggleSwitch() const { return inputMgr.hasToggleSwitch(); }

bool HalGPIO::isToggleSwitchOn() const { return inputMgr.isToggleSwitchOn(); }

bool HalGPIO::wasHomeKeyLongPressed() const { return inputMgr.wasHomeKeyLongPressed(); }

bool HalGPIO::wasTouchTap(float& nx, float& ny) const { return inputMgr.wasTouchTap(nx, ny); }

bool HalGPIO::wasTouchDown(float& nx, float& ny) const { return inputMgr.wasTouchPressedAt(nx, ny); }

bool HalGPIO::wasTouchReleased() const { return inputMgr.wasTouchReleased(); }

bool HalGPIO::isTouchTapCandidate(float& nx, float& ny, unsigned long& heldMs) const {
  return inputMgr.isTouchTapCandidate(nx, ny, heldMs);
}

bool HalGPIO::isTouchHeldAt(float& nx, float& ny) const { return inputMgr.isTouchHeldAt(nx, ny); }

bool HalGPIO::wasTouchLongPress(float& nx, float& ny) const { return inputMgr.wasTouchLongPress(nx, ny); }

void HalGPIO::suppressTouchContact() { inputMgr.suppressTouchContact(); }

unsigned long HalGPIO::lastTouchHeldMs() const { return inputMgr.lastTouchHeldMs(); }

bool HalGPIO::wasSwipe(float& nxStart, float& nyStart, float& nxEnd, float& nyEnd) const {
  return inputMgr.wasSwipe(nxStart, nyStart, nxEnd, nyEnd);
}

bool HalGPIO::wasTouchActivity() const { return inputMgr.wasTouchActivity(); }

void HalGPIO::clearTouchTapEvent() { inputMgr.clearTouchTapEvent(); }

void HalGPIO::prepareForDeepSleep() {
#if FREEINK_CAP_HAPTIC
  HapticManager::getInstance().end();
#endif
  if (!inputMgr.prepareForDeepSleep()) LOG_ERR("GPIO", "Failed to put touch controller to sleep");
}

bool HalGPIO::restoreTouchAfterDisplayReset() { return inputMgr.reinitializeTouchAfterSharedReset(); }

void HalGPIO::setSharedConfirmPowerShortPressEmitsPower(const bool enabled) {
  InputManager::setSharedConfirmPowerShortPressEmitsPower(enabled);
}

bool HalGPIO::hasEdgeSideButtons() const {
  return BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX3 ||
         BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX3Uc8279 ||
         BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX4Pro ||
         BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX4Classic;
}

bool HalGPIO::isXteinkDevice() const {
  return BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX3 ||
         BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX3Uc8279 ||
         BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX4;
}

bool HalGPIO::verifyPowerButtonWakeup() {
  // M5Paper v1.1: the classic ESP32's reset-to-setup() latency exceeds a normal
  // wheel click, so a click wake is always released before this samples and
  // verification would re-sleep on every wake. Its wheel has hard external
  // pull-ups, so the ghost-wake debounce this implements is not needed.
  if (BoardConfig::isPaperMono() || BoardConfig::isM5PaperV11() || BoardConfig::ACTIVE.input.power < 0) {
    return true;
  }

  constexpr unsigned long POWER_WAKE_STABILITY_MS = 10;
  const bool heldAtFirstSample = inputMgr.isPowerButtonPhysicallyPressed();
  const unsigned long sampleStart = millis();
  inputMgr.update();
  while (millis() - sampleStart < POWER_WAKE_STABILITY_MS || inputMgr.isDebouncePending()) {
    delay(1);
    inputMgr.update();
  }
  return heldAtFirstSample && inputMgr.isPowerButtonPhysicallyPressed();
}

#if FREEINK_DEVICE_WAVESHARE_EPAPER_397 || FREEINK_DEVICE_METALIO_EINK4
// Keep the last positive USB Serial/JTAG SOF result across nearby polls.
static bool usbHostSofActive() {
  static uint32_t lastFrame = 0;
  static unsigned long lastAdvanceMs = 0;
  static bool seeded = false;
  if (!seeded) {
    seeded = true;
    lastFrame = REG_READ(USB_SERIAL_JTAG_FRAM_NUM_REG);
    delay(3);  // A connected host advances the 1 kHz SOF counter within this window.
  }
  const uint32_t frame = REG_READ(USB_SERIAL_JTAG_FRAM_NUM_REG);
  if (frame != lastFrame) {
    lastFrame = frame;
    lastAdvanceMs = millis();
    return true;
  }
  return lastAdvanceMs != 0 && millis() - lastAdvanceMs < 1500;
}
#endif

bool HalGPIO::isUsbConnected() const {
#if FREEINK_DEVICE_WAVESHARE_EPAPER_397
  bool connected = false;
  if (Waveshare397Power::externalPowerConnected(connected)) return connected;
  return usbHostSofActive();
#endif
#if FREEINK_DEVICE_METALIO_EINK4
  static const BatteryMonitor powerSource;
  bool known = false;
  const bool connected = powerSource.isExternalPowerPresent(&known);
  if (known) return connected;
  if (usbHostSofActive()) return true;
#endif
  if (!deviceIsX3() && BoardConfig::ACTIVE.usbDetect >= 0) {
    return digitalRead(BoardConfig::ACTIVE.usbDetect) == HIGH;
  }
  // X3 uses GPIO20 for I2C, not USB detection. Boards without a digital
  // USB-detect line (e.g. Sticky, whose PWR_IN_VOLT is an analog
  // divider): infer external power from charging state instead. BatteryMonitor
  // picks the board's best source — charger IC status, gauge Current() sign, or
  // a /STAT pin — and reports false on boards with no battery telemetry at all.
  // A charger IC that reports its input rail (BQ25896, SGM41562, M5 PMIC)
  // answers directly; otherwise infer from charging state, where charge
  // termination at 100% reads as "not connected".
  static const BatteryMonitor battery;
  bool inputKnown = false;
  const bool present = battery.isExternalPowerPresent(&inputKnown);
  if (inputKnown) return present;
  return battery.isCharging();
}

bool HalGPIO::coldBootImpliesPowerButton() const {
  // Xteink-style power topology: the power button energizes the rail until
  // firmware latches it, so a no-USB POWERON can only be a still-held button
  // boot, and plugging USB into an off device should charge-sleep, not boot.
  // Everything else boots on any cold boot: boards with no USB detection at
  // all (M5Paper v1.1, PaperColor, Murphy, de-link) would misread USB and
  // post-flash boots as battery button boots, and STAT-only boards like the
  // EEGO A4 misread them the same way once the charger terminates at 100%
  // (STAT inactive reads as "no USB").
  // The Metalio sleeps powered off and only its button turns it back on.
  return isXteinkDevice() || BoardConfig::isPaperMono() || BoardConfig::isSticky() || BoardConfig::isMetalioEInk4() ||
         BoardConfig::isMetalioEInk4Plus();
}

HalGPIO::WakeupReason HalGPIO::getWakeupReason() const {
  const auto wakeupCause = esp_sleep_get_wakeup_cause();
  const auto resetReason = esp_reset_reason();

  const bool usbConnected = isUsbConnected();

  if (resetReason == ESP_RST_DEEPSLEEP &&
      (wakeupCause == ESP_SLEEP_WAKEUP_GPIO || wakeupCause == ESP_SLEEP_WAKEUP_EXT1)) {
    return WakeupReason::PowerButton;
  }
#if FREEINK_DEVICE_METALIO_EINK4_PLUS
  if (resumedFromStandby) return WakeupReason::PowerButton;
  if (wakeupCause == ESP_SLEEP_WAKEUP_UNDEFINED && resetReason == ESP_RST_POWERON) return WakeupReason::PowerButton;
#endif
  if (wakeupCause == ESP_SLEEP_WAKEUP_UNDEFINED && resetReason == ESP_RST_POWERON && !usbConnected &&
      coldBootImpliesPowerButton()) {
    return WakeupReason::PowerButton;
  }
  if (wakeupCause == ESP_SLEEP_WAKEUP_UNDEFINED && resetReason == ESP_RST_UNKNOWN && usbConnected) {
    return WakeupReason::AfterFlash;
  }
  if (wakeupCause == ESP_SLEEP_WAKEUP_UNDEFINED && resetReason == ESP_RST_POWERON && usbConnected) {
    return WakeupReason::AfterUSBPower;
  }
  return WakeupReason::Other;
}

#if FREEINK_DEVICE_METALIO_EINK4_PLUS
bool HalGPIO::isStandbyResume() const { return resumedFromStandby; }

void HalGPIO::restartFromStandby() const {
  standbyWakeMarker = kStandbyWakeMagic;
  esp_restart();
}

void HalGPIO::pauseStandbyTouch() { inputMgr.endBufferedTouch(); }

void HalGPIO::resumeStandbyTouch() {
  if (!inputMgr.beginBufferedTouch()) LOG_ERR("GPIO", "Touch sampler unavailable after standby");
  inputMgr.discardBufferedTouch();
}
#endif
