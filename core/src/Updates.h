#pragma once
#include "WallClock.h"
#include <cstdint>
#include <cstring>

namespace core {
// Ordinals 1 and 2 in the saved phone record predate per-category consent.
struct Delivery {
  enum : uint8_t { Weather = 1, Brief = 2, Article = 4, Notifications = 8, App = 16 };
  static uint8_t scope(uint8_t mode) {
    return mode == 2 ? Weather : (mode >= 3 && mode <= 33 ? mode - 2 : 0);
  }
  static uint8_t option(char c) {
    if (c >= 'A' && c <= 'P') return 18 + c - 'A';
    if (c >= 'a' && c <= 'o') return 3 + c - 'a';
    return c == '1' || c == '2' ? c - '0' : 0;
  }
  static uint8_t flag(char kind) {
    return kind == 'I'                                   ? App
           : kind == 'W'                                 ? Weather
           : kind == 'B'                                 ? Brief
           : (kind == 'L' || kind == 'J' || kind == 'K') ? Article
           : kind == 'H'                                 ? Notifications
                                                         : 0;
  }
  static bool permits(bool passive, bool known, uint8_t mode, char active, uint8_t first,
                      bool timed = false) {
    const char kind = active ? active : first;
    if (!passive) return kind && !strchr("WBLHZI", kind);
    if (timed && kind == 'I') return false;
    if (!known || !scope(mode) || (active && first != '+')) return false;
    if (kind == 'Z') return mode >= 3;
    return scope(mode) & flag(kind);
  }
};

struct UpdatePlan {
  static constexpr uint32_t Slot = 1800, Duration = Slot * 8, LimitMs = 20000;
  uint32_t until = 0, next = 0;
  uint8_t automatic = 1, missed = 0;
  bool active() const { return until != 0; }
  char mode() const { return active() ? 'P' : automatic ? 'W' : 'O'; }
  bool valid() const {
    return automatic <= 1 && missed < 2 &&
           (active() ? WallClock::stamp(until) && next && next < until && until - next < Duration
                     : !next && !missed);
  }
  void end() { until = next = missed = 0; }
  bool start(uint32_t now, int battery, bool paired) {
    if (!WallClock::stamp(now) || !paired || battery <= 20 || battery > 100) return false;
    until = now + Duration;
    next = now + Slot;
    missed = 0;
    return true;
  }
  bool live(uint32_t now, int battery, bool paired) const {
    return valid() && active() && now >= until - Duration && now < until && paired && battery > 20 &&
           battery <= 100;
  }
  // Skip elapsed slots. Reserve the final 20 seconds for shutdown before
  // expiry.
  void advance(uint32_t now) {
    if (!active()) return;
    while (next <= now) {
      if (next >= until - 20) {
        end();
        return;
      }
      next = (until - next <= Slot) ? until - 20 : next + Slot;
    }
  }
  void finish(uint32_t now, bool reached, bool empty) {
    if (!active()) return;
    missed = reached ? 0 : missed + 1;
    if (empty || missed >= 2 || now >= until) {
      end();
      return;
    }
    advance(now);
  }
};

// The only notification data retained through deep sleep. No titles or bodies.
// Keep this a POD so the RTC copy is not reinitialised by a timer wake.
struct PhoneCounts {
  uint32_t at;
  char names[3][80];
  uint8_t count[3], size;
  bool fresh(uint32_t now) const { return at && size <= 3 && now + 120 >= at && now < at + 3600; }
  bool read(const uint8_t* bytes, size_t length, uint32_t now) {
    folio::Packet packet;
    if (!length || length > 768 || !packet.parse(reinterpret_cast<const char*>(bytes), length)) return false;
    auto v = packet.root();
    if (v.size() != 2 || !v["at"].is<uint32_t>() || !v["apps"].is<folio::Array>() || v["apps"].size() > 3)
      return false;
    PhoneCounts value{};
    value.at = v["at"].as<uint32_t>();
    if (!WallClock::stamp(value.at) || !WallClock::stamp(now) || value.at + 300 < now ||
        value.at > now + 120 || (at && value.at < at))
      return false;
    for (auto item : v["apps"].as<folio::Array>()) {
      if (item.size() != 2 || !folio::line(item["name"], 24) || !item["count"].is<int>() ||
          item["count"].as<int>() < 1 || item["count"].as<int>() > 99)
        return false;
      auto name = folio::str(item["name"]);
      if (strlen(name) >= sizeof(value.names[0])) return false;
      strcpy(value.names[value.size], name);
      value.count[value.size++] = item["count"].as<int>();
    }
    *this = value;
    return true;
  }
};
}  // namespace core
