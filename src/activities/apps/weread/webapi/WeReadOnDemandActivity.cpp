#include "WeReadOnDemandActivity.h"

#if defined(ENABLE_CHINESE_VERSION) && FREEINK_DEVICE_METALIO_EINK4_PLUS
#include <FontCacheManager.h>
#include <I18n.h>
#include <Memory.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include <climits>
#include <cstring>
#include <optional>

#include "NetworkStartup.h"
#include "activities/reader/ReaderActivity.h"
#include "components/SubpageLayout.h"
#include "components/UITheme.h"
#include "fontIds.h"

WeReadOnDemandActivity::WeReadOnDemandActivity(GfxRenderer& renderer, MappedInputManager& input,
                                               const WeReadStore::BookRecord& book,
                                               const WeReadStore::ImagePolicy policy)
    : Activity("WeReadOnDemand", renderer, input) {
  book_.book = book;
  book_.imagePolicy = policy;
}

WeReadOnDemandActivity::WeReadOnDemandActivity(GfxRenderer& renderer, MappedInputManager& input, std::string identity,
                                               const uint32_t chapter, const bool lastPage)
    : Activity("WeReadOnDemand", renderer, input),
      identity_(std::move(identity)),
      target_(chapter),
      lastPage_(lastPage) {}

void WeReadOnDemandActivity::onEnter() {
  Activity::onEnter();
  // A cached transition replaces this owner before it ever draws a loading screen.
  if (!initialize()) {
    requestUpdate();
    return;
  }
  if (!openCached()) connect();
}

void WeReadOnDemandActivity::onExit() {
  silentWifi_.cancel();
  operation_.reset();
  if (networkOwned_ && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    WiFi.mode(WIFI_OFF);
    esp_wifi_deinit();
  }
  Activity::onExit();
}

bool WeReadOnDemandActivity::preventAutoSleep() { return phase_ != Phase::Failed && phase_ != Phase::Opening; }

void WeReadOnDemandActivity::fail(const WeReadClient::Error error) {
  operation_.reset();
  error_.store(error);
  phase_.store(Phase::Failed);
  requestUpdate();
}

bool WeReadOnDemandActivity::initialize() {
  WeReadStore::Session session;
  if (!WeReadStore::hasAcceptedDisclaimer() || !WeReadStore::loadSession(session) || !session.valid()) {
    fail(WeReadClient::Error::SessionExpired);
    return false;
  }
  if (!identity_.empty()) {
    if (!WeReadOnDemand::loadState(identity_, book_)) {
      fail(WeReadClient::Error::SdCard);
      return false;
    }
  } else {
    memcpy(book_.account, session.vid, sizeof(book_.account));
    identity_ = WeReadOnDemand::identityPath(book_.account, book_.book.bookId);
    if (identity_.empty()) {
      fail(WeReadClient::Error::Protocol);
      return false;
    }
    WeReadOnDemand::State saved;
    const auto requestedPolicy = book_.imagePolicy;
    if (WeReadOnDemand::loadState(identity_, saved)) book_ = saved;
    book_.imagePolicy = requestedPolicy;
  }
  if (strcmp(book_.account, session.vid) != 0) {
    fail(WeReadClient::Error::SessionExpired);
    return false;
  }
  targetUid_[0] = '\0';
  const bool resumeRequest = target_ == UINT32_MAX;
  if (resumeRequest) target_ = book_.chapterIndex;
  // Only the resume sentinel refers to the immutable package's old index.
  // Explicit indices always refer to the current source TOC, even when equal to that old index.
  if (resumeRequest && book_.chapterUid[0]) {
    memcpy(targetUid_, book_.chapterUid, sizeof(targetUid_));
  } else {
    HalFile toc;
    uint32_t count = 0;
    WeReadStore::TocRecord chapter;
    const auto path = identity_.substr(0, identity_.rfind('/')) + "/source/toc.bin";
    if (WeReadStore::openToc(path, toc, count) && target_ < count && WeReadStore::readTocRecord(toc, target_, chapter))
      memcpy(targetUid_, chapter.chapterUid, sizeof(targetUid_));
  }
  if (!resumeRequest && (!targetUid_[0] || !memchr(targetUid_, 0, sizeof(targetUid_)))) {
    fail(WeReadClient::Error::SdCard);
    return false;
  }
  initialized_ = true;
  return true;
}

