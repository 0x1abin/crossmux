#include "WeReadPrefetch.h"

#if defined(ENABLE_CHINESE_VERSION) && FREEINK_DEVICE_METALIO_EINK4_PLUS
#include <Arduino.h>
#include <HalClock.h>
#include <HalMemory.h>
#include <Logging.h>
#include <WeReadClient.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include <atomic>
#include <cstring>
#include <memory>

#include "NetworkStartup.h"

struct WeReadPrefetch::Job {
  WeReadClient::Operation operation;
  WeReadOnDemand::State book;
  std::atomic<bool> cancel{false};
  std::atomic<bool> done{false};
  State result = State::Failed;
};

bool WeReadPrefetch::start(const WeReadOnDemand::State& current, const uint32_t nextIndex, const bool explicitRequest) {
  stop();
  target_ = nextIndex;
  started_ = millis();
  state_ = State::Failed;
  WeReadStore::Session session;
  if (!WeReadStore::hasAcceptedDisclaimer() || !WeReadStore::loadSession(session) || !session.valid() ||
      !memchr(current.account, 0, sizeof(current.account)) || strcmp(session.vid, current.account) ||
      !memchr(current.book.bookId, 0, sizeof(current.book.bookId)) ||
      !memchr(current.book.title, 0, sizeof(current.book.title)) ||
      !memchr(current.book.author, 0, sizeof(current.book.author)))
    return false;
  const auto identity = WeReadOnDemand::identityPath(current.account, current.book.bookId);
  if (identity.empty()) return false;
  WeReadOnDemand::State lookup = current;
  {
    HalFile toc;
    uint32_t count = 0;
    WeReadStore::TocRecord chapter;
    if (!WeReadStore::openToc(identity.substr(0, identity.rfind('/')) + "/source/toc.bin", toc, count) ||
        nextIndex >= count || !WeReadStore::readTocRecord(toc, nextIndex, chapter) || !chapter.chapterUid[0] ||
        !memchr(chapter.chapterUid, 0, sizeof(chapter.chapterUid)))
      return false;
    memcpy(lookup.chapterUid, chapter.chapterUid, sizeof(lookup.chapterUid));
    lookup.chapterIndex = nextIndex;
  }
  for (uint8_t generation = 0; generation < WeReadOnDemand::kMaxGenerations; ++generation) {
    lookup.generation = generation;
    const auto path = WeReadOnDemand::windowPath(lookup, nextIndex);
    WeReadOnDemand::State cached;
    if (!path.empty() && WeReadOnDemand::loadWindow(path, cached) && WeReadStore::looksLikeZip(path)) {
      state_ = State::Ready;
      return true;
    }
  }
  // Operation's fixed HTTP buffers and state exceed a safe main-task stack budget.
  // PSRAM-only allocation leaves internal SRAM for Wi-Fi/TLS and the bounded task stack.
  storage_ = memory::makePsramByteBufferNoThrow(sizeof(Job));
  if (!storage_) {
    LOG_ERR("WR_PREFETCH", "OOM: job");
    state_ = State::Deferred;
    return false;
  }
  job_ = std::construct_at(reinterpret_cast<Job*>(storage_.get()));
  job_->book = lookup;
  const bool wasOff = WiFi.getMode() == WIFI_MODE_NULL;
  if (!NetworkStartup::beginReadingStation(explicitRequest)) {
    finish(State::Deferred);
    return false;
  }
  networkOwned_ = wasOff;
  clockRequested_ = false;
  state_ = State::Connecting;
  connection_.begin();
  return true;
}

void WeReadPrefetch::poll() {
  if (state_ == State::Downloading) {
    if (job_->done.load(std::memory_order_acquire)) finish(job_->result);
    return;
  }
  if (state_ != State::Connecting) return;
  const auto connection = connection_.poll();
  if (connection != SilentWifi::State::Connected) {
    if (connection != SilentWifi::State::Connecting) finish(State::Deferred);
    return;
  }
  if (!halClock.hasValidTime()) {
    if (!clockRequested_) {
      clockRequested_ = true;
      clockStarted_ = millis();
      if (!halClock.requestSync()) finish(State::Deferred);
    } else if (halClock.syncState() == ClockSyncState::Failed || millis() - clockStarted_ >= 15000) {
      finish(State::Deferred);
    }
    return;
  }
  const auto heap = HalMemory::getInternalHeap();
  // Post-radio budget: the worker's 12 KiB stack plus a TLS handshake that the foreground
  // path only completes with ~56 KiB free. Below that the attempt stalls until the socket
  // timeout (tens of seconds) instead of failing, and the reader waits on it; defer instead
  // so the caller falls back to the foreground owner immediately.
  if (heap.freeBytes < 56 * 1024 || heap.largestBlockBytes < 24 * 1024) {
    LOG_INF("WR_PREFETCH", "deferred: free=%u largest=%u", static_cast<unsigned>(heap.freeBytes),
            static_cast<unsigned>(heap.largestBlockBytes));
    finish(State::Deferred);
    return;
  }
  if (xTaskCreate(run, "wr-prefetch", 12 * 1024, job_, tskIDLE_PRIORITY, &task_) != pdPASS) {
    LOG_ERR("WR_PREFETCH", "OOM: task");
    finish(State::Deferred);
    return;
  }
  state_ = State::Downloading;
}

