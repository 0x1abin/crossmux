#pragma once
#if defined(ENABLE_CHINESE_VERSION) && FREEINK_DEVICE_METALIO_EINK4_PLUS
#include <WeReadOnDemand.h>

#include "activities/UiListActivity.h"

// Fixed viewport storage; the complete source TOC stays on SD.
class WeReadOnDemandTocActivity final : public UiListActivity {
 public:
  WeReadOnDemandTocActivity(GfxRenderer&, MappedInputManager&, std::string identity, uint32_t selected);
  void onEnter() override;
  void onExit() override;

 private:
  std::string identity_;
  uint32_t selected_;
  HalFile toc_;
  int count_ = 0;
  int windowStart_ = -1;
  static constexpr int kRows = 24;
  std::string labels_[kRows];
  freeink::ui::ListItem rows_[kRows];
  int listCount() const override { return count_; }
  void buildScreen(UiScreen&) override;
  void activateIndex(int) override;
  const char* headerTitle() const override;
};
#endif
