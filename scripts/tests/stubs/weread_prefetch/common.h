#pragma once
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
inline bool cacheHit = false, sessionValid = true, admission = true, lowHeap = false, allocateFail = false;
inline int wifiMode = 0, disconnects = 0, resets = 0, begins = 0;
inline std::atomic<bool> entered{false}, allowComplete{true};
inline unsigned long millis() {
  static std::atomic<unsigned long> t{0};
  return ++t;
}
#define LOG_ERR(...) ((void)0)
#define LOG_DBG(...) ((void)0)
#define LOG_INF(...) ((void)0)
namespace memory {
struct Free {
  void operator()(uint8_t* p) const { free(p); }
};
using ByteBuffer = std::unique_ptr<uint8_t, Free>;
inline ByteBuffer makePsramByteBufferNoThrow(size_t n) {
  return ByteBuffer{allocateFail ? nullptr : static_cast<uint8_t*>(calloc(1, n))};
}
}  // namespace memory
struct HalFile {};
namespace WeReadStore {
enum class ImagePolicy { Embed };
struct BookRecord {
  char bookId[64] = "book", title[64] = {}, author[64] = {};
};
using ShelfRecord = BookRecord;
struct Session {
  char vid[64] = "account";
  bool valid() const { return sessionValid; }
};
struct TocRecord {
  char chapterUid[64] = "next";
};
inline bool hasAcceptedDisclaimer() { return true; }
inline bool loadSession(Session&) { return true; }
inline bool openToc(const std::string&, HalFile&, uint32_t& n) {
  n = 3;
  return true;
}
inline bool readTocRecord(HalFile&, uint32_t, TocRecord&) { return true; }
inline bool looksLikeZip(const std::string&) { return true; }
}  // namespace WeReadStore
namespace WeReadOnDemand {
constexpr uint8_t kMaxGenerations = 16;
struct State {
  char account[64] = "account";
  WeReadStore::BookRecord book;
  char chapterUid[64] = "old";
  uint32_t chapterIndex = 0;
  uint8_t generation = 0;
  WeReadStore::ImagePolicy imagePolicy = WeReadStore::ImagePolicy::Embed;
};
inline std::string identityPath(const char*, const char*) { return "/book/state"; }
inline std::string windowPath(const State&, uint32_t) { return "/window"; }
inline bool loadWindow(const std::string&, State&) { return cacheHit; }
}  // namespace WeReadOnDemand
namespace SilentWifi {
enum class State { Idle, Connecting, Connected, Failed };
class Connection {
 public:
  State begin() { return State::Connected; }
  State poll() { return State::Connected; }
  void cancel() {}
};
}  // namespace SilentWifi
#define WIFI_MODE_NULL 0
#define WIFI_OFF 0
struct Wifi {
  int getMode() { return wifiMode; }
  void disconnect(bool = false) { ++disconnects; }
  void mode(int v) { wifiMode = v; }
};
inline Wifi WiFi;
inline void esp_wifi_deinit() {}
namespace NetworkStartup {
inline bool beginReadingStation(bool = false) {
  if (admission) wifiMode = 1;
  return admission;
}
}  // namespace NetworkStartup
enum class ClockSyncState { Idle, Failed };
struct Clock {
  bool hasValidTime() { return true; }
  bool requestSync() {
    assert(false);
    return false;
  }
  ClockSyncState syncState() { return ClockSyncState::Idle; }
};
inline Clock halClock;
struct HalMemory {
  struct HeapStats {
    size_t freeBytes, largestBlockBytes;
  };
  static HeapStats getInternalHeap() { return lowHeap ? HeapStats{100, 100} : HeapStats{100000, 100000}; }
};
using TaskHandle_t = std::thread*;
#define pdPASS 1
#define tskIDLE_PRIORITY 0
#define portMAX_DELAY 0xffffffff
inline thread_local bool parked = false;
inline void vTaskDelay(uint32_t n) {
  if (n == portMAX_DELAY) {
    parked = true;
    throw 1;
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(1));
}
inline int xTaskCreate(void (*fn)(void*), const char*, unsigned n, void* ctx, unsigned p, TaskHandle_t* out) {
  assert(n == 12288 && p == 0);
  *out = new std::thread([=] {
    try {
      fn(ctx);
    } catch (int) {
      assert(parked);
    }
  });
  return pdPASS;
}
inline void vTaskDelete(TaskHandle_t t) {
  t->join();
  delete t;
}
inline unsigned uxTaskGetStackHighWaterMark(void*) { return 4096; }
namespace WeReadClient {
struct DownloadOptions {
  enum class ChapterScope { SelectRange };
  bool onDemand = false, cachedTocOnly = false;
  ChapterScope chapterScope{};
  WeReadStore::ImagePolicy imagePolicy{};
};
class Operation {
  int step_ = 0;

 public:
  enum class Kind { Download };
  enum class Event { None, ChapterRangeReady, Complete, Failed, Cancelled };
  bool begin(Kind, WeReadStore::ShelfRecord*, DownloadOptions o) {
    assert(o.onDemand && o.cachedTocOnly);
    ++begins;
    entered = true;
    return true;
  }
  bool needsCoverConversionScratch() { return false; }
  Event step(void (*yield)(void*), void* c, bool (*cancel)(void*), void* x) {
    yield(c);
    if (cancel(x)) return Event::Cancelled;
    if (!allowComplete) return Event::None;
    return step_++ == 0 ? Event::ChapterRangeReady : Event::Complete;
  }
  bool readChapter(uint32_t, WeReadStore::TocRecord&) { return true; }
  bool setChapterRange(uint32_t a, uint32_t b) { return a == 1 && b == 1; }
  void cancel() {}
  void reset() { ++resets; }
};
}  // namespace WeReadClient
