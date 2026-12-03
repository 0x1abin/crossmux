#include "ReaderBench.h"
#if defined(CROSSMUX_READER_BENCH) && CROSSMUX_READER_BENCH && defined(ENABLE_CHINESE_VERSION) && \
    FREEINK_DEVICE_METALIO_EINK4_PLUS
#include <Arduino.h>
#include <HalMemory.h>
#include <Logging.h>
#include <WeReadOnDemand.h>

#include <cstring>
#include <optional>

#include "CrossPointState.h"
#include "RecentBooksStore.h"
#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"

namespace readerbench {
namespace {
std::optional<WeReadOnDemand::State> original;
bool restoring = false;
bool restore() {
  if (!original) return false;
  WeReadStore::Session session;
  const bool ok = WeReadStore::loadSession(session) && session.valid() && !strcmp(session.vid, original->account) &&
                  WeReadOnDemand::saveState(*original);
  LOG_INF("BENCH", "RESTORED ok=%u", ok);
  return ok;
}
}  // namespace
void afterReaderExit() {
  if (!restoring) return;
  restoring = false;
  restore();
}
bool handle(const String& command) {
  if (!command.startsWith("BENCH ") || command.length() > 64) return false;
  const auto state = activityManager.readerBenchSnapshot();
  if (command == "BENCH STATE") {
    const auto heap = HalMemory::getInternalHeap();
    LOG_INF("BENCH",
            "STATE reader=%u ready=%u ondemand=%u page=%d total=%d chapter=%u count=%u prefetch=%d pending=%u "
            "building=%u partial=%u book=%08x heap=%u largest=%u",
            state.reader, state.ready, state.onDemand, state.page, state.total, state.chapter, state.count,
            state.prefetch, state.pending, state.building, state.partial, state.book,
            static_cast<unsigned>(heap.freeBytes), static_cast<unsigned>(heap.largestBlockBytes));
    return true;
  }
  bool ok = false;
  if (command == "BENCH OPEN") {
    std::string path = APP_STATE.openEpubPath;
    if (!WeReadOnDemand::isIdentityPath(path)) {
      for (const auto& book : RECENT_BOOKS.getBooks()) {
        if (WeReadOnDemand::isIdentityPath(book.path)) {
          path = book.path;
          break;
        }
      }
    }
    if (WeReadOnDemand::isIdentityPath(path)) {
      activityManager.goToReader(path);
      ok = activityManager.isSwitchPending();
    }
  } else if (command == "BENCH SAVE") {
    if (state.ready && state.onDemand) {
      RenderLock lock;
      WeReadOnDemand::State saved;
      if (WeReadOnDemand::loadState(APP_STATE.openEpubPath, saved)) {
        original = saved;
        ok = true;
      }
    }
  } else if (command == "BENCH RESTORE" && original) {
    const auto identity = WeReadOnDemand::identityPath(original->account, original->book.bookId);
    restoring = state.reader;
    if (state.reader || restore()) {
      activityManager.goToReader(identity);
      ok = activityManager.isSwitchPending();
    }
    if (!ok) restoring = false;
  } else if (state.ready && state.onDemand) {
    if (command == "BENCH NEXT_PAGE")
      ok = activityManager.remoteTurn(true, false);
    else if (command == "BENCH NEXT_CHAPTER")
      ok = activityManager.remoteTurn(true, true);
    else if (command == "BENCH PREV_CHAPTER")
      ok = activityManager.remoteTurn(false, true);
  }
  if (ok || state.pending ||
      (state.ready && state.onDemand &&
       (command == "BENCH NEXT_PAGE" || command == "BENCH NEXT_CHAPTER" || command == "BENCH PREV_CHAPTER")))
    activityManager.requestReaderIdleReset();
  LOG_INF("BENCH", "ACK command=%s ok=%u", command.c_str(), ok);
  return true;
}
}  // namespace readerbench
#endif
