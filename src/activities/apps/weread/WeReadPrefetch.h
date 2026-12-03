#pragma once

#if defined(ENABLE_CHINESE_VERSION) && FREEINK_DEVICE_METALIO_EINK4_PLUS
#include <Memory.h>
#include <WeReadOnDemand.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "network/SilentWifiConnection.h"

// Main-task owner. The worker never enters UI/render locks or commits reader position.
class WeReadPrefetch {
 public:
  enum class State { Idle, Connecting, Downloading, Ready, Failed, Cancelled, Deferred };
  ~WeReadPrefetch() { stop(); }
  WeReadPrefetch() = default;
  WeReadPrefetch(const WeReadPrefetch&) = delete;
  WeReadPrefetch& operator=(const WeReadPrefetch&) = delete;
  bool start(const WeReadOnDemand::State& current, uint32_t nextIndex, bool explicitRequest = false);
  void poll();
  void stop();
  bool busy() const { return state_ == State::Connecting || state_ == State::Downloading; }
  State state() const { return state_; }
  uint32_t targetIndex() const { return target_; }

 private:
  struct Job;
  static void run(void* context);
  void finish(State result);
  void releaseJob();
  void closeNetwork();
  memory::ByteBuffer storage_;
  Job* job_ = nullptr;
  TaskHandle_t task_ = nullptr;
  SilentWifi::Connection connection_;
  State state_ = State::Idle;
  uint32_t target_ = 0;
  uint32_t started_ = 0;
  uint32_t clockStarted_ = 0;
  bool clockRequested_ = false;
  bool networkOwned_ = false;
};
#endif
