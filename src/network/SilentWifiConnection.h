#pragma once

#include <stddef.h>
#include <stdint.h>

namespace SilentWifi {
enum class State { Idle, Connecting, Connected, NoSavedNetwork, Failed, Cancelled };

// Caller owns station mode, rendering/SD coordination, and final radio teardown.
// Use from one task; begin/load and a successful poll may access credential storage.
class Connection {
 public:
  State begin();
  State poll();
  void cancel();
  State state() const { return currentState; }

 private:
  static constexpr size_t MAX_NETWORKS = 8;
  static constexpr uint32_t ATTEMPT_TIMEOUT_MS = 8000;
  static constexpr uint32_t TOTAL_TIMEOUT_MS = 64000;
  struct Credential {
    char ssid[33] = {};
    char password[65] = {};
  };
  Credential credentials[MAX_NETWORKS] = {};
  size_t count = 0;
  size_t index = 0;
  uint32_t startedAt = 0;
  uint32_t attemptStartedAt = 0;
  State currentState = State::Idle;

  void startAttempt();
  void clearCredentials();
};
}  // namespace SilentWifi
