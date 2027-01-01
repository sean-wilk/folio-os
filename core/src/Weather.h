#pragma once
#include "Chrome.h"
#include "FolioFiles.h"
#include "FolioScenes.generated.h"

namespace core {
struct Forecast {
  struct Day {
    int low = 0, high = 0, rain = 0, code = 0;
  };
  char town[80]{}, date[11]{};
  int at = 0, rise = 0, set = 0, temp = 0, feels = 0, wind = 0, code = 0;
  Day days[3]{};
  static constexpr const char* names[] = {"Clear",   "Partly cloudy", "Overcast", "Fog",
                                          "Drizzle", "Rain",          "Snow",     "Thunder"};
  static int index(folio::Value v) { return folio::lookup(folio::str(v), names, 8); }
  bool parse(folio::Value v) {
    using namespace folio;
    if (!calendarDate(v["date"]) || !line(v["town"], 26) || !number(v["at"], 0, 1439) ||
        !number(v["rise"], 0, 1439) || !number(v["set"], 0, 1439) || !number(v["temp"], -80, 70) ||
        !number(v["feels"], -80, 70) || !number(v["wind"], 0, 300) || index(v["condition"]) < 0 ||
        !v["days"].is<Array>() || v["days"].size() != 3)
      return false;
    strcpy(town, str(v["town"]));
    strcpy(date, str(v["date"]));
    at = v["at"];
    rise = v["rise"];
    set = v["set"];
    temp = v["temp"];
    feels = v["feels"];
    wind = v["wind"];
    code = index(v["condition"]);
    for (int i = 0; i < 3; i++) {
      auto d = v["days"][i];
      if (!number(d["low"], -80, 70) || !number(d["high"], -80, 70) || !number(d["rain"], 0, 100) ||
          index(d["condition"]) < 0)
        return false;
      days[i] = {d["low"].as<int>(), d["high"].as<int>(), d["rain"].as<int>(), index(d["condition"])};
      if (days[i].low > days[i].high) return false;
    }
    return rise < set;
  }
  bool valid() const {
    if (!town[0] || town[79] || date[10] || code < 0 || code >= 8 || rise < 0 || set >= 1440 || rise >= set)
      return false;
    for (const auto& d : days)
      if (d.code < 0 || d.code >= 8) return false;
    return true;
  }
  bool recent(int year, int month, int day, int minutes) const {
    char d[36];
    snprintf(d, sizeof(d), "%04d-%02d-%02d", year, month, day);
    const int age = minutes - at;
    return valid() && !strcmp(d, date) && age >= -15 && age < 30;
  }
  bool today(const DeviceInfo& info) const {
    char d[36];
    snprintf(d, sizeof(d), "%04d-%02d-%02d", info.year, info.month, info.day);
    return info.valid() && valid() && !strcmp(d, date);
  }
  bool fresh(const DeviceInfo& info) const {
    const int age = info.hour * 60 + info.minute - at;
    return today(info) && age >= -15 && age <= 180;
  }
  void paint(Canvas& c, const DeviceInfo& info, const char* back = "Apps") const {
    pageTitle(c, "Weather");
    char s[124];
    c.text(24, 190, 27, town, 432, 1, true);
    snprintf(s, sizeof(s), "%s  %02d:%02d%s", date, at / 60, at % 60, fresh(info) ? "" : "   /   Last saved");
    c.text(24, 224, 20, s);
    snprintf(s, sizeof(s), "%d°C", temp);
    c.text(21, 306, 67, s, 183, 1, true);
    c.text(210, 271, 28, names[code], 247, 1, true);
    snprintf(s, sizeof(s), "Feels like %d°C", feels);
    c.text(210, 307, 22, s, 245);
    snprintf(s, sizeof(s), "Wind %d mph     Sunrise %02d:%02d     Sunset %02d:%02d", wind, rise / 60,
             rise % 60, set / 60, set % 60);
    c.text(24, 363, 18, s);
    c.rule(395);
    c.text(24, 433, 17, "DAY", 90, 1, true);
    c.text(135, 433, 17, "SKY", 135, 1, true);
    c.text(292, 433, 17, "LOW / HIGH", 110, 1, true);
    c.text(409, 433, 17, "RAIN", 50, 1, true);
    for (int i = 0; i < 3; i++) {
      const auto& d = days[i];
      int y = 485 + i * 72;
      const char* labels[] = {"Today", "Tomorrow", "Day 3"};
      char label[20];
      snprintf(label, sizeof(label), "Day %d", i + 1);
      c.text(24, y, 19, today(info) ? labels[i] : label, 110, 1, true);
      c.text(135, y, 19, names[d.code], 150);
      snprintf(s, sizeof(s), "%d° / %d°", d.low, d.high);
      c.text(286, y, 19, s, 112, 1, false, true);
      snprintf(s, sizeof(s), "%d%%", d.rain);
      c.text(396, y, 19, s, 66, 1, false, true);
      c.box(24, y + 24, 432, 1);
    }
    c.text(24, 706, 18, "Forecast by Open-Meteo");
    c.hints(nullptr, back, nullptr, nullptr);
  }
};

struct Weather {
  Forecast latest{};
  folio::Record<Forecast> cache;
  void begin() {
    if (!cache.load("forecast", 1, latest) || !latest.valid()) latest = {};
  }
  // Only a single forecast can arrive on a passive link. Reject old data,
  // updates to a different subsystem and unknown top-level fields.
  bool phone(const uint8_t* bytes, size_t len) {
    folio::Packet data;
    if (!len || len > 2048 || !data.parse(reinterpret_cast<const char*>(bytes), len)) return false;
    auto value = data.root();
    if (value.size() == 1 && value["disabled"].is<bool>() && value["disabled"].as<bool>()) return save(value);
    Forecast next{};
    if (value.size() != 10 || !next.parse(value)) return false;
    if (latest.valid() && !strcmp(next.date, latest.date) && next.at < latest.at) return false;
    return save(value);
  }
  bool save(folio::Value v) {
    if (v.isNull()) return true;  // provider unavailable, retain the dated copy
    Forecast next{};
    if (!(v["disabled"].is<bool>() && v["disabled"].as<bool>())) {
      if (!next.parse(v)) return false;
      if (latest.valid() && strcmp(next.date, latest.date) < 0) return false;
    }
    if (!memcmp(&next, &latest, sizeof(next))) return true;
    if (!cache.save(next)) return false;
    latest = next;
    return true;
  }
  void landscape(Canvas& c, const DeviceInfo& now, const folio::Layout& layout, int top = 60) const {
    const bool same = latest.today(now), fresh = latest.fresh(now);
    const int minute = now.valid() ? now.hour * 60 + now.minute : 720;
    const int dawn = same ? latest.rise : 360, dusk = same ? latest.set : 1080;
    const bool dark = minute < dawn || minute >= dusk;
    const int sky = fresh ? latest.code : 0;
    const int base =
        folio::sceneIndex(now.ordinal(), now.valid() ? now.hour : 12, layout.theme, layout.cadence);
    auto* scene = SCENES[base];
    // Sky uses the same two-pixel grid as the original landscapes.
    auto dot = [&](int x, int y) {
      if (x >= 116 && x < 240 && y >= 2 && y < 96) c.box(x * 2, top + y * 2, 2, 2);
    };
    auto disc = [&](int x, int y, int r, bool moon = false) {
      for (int j = -r; j <= r; j++)
        for (int i = -r; i <= r; i++)
          if (i * i + j * j <= r * r && (!moon || (i + 5) * (i + 5) + (j + 4) * (j + 4) > (r - 2) * (r - 2)))
            dot(x + i, y + j);
    };
    const int span = std::max(1, dusk - dawn);
    const int pos = dark ? ((minute + 1440 - dusk) % 1440) * 100 / std::max(1, 1440 - span)
                         : (minute - dawn) * 100 / span;
    const int x = 136 + pos * 55 / 100, y = 19 + abs(50 - pos) * 18 / 50;
    if (dark)
      for (int i = 0; i < 27; i++) {
        int u = 120 + (i * 73 + base * 5) % 116, v = 5 + (i * i * 7 + i * 5 + base * 11) % 51;
        if (abs(u - x) < 18 && abs(v - y) < 18) continue;
        dot(u, v);
        if (i % 7 == 1)
          for (int k = -2; k <= 2; k++) {
            dot(u + k, v);
            dot(u, v + k);
          }
      }
    if (sky <= 1 || dark) disc(x, y, dark ? 12 : 14, dark);
    if (sky == 0 && !dark) {
      for (int i = 0; i < 3; i++) {
        const int u = x > 160 ? 128 + i * 9 : 183 + i * 8, v = 19 + (i * 17) % 21;
        dot(u, v);
        dot(u - 1, v - 1);
        dot(u - 2, v - 1);
        dot(u + 1, v - 1);
        dot(u + 2, v - 1);
      }
    }
    auto cloud = [&](int u, int v, int r) {
      for (int i = -r * 3; i <= 3 * r; i++)
        for (int j = -2 * r; j <= r / 2; j++) {
          const bool filled = i * i + (j + r / 2) * (j + r / 2) < r * r * 2 ||
                              (i + r * 3 / 2) * (i + r * 3 / 2) + j * j <= r * r ||
                              (i - r * 3 / 2) * (i - r * 3 / 2) + j * j <= r * r;
          if (filled && (j < -r / 2 || (i + 2 * j) % 4 != 0))
            dot(u + i, v + j);
          else if (j == r / 2)
            dot(u + i, v + j);
        }
    };
    if (sky > 0 && sky != 3) {
      cloud(157, 32, 10);
      cloud(216, 22, 6);
      if (sky >= 2) cloud(188, 13, 5);
    }
    if (sky == 3) {
      for (int i = 0; i < 16; i++)
        for (int j = 0; j < 13 + i * 3 % 28; j++) dot(119 + (i * 37) % 98 + j, 10 + i * 4);
    }
    if (sky >= 4)
      for (int i = 0; i < (sky == 4 ? 15 : 38); i++) {
        int u = 128 + (i * 31 + 9) % 110, v = 42 + (i * 17 + i * i) % 40;
        if (sky == 6) {
          dot(u, v);
          if (i % 3 == 0)
            for (int j = -1; j <= 1; j++) {
              dot(u + j, v);
              dot(u, v + j);
            }
        } else
          for (int j = 0; j < (sky == 4 ? 2 : 5); j++) dot(u - j / 2, v + j);
      }
    if (sky == 7)
      for (int j = 0; j < 26; j++)
        for (int k = 0; k < 5; k++) dot(166 - j / 2 + (j > 12 ? 7 : 0) + k, 38 + j);
    for (int j = 0; j < 254; j++)
      for (int i = 0; i < 480; i++)
        if (scene[j * 60 + (i >> 3)] & (128 >> (i & 7))) c.pixel(i, j + top);
    now.clock(c, top - 60);
    if (fresh) {
      char label[60];
      snprintf(label, sizeof(label), "%d°C  %s", latest.temp, Forecast::names[sky]);
      c.text(28, top + 163, 20, label, 207, 1, true);
    }
  }
};
}  // namespace core
