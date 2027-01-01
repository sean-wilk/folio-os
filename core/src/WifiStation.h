#pragma once
#include "WifiProfiles.h"
#include <WiFi.h>
#include <atomic>

namespace core {
// Only used on the networking task. Scanning never holds the UI loop.
// The first visible channel is a hint, so a mesh can still roam between APs.
struct WifiStation {
  const std::atomic<bool>& cancel;
  uint32_t start = millis();
  bool attempted = false;
  bool stopped() const { return cancel.load(); }
  unsigned elapsed() const { return millis() - start; }
  bool scan(WifiSurvey& result, const WifiProfiles& profiles) {
    if (stopped()) return false;
    WiFi.setScanTimeout(2400);
    WiFi.setScanActiveMinTime(35);
    int n = WiFi.scanNetworks(false, false, false, 85);
    for (int i = 0; i < n && !stopped(); ++i) {
      auto* ap = static_cast<const wifi_ap_record_t*>(WiFi.getScanInfoByIndex(i));
      if (!ap) continue;
      auto auth = ap->authmode;
      bool personal = auth == WIFI_AUTH_WPA2_PSK || auth == WIFI_AUTH_WPA_WPA2_PSK ||
                      auth == WIFI_AUTH_WPA3_PSK || auth == WIFI_AUTH_WPA2_WPA3_PSK;
      result.add(profiles, reinterpret_cast<const char*>(ap->ssid), ap->rssi, ap->primary,
                 personal ? WifiSurvey::Personal : auth == WIFI_AUTH_OPEN ? WifiSurvey::Open
                                                                         : WifiSurvey::Unsupported);
    }
    WiFi.scanDelete();
    return n >= 0 && !stopped();
  }
  template <typename Key> bool join(const Key& entry, unsigned channel, unsigned deadline) {
    if (attempted) {
      WiFi.disconnect(false, false, 100);
      delay(40);
    }
    if (stopped() || elapsed() >= deadline) return false;
    attempted = true;
    WiFi.setMinSecurity(WIFI_AUTH_WPA2_PSK);
    WiFi.begin(entry.ssid, entry.password, channel);
    const auto at = elapsed();
    while (!stopped() && elapsed() < deadline) {
      auto state = WiFi.status();
      if (state == WL_CONNECTED) return WiFi.SSID() == entry.ssid;
      if (elapsed() - at >= 350 && (state == WL_CONNECT_FAILED || state == WL_NO_SSID_AVAIL)) break;
      delay(45);
    }
    return false;
  }
};
}  // namespace core
