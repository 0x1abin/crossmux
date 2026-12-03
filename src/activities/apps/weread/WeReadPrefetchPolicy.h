#pragma once
#include <cstdint>

// Bounds background prefetch retries. The next chapter is what the very first page
// turn needs, so eligibility alone decides when to start; only consecutive failures
// (Wi-Fi admission, TLS, or a stalled download) earn a backoff and, after two, stop
// the owner from powering the radio again for this reading session.
class WeReadPrefetchPolicy {
 public:
  bool due(uint32_t now, bool eligible) const {
    return eligible && attempts_ < 2 && (attempts_ == 0 || static_cast<uint32_t>(now - last_) >= 30000);
  }
  void failed(uint32_t now) {
    ++attempts_;
    last_ = now;
  }
  void succeeded() { attempts_ = 0; }
  void interrupted() { attempts_ = 0; }

 private:
  uint8_t attempts_ = 0;
  uint32_t last_ = 0;
};
