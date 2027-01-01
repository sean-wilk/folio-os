#pragma once
#include "PhonePacket.h"
#include <algorithm>

namespace core {
// Only the foreground owns saved credentials. The feed credential belongs
// to the reader, independent of which access point carries a request.
struct WifiEntry {
  char ssid[33]{}, password[64]{};
  bool fromPhone(const NetworkKey& sent, const char* selected) {
    if (!sent.valid() || !selected || !*selected || strcmp(sent.ssid, selected)) return false;
    strcpy(ssid, sent.ssid);
    strcpy(password, sent.password);
    return true;
  }
  bool valid() const {
    if (!ssid[0] || ssid[32] || password[63] || strlen(password) < 8) return false;
    for (auto p = password; *p; ++p)
      if (*p < 32 || *p > 126) return false;
    return true;
  }
};

struct WifiProfiles {
  static constexpr int Max = 6;
  uint8_t version = 1, count = 0;
  char token[65] = "books";
  WifiEntry items[Max]{};
  bool booksOnly() const { return !strncmp(token, "books", sizeof(token)); }
  int index(const char* name) const {
    for (int i = 0; i < count; ++i)
      if (!strcmp(items[i].ssid, name)) return i;
    return -1;
  }
  bool valid() const {
    if (version != 1 || !count || count > Max || token[64] ||
        (!booksOnly() && strspn(token, "0123456789abcdef") != 64)) return false;
    for (int i = 0; i < count; ++i)
      if (!items[i].valid() || index(items[i].ssid) != i) return false;
    return true;
  }
  // New and manually selected networks take priority. A passive check never
  // writes preferences. A full list never evicts a password silently.
  bool put(WifiEntry entry) {
    if (!entry.valid()) return false;
    int at = index(entry.ssid);
    if (at < 0) {
      if (count == Max) return false;
      at = count++;
    }
    for (; at > 0; --at) items[at] = items[at - 1];
    items[0] = entry;
    return true;
  }
  bool provision(const NetworkKey& k) {
    if (!k.valid()) return false;
    WifiEntry e;
    strcpy(e.ssid, k.ssid);
    strcpy(e.password, k.password);
    if (!put(e)) return false;
    // Legacy companions expressly offer a books-only choice.
    memset(token, 0, sizeof(token));
    strcpy(token, k.token);
    return true;
  }
  bool erase(const char* name) {
    int at = index(name);
    if (at < 0) return false;
    for (int i = at; i + 1 < count; ++i) items[i] = items[i + 1];
    items[--count] = {};
    if (!count) *this = WifiProfiles{};
    return true;
  }
  template <typename Store> bool load(Store& s) {
    const auto size = s.getBytesLength("wifi");
    WifiProfiles next;
    if (size == sizeof(NetworkKey)) {
      NetworkKey old;
      if (s.getBytes("wifi", reinterpret_cast<uint8_t*>(&old), size) != size || !next.provision(old))
        return false;
    } else if (size != sizeof(next) ||
               s.getBytes("wifi", reinterpret_cast<uint8_t*>(&next), size) != size || !next.valid()) {
      return false;
    }
    *this = next;
    return true;
  }
  // A delayed test result belongs only to the selected live setup session.
  template <typename Store>
  bool saveTested(Store& s, const WifiEntry& entry, const char* selected, bool live, bool joined) {
    if (!live || !joined || !selected || strcmp(entry.ssid, selected)) return false;
    auto next = *this;
    return next.put(entry) && replace(s, next);
  }
  // One NVS blob. Leave the legacy blob alone until the owner makes a change.
  template <typename Store> bool replace(Store& s, const WifiProfiles& next) {
    if (!next.count) {
      if (!s.remove("wifi")) return false;
      *this = WifiProfiles{};
      return true;
    }
    if (!next.valid()) return false;
    if (!memcmp(this, &next, sizeof(next))) return true;
    if (s.putBytes("wifi", reinterpret_cast<const uint8_t*>(&next), sizeof(next)) != sizeof(next))
      return false;
    *this = next;
    return true;
  }
};

struct WifiSurvey {
  enum Kind : uint8_t { Unsupported, Open, Personal };
  struct Seen {
    char ssid[33]{};
    int8_t signal = -127;
    uint8_t channel = 0;
    Kind kind = Unsupported;
    bool known = false;
  };
  static constexpr int Max = 24;
  Seen rows[Max]{};
  int count = 0;
  int find(const char* name) const {
    for (int i = 0; i < count; ++i)
      if (!strcmp(rows[i].ssid, name)) return i;
    return -1;
  }
  static bool better(const Seen& a, const Seen& b) {
    if (a.known != b.known) return a.known;
    if ((a.kind == Personal) != (b.kind == Personal)) return a.kind == Personal;
    return a.signal > b.signal;
  }
  void add(const WifiProfiles& saved, const char* name, int signal, unsigned channel, Kind kind) {
    if (!name || !*name || strnlen(name, 33) > 32 || channel < 1 || channel > 14) return;
    for (auto p = name; *p; ++p)
      if (uint8_t(*p) < 32 || uint8_t(*p) == 127) return;
    Seen entry;
    strcpy(entry.ssid, name);
    entry.signal = std::clamp(signal, -127, 0);
    entry.channel = channel;
    entry.kind = kind;
    entry.known = kind == Personal && saved.index(name) >= 0;
    int at = find(name);
    if (at < 0 && count < Max) at = count++;
    else {
      if (at < 0) at = count - 1;
      if (!better(entry, rows[at])) return;
    }
    while (at && better(entry, rows[at - 1])) {
      rows[at] = rows[at - 1];
      --at;
    }
    rows[at] = entry;
  }
};

// Adapter owns the clock, scan and station driver. The original Wi-Fi time
// budget covers scanning and all joins combined, even when six are saved.
template <typename Station>
bool joinSaved(Station& station, const WifiProfiles& saved, unsigned budget) {
  if (!saved.count || station.stopped()) return false;
  if (saved.count == 1) return station.join(saved.items[0], 0, budget);
  WifiSurvey survey;
  bool scanned = station.scan(survey, saved);
  int matches = 0;
  for (int i = 0; i < survey.count; ++i)
    if (survey.rows[i].known) ++matches;
  if (!scanned || matches == 0) {
    // A directed attempt supports a hidden first network. Never select a
    // visible open / unsupported access point with a saved name.
    if (station.stopped() || station.elapsed() >= budget || survey.find(saved.items[0].ssid) >= 0)
      return false;
    return station.join(saved.items[0], 0, budget);
  }
  for (int i = 0; i < saved.count && !station.stopped(); ++i) {
    int row = survey.find(saved.items[i].ssid);
    if (row < 0 || !survey.rows[row].known) continue;
    unsigned now = station.elapsed();
    if (now >= budget) break;
    unsigned end = budget;
    if (--matches) end = now + std::min(4000u, (budget - now) / 2);
    if (station.join(saved.items[i], survey.rows[row].channel, end)) return true;
  }
  return false;
}
}  // namespace core
