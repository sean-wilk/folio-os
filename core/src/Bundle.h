#pragma once
#include "Weather.h"
#include "WallClock.h"
#include "DayTransfer.h"
namespace core {
struct Bundle {
  bool day = false, sky = false, disabled = false;
  time_t utc = 0;
  static bool timePacket(const uint8_t* bytes, unsigned len, time_t& t, int& zone) {
    folio::Packet doc;
    if (!doc.parse(reinterpret_cast<const char*>(bytes), len)) return false;
    auto root = doc.root();
    if (root.size() != 2 || !root["utc"].is<int64_t>() || !root["zone"].is<int>()) return false;
    t = root["utc"].as<int64_t>();
    zone = root["zone"].as<int>();
    return WallClock::stamp(t) && WallClock::valid(zone);
  }
  bool save(const uint8_t* bytes, unsigned n, Weather& weather, DayTransfer& transfer) {
    if (!n || n > 32768) return false;
    folio::Packet doc;
    if (!doc.parse(reinterpret_cast<const char*>(bytes), n)) return false;
    auto root = doc.root();
    if (!folio::same(folio::str(root["format"]), "folio.sync/1") || !root["utc"].is<int64_t>() ||
        !WallClock::stamp(root["utc"].as<int64_t>()))
      return false;
    if (!root["day"].isNull()) {
      const size_t length = measureJson(root["day"]);
      auto body = HalMemory::allocatePsram(length + 1);
      if (!body || serializeJson(root["day"], reinterpret_cast<char*>(body.get()), length + 1) != length ||
          !transfer.save(body.get(), length))
        return false;
      day = true;
    }
    if (!weather.save(root["sky"])) return false;
    disabled = root["sky"]["disabled"].is<bool>() && root["sky"]["disabled"].as<bool>();
    sky = !root["sky"].isNull() && weather.latest.valid();
    utc = root["utc"].as<int64_t>();
    return true;
  }
  const char* result() const {
    if (day && sky) return "Brief and weather updated.";
    if (day) return "Brief saved. No new forecast.";
    if (sky) return "Weather updated. Brief not ready.";
    return "No new brief or weather yet.";
  }
};
}  // namespace core
