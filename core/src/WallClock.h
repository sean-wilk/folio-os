#pragma once
#include "FolioFiles.h"
#include <ctime>
#ifdef ARDUINO
#include <Rtc.h>
#include <Preferences.h>
#include <sys/time.h>
#endif

namespace core {
// The external RTC holds UTC after the first sync. A separate marker keeps old,
// already-local clock readings usable before that happens.
struct WallClock {
  static constexpr int London = 1000, Unknown = 1001;
  int zone = Unknown;
  bool dirty = false;
  static bool valid(int zone) { return zone == London || (zone >= -720 && zone <= 840); }
  static bool stamp(int64_t t) { return t >= 1735689600LL && t < 4102444800LL; }
  static int offset(int zone, const std::tm& utc) {
    if (zone != London) return valid(zone) ? zone : 0;
    int month = utc.tm_mon + 1;
    if (month == 3 || month == 10) {
      // UK transitions happen at 01:00 UTC on the last Sunday.
      const bool after = utc.tm_mday - utc.tm_wday >= 25 && (utc.tm_wday > 0 || utc.tm_hour >= 1);
      return (after == (month == 3)) ? 60 : 0;
    }
    return month > 3 && month < 10 ? 60 : 0;
  }
  static bool local(time_t t, int zone, std::tm& result) {
    std::tm utc{};
    if (!stamp(t) || !gmtime_r(&t, &utc)) return false;
    t += offset(zone, utc) * 60;
    return gmtime_r(&t, &result);
  }
#ifdef ARDUINO
  freeink::Rtc* rtc = nullptr;
  Preferences* store = nullptr;
  void begin(freeink::Rtc& chip, Preferences& preferences) {
    setenv("TZ", "UTC0", 1);
    tzset();
    rtc = &chip;
    store = &preferences;
    zone = store->getInt("zone", Unknown);
    // An already synchronised external clock can prime TLS even when NTP is blocked.
    freeink::Rtc::DateTime d;
    if (valid(zone) && !stamp(std::time(nullptr)) && rtc->now(d)) {
      const time_t saved = timestamp(d);
      if (stamp(saved)) {
        timeval tv{saved, 0};
        settimeofday(&tv, nullptr);
      }
    }
  }
  bool set(time_t utc, int newZone) {
    if (!stamp(utc) || !valid(newZone) || !rtc || !store) return false;
    std::tm tm{};
    if (!gmtime_r(&utc, &tm)) return false;
    if (newZone != zone && store->putInt("zone", newZone) != sizeof(int)) return false;
    freeink::Rtc::DateTime d;
    d.year = tm.tm_year + 1900;
    d.month = tm.tm_mon + 1;
    d.day = tm.tm_mday;
    d.hour = tm.tm_hour;
    d.minute = tm.tm_min;
    d.second = tm.tm_sec;
    d.weekday = tm.tm_wday;
    if (!rtc->set(d)) {
      if (newZone != zone) store->putInt("zone", zone);
      return false;
    }
    zone = newZone;
    dirty = true;
    timeval tv{utc, 0};
    settimeofday(&tv, nullptr);
    return true;
  }
  static time_t timestamp(const freeink::Rtc::DateTime& d) {
    std::tm utc{};
    utc.tm_year = d.year - 1900;
    utc.tm_mon = d.month - 1;
    utc.tm_mday = d.day;
    utc.tm_hour = d.hour;
    utc.tm_min = d.minute;
    utc.tm_sec = d.second;
    utc.tm_wday = d.weekday;
    return std::mktime(&utc);
  }
  bool read(freeink::Rtc::DateTime& d) const {
    if (!rtc || !rtc->now(d)) return false;
    if (!valid(zone)) return true;
    std::tm result{};
    if (!local(timestamp(d), zone, result)) return false;
    d.year = result.tm_year + 1900;
    d.month = result.tm_mon + 1;
    d.day = result.tm_mday;
    d.hour = result.tm_hour;
    d.minute = result.tm_min;
    d.weekday = result.tm_wday;
    return true;
  }
#endif
};
}  // namespace core
