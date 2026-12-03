#pragma once

#if defined(ENABLE_CHINESE_VERSION) && FREEINK_DEVICE_METALIO_EINK4_PLUS
#include <WeReadClient.h>
#include <WeReadOnDemand.h>

#include <atomic>

#include "activities/Activity.h"
#include "network/SilentWifiConnection.h"

// One foreground owner: the previous reader is destroyed before Wi-Fi starts.
class WeReadOnDemandActivity final : public Activity {
 public:
  WeReadOnDemandActivity(GfxRenderer&, MappedInputManager&, const WeReadStore::BookRecord&, WeReadStore::ImagePolicy);
  WeReadOnDemandActivity(GfxRenderer&, MappedInputManager&, std::string identity, uint32_t chapter = UINT32_MAX,
                         bool lastPage = false);
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override;

 private:
  enum class Phase : uint8_t { Start, Connecting, StartingDownload, Downloading, Failed, Opening };
  WeReadOnDemand::State book_;
  std::string identity_;
  uint32_t target_ = UINT32_MAX;
  char targetUid_[64] = {};
  bool lastPage_ = false;
  bool initialized_ = false;
  bool inputPending_ = true;
  bool networkOwned_ = false;
  uint32_t lastCancelPoll_ = 0;
  std::atomic<Phase> phase_{Phase::Start};
  std::atomic<WeReadClient::Error> error_{WeReadClient::Error::Ok};
  WeReadClient::Operation operation_;
  SilentWifi::Connection silentWifi_;
  bool initialize();
  bool openCached(const std::string& preferred = {});
  void connect();
  void startDownload();
  void fail(WeReadClient::Error);
  void leave();
  bool cancelled();
};
#endif
