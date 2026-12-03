"""Compile the real quiet WiFi state machine against dependency-free host stubs."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class SilentWifiConnectionTest(unittest.TestCase):
    def test_connection_lifecycle(self):
        compiler = shutil.which('clang++')
        self.assertIsNotNone(compiler, 'clang++ is required for the production-source host check')
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            (path / 'Arduino.h').write_text('''#pragma once
#include <cstdint>
inline uint32_t clockNow = 0;
inline unsigned long millis() { return clockNow; }
''')
            (path / 'WiFi.h').write_text('''#pragma once
#include <string>
#include <vector>
enum wl_status_t { WL_IDLE_STATUS, WL_CONNECTED, WL_CONNECT_FAILED, WL_NO_SSID_AVAIL };
struct FakeWifi {
 wl_status_t result = WL_IDLE_STATUS;
 std::vector<std::string> attempts;
 std::string associated;
 int disconnects = 0;
 wl_status_t status() { return result; }
 void disconnect() { ++disconnects; result = WL_IDLE_STATUS; }
 void persistent(bool) {}
 void begin(const char* ssid, const char* = nullptr) { attempts.emplace_back(ssid); }
 std::string SSID() { return associated; }
};
inline FakeWifi WiFi;
''')
            (path / 'WifiCredentialStore.h').write_text('''#pragma once
#include <optional>
#include <string>
#include <vector>
struct WifiCredential { std::string ssid, password; };
struct FakeStore {
 std::vector<WifiCredential> credentials;
 std::string last;
 int loads = 0, saves = 0;
 void loadFromFile() { ++loads; }
 std::string getLastConnectedSsid() { return last; }
 std::optional<WifiCredential> findCredential(const std::string& ssid) {
  for (const auto& item : credentials) if (item.ssid == ssid) return item;
  return std::nullopt;
 }
 size_t getCredentialCount() { return credentials.size(); }
 std::optional<WifiCredential> getCredentialAt(size_t i) {
  if (i >= credentials.size()) return std::nullopt;
  return credentials[i];
 }
 void setLastConnectedSsid(const std::string& ssid) { if (last != ssid) { last = ssid; ++saves; } }
};
inline FakeStore store;
#define WIFI_STORE store
''')
            (path / 'test.cpp').write_text(r'''
#include <Arduino.h>
#include <WiFi.h>
#include <WifiCredentialStore.h>
#include "SilentWifiConnection.h"
#include <cassert>
#include <limits>
using namespace SilentWifi;
void reset() { WiFi = {}; store = {}; clockNow = 0; }
int main() {
 reset();
 { Connection c; assert(c.state() == State::Idle); assert(c.begin() == State::NoSavedNetwork);
   assert(WiFi.attempts.empty()); assert(c.poll() == State::NoSavedNetwork); }
 reset(); WiFi.result = WL_CONNECTED;
 { Connection c; assert(c.begin() == State::Connected); c.cancel();
   assert(WiFi.disconnects == 0 && store.loads == 0); }
 reset(); store.credentials = {{"a", "pw"}, {"b", "pw"}, {"c", ""}}; store.last = "b";
 { Connection c; assert(c.begin() == State::Connecting); assert(c.begin() == State::Connecting);
   assert(WiFi.attempts == std::vector<std::string>{"b"});
   WiFi.result = WL_CONNECT_FAILED; c.poll(); assert(WiFi.attempts.back() == "a");
   WiFi.result = WL_NO_SSID_AVAIL; c.poll(); assert(WiFi.attempts.back() == "c");
   WiFi.result = WL_CONNECTED; WiFi.associated = "c";
   assert(c.poll() == State::Connected); assert(store.last == "c" && store.saves == 1);
   c.poll(); c.cancel(); assert(store.saves == 1 && WiFi.attempts.size() == 3); }
 reset(); store.credentials = {{"a", "pw"}, {"b", "pw"}};
 clockNow = std::numeric_limits<uint32_t>::max() - 3999;
 { Connection c; c.begin(); clockNow += 7999; c.poll(); assert(WiFi.attempts.size() == 1);
   ++clockNow; c.poll(); assert(WiFi.attempts.size() == 2);
   clockNow += 8000; assert(c.poll() == State::Failed); assert(store.saves == 0); }
 reset(); for (int i = 0; i < 10; ++i) store.credentials.push_back({std::to_string(i), ""});
 { Connection c; c.begin(); for (int i = 0; i < 8; ++i) { clockNow += 8000; c.poll(); }
   assert(c.state() == State::Failed && WiFi.attempts.size() == 8); }
 reset(); store.credentials = {{"a", "pw"}, {"b", "pw"}};
 { Connection c; c.begin(); clockNow = 64000; assert(c.poll() == State::Failed);
   assert(WiFi.attempts.size() == 1); }
 reset(); store.credentials = {{"a", "pw"}};
 { Connection c; c.begin(); c.cancel(); const int disconnects = WiFi.disconnects;
   assert(c.poll() == State::Cancelled); c.cancel(); assert(WiFi.disconnects == disconnects);
   assert(store.saves == 0); }
 reset(); store.credentials = {{"a", "pw"}};
 { Connection c; c.begin(); WiFi.result = WL_CONNECTED; c.cancel();
   assert(WiFi.result == WL_CONNECTED && store.saves == 0); }
 reset(); store.credentials = {{std::string(33, 'x'), ""}, {"valid", std::string(65, 'x')}};
 { Connection c; assert(c.begin() == State::NoSavedNetwork); }
 reset(); store.credentials = {{"a", "pw"}};
 { Connection c; c.begin(); WiFi.result = WL_CONNECTED; WiFi.associated = "other";
   assert(c.poll() == State::Connected && store.saves == 0); }
}
''')
            subprocess.run([compiler, '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-I', str(path), '-I', str(ROOT / 'src/network'),
                            str(ROOT / 'src/network/SilentWifiConnection.cpp'),
                            str(path / 'test.cpp'), '-o', str(path / 'test')], check=True)
            subprocess.run([str(path / 'test')], check=True)


if __name__ == '__main__':
    unittest.main()