bool WeReadOnDemandActivity::openCached(const std::string& preferred) {
  WeReadOnDemand::State lookup = book_, window;
  memcpy(lookup.chapterUid, targetUid_, sizeof(lookup.chapterUid));
  std::string path;
  const auto tryGeneration = [&](const uint8_t generation) {
    lookup.generation = generation;
    const auto candidate = WeReadOnDemand::windowPath(lookup, target_);
    if (candidate.empty() || !WeReadOnDemand::loadWindow(candidate, window) || !WeReadStore::looksLikeZip(candidate))
      return false;
    path = candidate;
    return true;
  };
  if (!preferred.empty()) {
    WeReadOnDemand::State completed;
    if (!WeReadOnDemand::loadWindow(preferred, completed) || !tryGeneration(completed.generation) || path != preferred)
      return false;
  } else if (target_ == book_.chapterIndex && !strcmp(targetUid_, book_.chapterUid) &&
             tryGeneration(book_.generation)) {
    // Resume the committed pointer, not a newer sidecar whose launcher commit failed.
  } else {
    for (int generation = WeReadOnDemand::kMaxGenerations - 1; generation >= 0; --generation) {
      if (tryGeneration(static_cast<uint8_t>(generation))) break;
    }
  }
  if (path.empty()) return false;
  if (window.chapterIndex == book_.chapterIndex && !strcmp(window.chapterUid, book_.chapterUid)) {
    window.offset = book_.offset;
    window.offsetBasis = book_.offsetBasis;
  }
  if (lastPage_) {
    window.offset = UINT32_MAX;  // One-shot last-page request; replaced by a committed visible offset.
    window.offsetBasis = 1;
  }
  WeReadOnDemand::State committed;
  const bool alreadyCommitted =
      WeReadOnDemand::loadState(identity_, committed) && committed.chapterIndex == window.chapterIndex &&
      committed.generation == window.generation && committed.imagePolicy == window.imagePolicy &&
      !strcmp(committed.chapterUid, window.chapterUid) && committed.offset == window.offset &&
      committed.offsetBasis == window.offsetBasis;
  if (!alreadyCommitted && !WeReadOnDemand::saveState(window)) {
    fail(WeReadClient::Error::SdCard);
    return true;
  }
  operation_.reset();
  auto reader = ReaderActivity::create(renderer, mappedInput, path, false);
  if (!reader) {
    fail(WeReadClient::Error::OutOfMemory);
    return true;
  }
  phase_.store(Phase::Opening);
  activityManager.requestReaderIdleReset();
  activityManager.replaceActivity(std::move(reader));
  return true;
}

void WeReadOnDemandActivity::connect() {
  phase_.store(Phase::Connecting);
  requestUpdateAndWait();
  if (WiFi.status() == WL_CONNECTED) {
    phase_.store(Phase::StartingDownload);
    return;
  }
  const bool wasOff = WiFi.getMode() == WIFI_MODE_NULL;
  if (!NetworkStartup::setMode(renderer, WIFI_STA)) {
    fail(WeReadClient::Error::Network);
    return;
  }
  networkOwned_ = wasOff;
  const auto state = silentWifi_.begin();
  if (state == SilentWifi::State::Connected)
    phase_.store(Phase::StartingDownload);
  else if (state != SilentWifi::State::Connecting)
    fail(WeReadClient::Error::Network);
}

