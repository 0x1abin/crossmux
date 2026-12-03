#include "WeReadOnDemandTocActivity.h"
#if defined(ENABLE_CHINESE_VERSION) && FREEINK_DEVICE_METALIO_EINK4_PLUS
#include <I18n.h>

#include <algorithm>
#include <cstring>

#include "components/UITheme.h"
#include "components/UIThemeTokens.h"

WeReadOnDemandTocActivity::WeReadOnDemandTocActivity(GfxRenderer& renderer, MappedInputManager& input,
                                                     std::string identity, const uint32_t selected)
    : UiListActivity("WeReadOnDemandToc", renderer, input, false, true),
      identity_(std::move(identity)),
      selected_(selected) {}
void WeReadOnDemandTocActivity::onEnter() {
  UiListActivity::onEnter();
  WeReadOnDemand::State state;
  WeReadStore::Session session;
  uint32_t count = 0;
  const auto path = identity_.substr(0, identity_.rfind('/')) + "/source/toc.bin";
  if (WeReadOnDemand::loadState(identity_, state) && WeReadStore::loadSession(session) && session.valid() &&
      !strcmp(state.account, session.vid) && WeReadStore::openToc(path, toc_, count) && count <= INT16_MAX) {
    count_ = static_cast<int>(count);
    nav.selected = count_ ? static_cast<int>(std::min<uint32_t>(selected_, count - 1)) : 0;
  }
}
void WeReadOnDemandTocActivity::onExit() {
  if (toc_.isOpen()) toc_.close();
  UiListActivity::onExit();
}
const char* WeReadOnDemandTocActivity::headerTitle() const { return tr(STR_SELECT_CHAPTER); }
void WeReadOnDemandTocActivity::activateIndex(const int index) {
  if (index < 0 || index >= count_) return;
  app.clearTapFlash();
  setResult(ChapterResult{index, {}});
  finish();
}
void WeReadOnDemandTocActivity::buildScreen(UiScreen& screen) {
  namespace fui = freeink::ui;
  const auto safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const auto& metrics = uiThemeMetrics(true);
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(safe.y + metrics.topPadding + metrics.headerHeight),
      static_cast<int16_t>(renderer.getScreenWidth() - safe.x - safe.width),
      static_cast<int16_t>(renderer.getScreenHeight() - safe.y - safe.height), static_cast<int16_t>(safe.x)});
  if (!count_) {
    screen.centeredText(tr(STR_NO_CHAPTERS), screen.theme().bodyText);
    return;
  }
  fui::ListProps props;
  props.count = static_cast<uint16_t>(count_);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  const int start = std::clamp(nav.top, 0, std::max(0, count_ - kRows));
  if (start != windowStart_) {
    for (int i = 0; i < std::min(kRows, count_ - start); ++i) {
      WeReadStore::TocRecord record;
      const bool ok =
          WeReadStore::readTocRecord(toc_, start + i, record) && memchr(record.title, 0, sizeof(record.title));
      labels_[i] = ok ? record.title : tr(STR_WEREAD_STORAGE_ERROR);
      rows_[i] = {};
      rows_[i].label = labels_[i].c_str();
      rows_[i].actionValue = static_cast<int16_t>(start + i);
    }
    windowStart_ = start;
  }
  props.items = rows_;
  props.itemsWindowFirst = static_cast<uint16_t>(windowStart_);
  screen.list(props);
}
#endif
