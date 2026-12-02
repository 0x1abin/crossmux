"""Exercise the TrustedTime floor repair against a deterministic fake clock."""

from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]

STUBS = {
    "Arduino.h": r'''
#pragma once
#include <cstdlib>
#include <ctime>
#include <sys/time.h>
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(lock) ((void)(lock))
#define portEXIT_CRITICAL(lock) ((void)(lock))
inline bool enabled = false;
inline bool completed = true;
inline int configurations = 0;
inline unsigned long ticks = 0;
inline unsigned long millis() { return ticks; }
inline void delay(unsigned long ms) { ticks += ms; }
inline void configTzTime(const char* tz, const char*) {
  enabled = true;
  ++configurations;
  setenv("TZ", tz, 1);
  tzset();
}
''',
    "Preferences.h": r'''
#pragma once
#include <cstdint>
inline int64_t storedFloor = 0;
struct Preferences {
  bool begin(const char*, bool) { return true; }
  int64_t getLong64(const char*, int64_t value) { return value ? value : storedFloor; }
  void putLong64(const char*, int64_t v) { storedFloor = v; }
  void end() {}
};
''',
    "Logging.h": '#pragma once\n#define LOG_DBG(...) ((void)0)\n',
    "esp_sntp.h": r'''
#pragma once
#include <Arduino.h>
constexpr int SNTP_SYNC_STATUS_COMPLETED = 1;
inline bool esp_sntp_enabled() { return enabled; }
inline int sntp_get_sync_status() { return completed ? SNTP_SYNC_STATUS_COMPLETED : 0; }
inline void sntp_set_time_sync_notification_cb(void (*)(timeval*)) {}
''',
}

CHECK = r'''
#include <TrustedTime.h>
#include <Arduino.h>
#include <Preferences.h>
#include <cassert>
#include <cstring>
#include <ctime>
#include <sys/time.h>

// Deterministic clock: the production code calls time() and settimeofday(),
// which must not touch the CI host clock and must be controllable per case.
static time_t fakeNow = 0;
static int setCalls = 0;
static time_t lastSet = 0;

extern "C" time_t time(time_t* out) noexcept {
  if (out) *out = fakeNow;
  return fakeNow;
}

extern "C" int settimeofday(const struct timeval* tv, const struct timezone*) noexcept {
  ++setCalls;
  if (tv) {
    lastSet = tv->tv_sec;
    fakeNow = tv->tv_sec;
  }
  return 0;
}

int main(int argc, char** argv) {
  assert(argc == 2);
  struct timespec ts{};
  assert(clock_gettime(CLOCK_REALTIME, &ts) == 0);
  fakeNow = ts.tv_sec;
  const int64_t live = static_cast<int64_t>(fakeNow);
  assert(live >= 1735689600LL && live <= 4102444800LL);
  const char* test = argv[1];

  if (std::strcmp(test, "poisoned_pair") == 0) {
    // floor agrees with the persisted system clock, but the RTC is behind:
    // this is the fingerprint of a raise-only floor written after a wrong
    // clock jump. The RTC must win and the floor must be rewritten.
    storedFloor = live + 120;
    setCalls = 0;
    trustedtime::adopt(live - 600);
    assert(storedFloor == live - 600);
    assert(setCalls == 1 && lastSet == live - 600);
    return 0;
  }

  if (std::strcmp(test, "lagging_rtc_valid_clock") == 0) {
    // The system clock agrees with the RTC, and both are behind the floor.
    // This is a lagging RTC, not a poisoned pair; the floor must survive.
    storedFloor = live + 3600;
    setCalls = 0;
    trustedtime::adopt(live);
    assert(storedFloor == live + 3600);
    setCalls = 0;
    trustedtime::init();
    assert(setCalls == 0);
    assert(trustedtime::trustedNow() == live + 3600);
    return 0;
  }

  if (std::strcmp(test, "cold_boot_lagging_rtc") == 0) {
    // Power-on loses the system clock while the RTC and floor survive. A
    // lagging RTC alone must not lower the anti-rollback floor.
    storedFloor = live + 3600;
    fakeNow = 0;
    setCalls = 0;
    trustedtime::adopt(live);
    assert(storedFloor == live + 3600);
    trustedtime::init();
    assert(storedFloor == live + 3600);
    assert(trustedtime::trustedNow() == live + 3600);
    return 0;
  }

  if (std::strcmp(test, "init_valid_clock_behind_floor") == 0) {
    // A valid clock that is behind the floor must not be pulled forward.
    storedFloor = live + 3600;
    fakeNow = live;
    setCalls = 0;
    trustedtime::init();
    assert(setCalls == 0);
    return 0;
  }

  if (std::strcmp(test, "init_invalid_clock_restores_floor") == 0) {
    // A device with no valid RTC/clock still gets the floor as its clock.
    storedFloor = live;
    fakeNow = 0;
    setCalls = 0;
    trustedtime::init();
    assert(setCalls == 1 && lastSet == live);
    return 0;
  }

  assert(false && "unknown test case");
  return 1;
}
'''


if __name__ == "__main__":
    cases = [
        "poisoned_pair",
        "lagging_rtc_valid_clock",
        "cold_boot_lagging_rtc",
        "init_valid_clock_behind_floor",
        "init_invalid_clock_restores_floor",
    ]
    with tempfile.TemporaryDirectory(prefix="trusted-time-floor-") as directory:
        work = Path(directory)
        for name, content in STUBS.items():
            (work / name).write_text(content)
        (work / "check.cpp").write_text(CHECK)
        subprocess.run([
            "c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-DARDUINO_ARCH_ESP32",
            f"-I{work}", f"-I{ROOT / 'lib/TrustedTime'}",
            str(ROOT / "lib/TrustedTime/TrustedTime.cpp"), str(work / "check.cpp"),
            "-o", str(work / "check"),
        ], check=True)
        for case in cases:
            subprocess.run([str(work / "check"), case], check=True)
    print("TrustedTime future-floor repair checks passed")