void WeReadPrefetch::run(void* context) {
  auto& job = *static_cast<Job*>(context);
  const auto started = millis();
  WeReadStore::ShelfRecord shelf;
  memcpy(shelf.bookId, job.book.book.bookId, sizeof(shelf.bookId));
  memcpy(shelf.title, job.book.book.title, sizeof(shelf.title));
  memcpy(shelf.author, job.book.book.author, sizeof(shelf.author));
  WeReadClient::DownloadOptions options;
  options.onDemand = true;
  options.cachedTocOnly = true;
  options.chapterScope = WeReadClient::DownloadOptions::ChapterScope::SelectRange;
  options.imagePolicy = job.book.imagePolicy;
  const auto cancelled = [](void* ptr) { return static_cast<Job*>(ptr)->cancel.load(std::memory_order_relaxed); };
  const auto yield = [](void*) { vTaskDelay(1); };
  WeReadStore::Session session;
  const bool accountValid = WeReadStore::loadSession(session) && session.valid() &&
                            !strncmp(session.vid, job.book.account, sizeof(session.vid));
  if (accountValid && job.operation.begin(WeReadClient::Operation::Kind::Download, &shelf, options)) {
    while (!job.cancel.load(std::memory_order_relaxed)) {
      if (job.operation.needsCoverConversionScratch()) break;
      const auto event = job.operation.step(yield, &job, cancelled, &job);
      if (event == WeReadClient::Operation::Event::ChapterRangeReady) {
        WeReadStore::TocRecord chapter;
        if (!job.operation.readChapter(job.book.chapterIndex, chapter) ||
            strncmp(chapter.chapterUid, job.book.chapterUid, sizeof(chapter.chapterUid)) ||
            !job.operation.setChapterRange(job.book.chapterIndex, job.book.chapterIndex))
          break;
      } else if (event == WeReadClient::Operation::Event::Complete) {
        job.result = State::Ready;
        break;
      } else if (event == WeReadClient::Operation::Event::Failed ||
                 event == WeReadClient::Operation::Event::Cancelled) {
        break;
      }
      vTaskDelay(1);
    }
  }
  if (job.cancel.load(std::memory_order_relaxed)) {
    job.operation.cancel();
    job.operation.step(yield, &job, cancelled, &job);
    job.result = State::Cancelled;
  }
  job.operation.reset();  // Close every SD/TLS owner before publishing completion.
  const auto heap = HalMemory::getInternalHeap();
  LOG_DBG("WR_PREFETCH", "done phase=%u elapsed=%lu stack=%u free=%u", static_cast<unsigned>(job.result),
          static_cast<unsigned long>(millis() - started), static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)),
          static_cast<unsigned>(heap.freeBytes));
  job.done.store(true, std::memory_order_release);
  // Owner deletes only after done. Never self-delete while owning job storage.
  for (;;) vTaskDelay(portMAX_DELAY);
}

void WeReadPrefetch::releaseJob() {
  if (task_) {
    while (!job_->done.load(std::memory_order_acquire)) vTaskDelay(1);
    vTaskDelete(task_);
    task_ = nullptr;
  }
  if (job_) {
    std::destroy_at(job_);
    job_ = nullptr;
    storage_.reset();
  }
}

void WeReadPrefetch::closeNetwork() {
  connection_.cancel();
  if (networkOwned_ && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    WiFi.mode(WIFI_OFF);
    esp_wifi_deinit();
  }
  networkOwned_ = false;
}

void WeReadPrefetch::finish(const State result) {
  releaseJob();
  closeNetwork();
  state_ = result;
  LOG_DBG("WR_PREFETCH", "finish phase=%u elapsed=%lu", static_cast<unsigned>(result),
          static_cast<unsigned long>(millis() - started_));
}

void WeReadPrefetch::stop() {
  const bool active = busy();
  if (job_) job_->cancel.store(true, std::memory_order_relaxed);
  releaseJob();
  closeNetwork();
  if (active) state_ = State::Cancelled;
}
#endif
