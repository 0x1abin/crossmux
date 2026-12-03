#pragma once
#if defined(CROSSMUX_READER_BENCH) && CROSSMUX_READER_BENCH && defined(ENABLE_CHINESE_VERSION) && \
    FREEINK_DEVICE_METALIO_EINK4_PLUS
#include <cstdint>
class String;
namespace readerbench {
struct Snapshot {
  bool reader = false, ready = false, onDemand = false, building = false, partial = false, pending = false;
  int page = 0, total = 0, prefetch = -1;
  uint32_t chapter = UINT32_MAX, count = 0, book = 0;
};
bool handle(const String& command);
void afterReaderExit();
}  // namespace readerbench
#endif