void WeReadOnDemandActivity::startDownload() {
  WeReadStore::Session session;
  if (!WeReadStore::loadSession(session) || !session.valid() || strcmp(session.vid, book_.account)) {
    fail(WeReadClient::Error::SessionExpired);
    return;
  }
  WeReadStore::ShelfRecord shelf;
  memcpy(shelf.bookId, book_.book.bookId, sizeof(shelf.bookId));
  memcpy(shelf.title, book_.book.title, sizeof(shelf.title));
  memcpy(shelf.author, book_.book.author, sizeof(shelf.author));
  WeReadClient::DownloadOptions options;
  options.onDemand = true;
  options.chapterScope = WeReadClient::DownloadOptions::ChapterScope::SelectRange;
  options.imagePolicy = book_.imagePolicy;
  if (!operation_.begin(WeReadClient::Operation::Kind::Download, &shelf, options)) {
    fail(operation_.error());
    return;
  }
  phase_.store(Phase::Downloading);
  requestUpdate();
}

bool WeReadOnDemandActivity::cancelled() {
  if (millis() - lastCancelPoll_ < 10) return false;
  lastCancelPoll_ = millis();
  mappedInput.update(true);
  return mappedInput.wasReleased(MappedInputManager::Button::Back) || mappedInput.wasHomeGesture();
}

void WeReadOnDemandActivity::leave() {
  operation_.reset();
  // A failed/cancelled load must leave the previous resume record untouched.
  WeReadOnDemand::State saved;
  WeReadStore::Session session;
  WeReadOnDemand::State window;
  if (WeReadOnDemand::loadState(identity_, saved) && WeReadStore::loadSession(session) && session.valid() &&
      !strcmp(saved.account, session.vid) &&
      WeReadOnDemand::loadWindow(WeReadOnDemand::windowPath(saved, saved.chapterIndex), window) &&
      WeReadStore::looksLikeZip(WeReadOnDemand::windowPath(saved, saved.chapterIndex))) {
    activityManager.requestReaderIdleReset();
    activityManager.goToReader(WeReadOnDemand::windowPath(saved, saved.chapterIndex));
  } else {
    activityManager.goToWeRead();
  }
}

