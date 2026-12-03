#pragma once

#include <WiFi.h>

class GfxRenderer;

namespace NetworkStartup {

// One snapshot per network lifecycle transition; no persistent buffers.
void logMemory(const char* stage);

// Preserve render memory when PSRAM/internal SRAM headroom is healthy; otherwise
// release it before the Wi-Fi driver starts allocating.
void prepare(GfxRenderer& renderer);
#if defined(ENABLE_CHINESE_VERSION) && FREEINK_DEVICE_METALIO_EINK4_PLUS
// Reader-safe admission: never unload the active face or disconnect an active BLE radio.
// Main-task call only. No UI, no rendering lock, and no font-cache reclamation.
bool beginReadingStation(bool explicitRequest = false);

// Arduino's NetworkManager::hostByName() clears the lwIP DNS cache on the calling
// thread whenever it first observes the interface's IP state change. If an SNTP
// lookup is pending at that moment, the clear invokes sntp_dns_found() synchronously
// and re-enters dns_gethostbyname() on this thread, which trips udp_new_ip_type()'s
// "Required to lock TCPIP core functionality" assertion (observed on device:
// loopTask -> hostByName -> dns_clear_cache -> sntp_request -> udp_new).
// Absorb that one-time transition as soon as the station has an address, before any
// clock sync can enqueue an SNTP lookup. Main-task call only; may block briefly.
void absorbDnsStateChange();
#endif

// The only entry point for enabling STA/AP mode in application code.
bool setMode(GfxRenderer& renderer, wifi_mode_t mode);

}  // namespace NetworkStartup
