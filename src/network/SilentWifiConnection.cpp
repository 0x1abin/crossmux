#include "SilentWifiConnection.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WifiCredentialStore.h>

#include <cstring>

#if defined(ENABLE_CHINESE_VERSION) && FREEINK_DEVICE_METALIO_EINK4_PLUS
#include "NetworkStartup.h"
#endif

namespace SilentWifi {
void Connection::clearCredentials() {
  // Volatile writes keep passwords from remaining in the retry buffer after use.
  volatile unsigned char* bytes = reinterpret_cast<volatile unsigned char*>(credentials);
  for (size_t i = 0; i < sizeof(credentials); ++i) bytes[i] = 0;
}

State Connection::begin() {
  if (currentState == State::Connecting) return currentState;
  clearCredentials();
  count = 0;
  index = 0;
  if (WiFi.status() == WL_CONNECTED) {
#if defined(ENABLE_CHINESE_VERSION) && FREEINK_DEVICE_METALIO_EINK4_PLUS
    NetworkStartup::absorbDnsStateChange();
#endif
    currentState = State::Connected;
    return currentState;
  }

  WIFI_STORE.loadFromFile();
  // Store getters copy under their mutex. Only one temporary credential is
  // needed; retries live in fixed storage instead of a heap-backed vector.
  const auto lastSsid = WIFI_STORE.getLastConnectedSsid();
  const auto append = [this](const WifiCredential& credential) {
    if (count == MAX_NETWORKS || credential.ssid.empty() || credential.ssid.size() > 32 ||
        credential.password.size() > 64 || credential.ssid.find('\0') != std::string::npos ||
        credential.password.find('\0') != std::string::npos) {
      return;
    }
    for (size_t i = 0; i < count; ++i) {
      if (credential.ssid == credentials[i].ssid) return;
    }
    std::memcpy(credentials[count].ssid, credential.ssid.c_str(), credential.ssid.size() + 1);
    std::memcpy(credentials[count].password, credential.password.c_str(), credential.password.size() + 1);
    ++count;
  };
  if (!lastSsid.empty()) {
    const auto last = WIFI_STORE.findCredential(lastSsid);
    if (last) append(*last);
  }
  const size_t savedCount = WIFI_STORE.getCredentialCount();
  for (size_t i = 0; i < savedCount && i < MAX_NETWORKS; ++i) {
    const auto credential = WIFI_STORE.getCredentialAt(i);
    if (credential) append(*credential);
  }
  if (count == 0) {
    currentState = State::NoSavedNetwork;
    return currentState;
  }
  startedAt = static_cast<uint32_t>(millis());
  currentState = State::Connecting;
  WiFi.persistent(false);
  startAttempt();
  return currentState;
}

void Connection::startAttempt() {
  WiFi.disconnect();
  attemptStartedAt = static_cast<uint32_t>(millis());
  if (credentials[index].password[0]) {
    WiFi.begin(credentials[index].ssid, credentials[index].password);
  } else {
    WiFi.begin(credentials[index].ssid);
  }
}

State Connection::poll() {
  if (currentState != State::Connecting) return currentState;
  const auto status = WiFi.status();
  if (status == WL_CONNECTED) {
    // Confirm the associated SSID before updating history: SDK auto-reconnect
    // may have completed a different join while this attempt was pending.
    if (WiFi.SSID() == credentials[index].ssid) WIFI_STORE.setLastConnectedSsid(credentials[index].ssid);
#if defined(ENABLE_CHINESE_VERSION) && FREEINK_DEVICE_METALIO_EINK4_PLUS
    // Absorb Arduino's one-time DNS cache clear before any caller starts SNTP.
    // See NetworkStartup::absorbDnsStateChange for the crash it prevents.
    NetworkStartup::absorbDnsStateChange();
#endif
    currentState = State::Connected;
    clearCredentials();
    return currentState;
  }
  const uint32_t now = static_cast<uint32_t>(millis());
  if (static_cast<uint32_t>(now - startedAt) >= TOTAL_TIMEOUT_MS) {
    WiFi.disconnect();
    currentState = State::Failed;
    clearCredentials();
  } else if (status == WL_CONNECT_FAILED || status == WL_NO_SSID_AVAIL ||
             static_cast<uint32_t>(now - attemptStartedAt) >= ATTEMPT_TIMEOUT_MS) {
    if (++index < count) {
      startAttempt();
    } else {
      WiFi.disconnect();
      currentState = State::Failed;
      clearCredentials();
    }
  }
  return currentState;
}

void Connection::cancel() {
  if (currentState != State::Connecting) return;
  // Preserve a join which completed since the most recent poll.
  if (WiFi.status() != WL_CONNECTED) WiFi.disconnect();
  currentState = State::Cancelled;
  clearCredentials();
}
}  // namespace SilentWifi