void WeReadOnDemandActivity::loop() {
  int touchX = 0, touchY = 0;
  const bool held = mappedInput.isPressed(MappedInputManager::Button::Back) ||
                    mappedInput.isPressed(MappedInputManager::Button::Confirm) ||
                    mappedInput.isPressed(MappedInputManager::Button::NavNext) ||
                    mappedInput.isPressed(MappedInputManager::Button::NavPrevious) ||
                    mappedInput.isScreenTouchHeld(touchX, touchY);
  if (inputPending_ && !held) inputPending_ = false;
  switch (phase_.load()) {
    case Phase::Start:
      if (!initialized_ && !initialize()) return;
      if (!openCached()) connect();
      return;
    case Phase::Connecting: {
      if (!inputPending_ && mappedInput.wasReleased(MappedInputManager::Button::Back)) {
        silentWifi_.cancel();
        leave();
        return;
      }
      const auto state = silentWifi_.poll();
      if (state == SilentWifi::State::Connected)
        phase_.store(Phase::StartingDownload);
      else if (state != SilentWifi::State::Connecting)
        fail(WeReadClient::Error::Network);
      return;
    }
    case Phase::Opening:
      return;
    case Phase::StartingDownload:
      startDownload();
      return;
    case Phase::Failed: {
      if (inputPending_) return;
      int x, y;
      if (mappedInput.wasReleased(MappedInputManager::Button::Back))
        leave();
      else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) || mappedInput.wasScreenTapped(x, y)) {
        if (error_ == WeReadClient::Error::SessionExpired || error_ == WeReadClient::Error::WholeBookOnly) {
          activityManager.goToWeRead();
        } else {
          phase_.store(Phase::Start);
          inputPending_ = true;
          requestUpdate();
        }
      }
      return;
    }
    case Phase::Downloading:
      break;
  }
  WeReadClient::Operation::Event event;
  {
    // Protocol steps can block. Keep renderer and TLS work serialized, as in the existing downloader.
    RenderLock lock(*this);
    if (auto* fonts = renderer.getFontCacheManager()) fonts->clearCache();
    std::optional<GfxRenderer::FrameBufferLoan> scratch;
    if (operation_.needsCoverConversionScratch()) scratch.emplace(renderer);
    event = operation_.step(
        nullptr, nullptr, [](void* ctx) { return static_cast<WeReadOnDemandActivity*>(ctx)->cancelled(); }, this);
  }
  switch (event) {
    case WeReadClient::Operation::Event::ChapterRangeReady: {
      if (operation_.chapterCount() > INT_MAX) {
        fail(WeReadClient::Error::Protocol);
        return;
      }
      if (targetUid_[0]) {
        bool found = false;
        WeReadStore::TocRecord chapter;
        for (uint32_t i = 0; i < operation_.chapterCount(); ++i) {
          if (!operation_.readChapter(i, chapter)) {
            fail(WeReadClient::Error::SdCard);
            return;
          }
          if (!strncmp(targetUid_, chapter.chapterUid, sizeof(targetUid_))) {
            target_ = i;
            if (!strncmp(book_.chapterUid, targetUid_, sizeof(targetUid_))) book_.chapterIndex = i;
            found = true;
            break;
          }
        }
        if (!found) {
          fail(WeReadClient::Error::Protocol);
          return;
        }
      }
      if (target_ >= operation_.chapterCount()) {
        fail(WeReadClient::Error::Protocol);
        return;
      }
      WeReadStore::TocRecord selected;
      if (!operation_.readChapter(target_, selected)) {
        fail(WeReadClient::Error::SdCard);
        return;
      }
      memcpy(targetUid_, selected.chapterUid, sizeof(targetUid_));
      if (!operation_.setChapterRange(target_, target_)) fail(WeReadClient::Error::Protocol);
      requestUpdate();
      return;
    }
    case WeReadClient::Operation::Event::Complete:
      if (!openCached(operation_.finalPath())) fail(WeReadClient::Error::Integrity);
      return;
    case WeReadClient::Operation::Event::Cancelled:
      leave();
      return;
    case WeReadClient::Operation::Event::Failed:
      fail(operation_.error());
      return;
    case WeReadClient::Operation::Event::ChapterComplete:
      requestUpdate();
      return;
    default:
      return;
  }
}

void WeReadOnDemandActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  GUI.drawHeaderWithStyle(renderer, SubpageLayout::headerRect(safe, metrics), tr(STR_WEREAD_ONLINE_READING), nullptr,
                          true, true);
  const auto content = SubpageLayout::contentRect(safe, metrics);
  const char* message = tr(STR_WEREAD_CACHING_CHAPTERS);
  if (phase_ == Phase::Connecting) message = tr(STR_WEREAD_LOADING);
  if (phase_ == Phase::Failed) {
    switch (error_.load()) {
      case WeReadClient::Error::SessionExpired:
        message = tr(STR_WEREAD_LOGIN_REQUIRED);
        break;
      case WeReadClient::Error::WholeBookOnly:
        message = tr(STR_WEREAD_CACHE_WHOLE_BOOK_ONLY);
        break;
      case WeReadClient::Error::SdCard:
        message = tr(STR_WEREAD_STORAGE_ERROR);
        break;
      case WeReadClient::Error::OutOfMemory:
        message = tr(STR_WEREAD_MEMORY_ERROR);
        break;
      default:
        message = tr(STR_WEREAD_HTTP_ERROR);
        break;
    }
  }
  UITheme::drawCenteredText(renderer, content, UI_10_FONT_ID, SubpageLayout::centeredTop(content, 60), message);
  GUI.drawButtonHints(renderer, tr(STR_BACK), phase_ == Phase::Failed ? tr(STR_RETRY) : "", "", "");
  renderer.displayBuffer();
}
#endif
