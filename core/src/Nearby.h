#pragma once
#include "PairWindow.h"
#include "Updates.h"
#include <cstdio>
#include <cstring>

namespace core {
// GATT reports the last checked sample. Reading it never wakes the sensor.
inline const char* batteryText(int percent, char (&text)[4]) {
  if (percent < 0 || percent > 100) return "unknown";
  snprintf(text, sizeof(text), "%d", percent);
  return text;
}

// Only the very first awake beacon may precede the normal quiet period.
// A queued or dispatched key gives up this opportunity for the whole wake.
// A failed association is a hint, never a permanent choice. It survives deep
// sleep without a flash write. A stale or adjusted clock restores Wi-Fi first.
struct AwayHint {
  static bool nearbyFirst(uint32_t missedAt, uint32_t now, bool phone, bool manual) {
    return phone && !manual && missedAt && now >= missedAt && now - missedAt < 600u;
  }
};

class FirstBeacon {
  bool pending = true;

 public:
  // The initial opportunity belongs to one radio. A linked Relay may
  // check first. The phone's clock starts only when advertising begins.
  static bool eligible(bool first, char mode, unsigned queuedFiles) {
    return first && mode == 'W' && !queuedFiles;
  }
  void cancel() { pending = false; }
  bool take(uint32_t now, uint32_t readyAt, unsigned queued) {
    if (queued) cancel();
    if (!pending || now - readyAt < 120) return false;
    pending = false;
    return true;
  }
};

// Only the OS bond authenticates a peer. The resolved identity selects which
// bonded phone the owner approved for convenience. Never log this record.
struct RememberedPhone {
  uint8_t type = 0;
  uint8_t address[6]{};
  uint8_t mode = 0;  // 1 = manual, 2 = legacy weather, 3..33 = two plus the approved mask
  // NimBLE reports public and static random identities as 0/1 or their
  // resolved variants 2/3. Never save a rotating over-the-air address.
  static uint8_t identity(uint8_t kind, const uint8_t* bytes) {
    if (!bytes || kind > 3 || ((kind & 1) && (bytes[5] & 0xc0) != 0xc0)) return 0xff;
    return kind & 1;
  }
  bool valid() const {
    return type < 2 && identity(type, address) == type && (mode == 1 || Delivery::scope(mode));
  }
  bool same(uint8_t kind, const uint8_t* bytes) const {
    return valid() && bytes && type == identity(kind, bytes) && !memcmp(address, bytes, sizeof(address));
  }
  bool restored(bool secure, bool bonded, bool fresh, uint8_t kind, const uint8_t* bytes) const {
    return secure && bonded && !fresh && same(kind, bytes);
  }
};

struct NearbyWindow {
  static constexpr uint32_t Wait = 0, Duration = 35000, Retry = 300000, Refresh = 1800000;
  uint32_t opened = 0, since = 0, delay = Wait;
  uint32_t beacon = 0;
  bool active = false, received = false, retried = false;
  bool due(uint32_t now, bool allowed, bool atHome, bool quiet, bool wifiPending) const {
    return allowed && !active && atHome && quiet && !wifiPending && now - since >= delay;
  }
  void start(uint32_t now) {
    opened = beacon = now;
    retried = false;
    active = true;
    received = false;
    since = now;
  }
  // The Wi-Fi feed cannot supply an approved app. Give the phone extra
  // discovery time only when the owner selected this category.
  bool wifiDue(uint32_t now, uint8_t mask) const {
    return now - beacon >= ((mask & Delivery::App) ? 12000u : 5000u);
  }
  // Keep the original deadline and never replay a completed or partial save.
  bool retry(uint32_t now, bool saved, bool timed) {
    if (!active || timed || retried || saved || received || now - opened >= Duration - 3000u) return false;
    retried = true;
    beacon = now;
    return true;
  }
  void complete(uint32_t now) {
    received = true;
    since = now;
  }
  // Reset the idle clock only after writing a new checkpoint. Pocket has
  // its own, shorter hard deadline.
  void progress(uint32_t now) {
    if (active && !received) since = now;
  }
  bool expired(uint32_t now) const {
    return active && (now - opened >= 180000 || now - since >= (received ? 2500u : Duration));
  }
  void end(uint32_t now, bool success) {
    active = received = false;
    since = now;
    delay = success ? Refresh : Retry;
  }
};
}  // namespace core
