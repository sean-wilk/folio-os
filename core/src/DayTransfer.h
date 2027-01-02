#pragma once
#include "CardSnapshot.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace core {
// Fixed path only. No general-purpose card access, file reads back to USB
// or device commands. Keep the old snapshot until the new file is complete.
class DayTransfer {
  static inline unsigned revision = 0;
  static constexpr const char* Target = "/Folio/today.day.json";
  static constexpr const char* Stage = "/Folio/today.day.json.tmp";
  static constexpr unsigned Limit = 32768;
  HalMemory::PsramBuffer buffer;
  unsigned expected = 0, received = 0;
  uint32_t checksum = 0, last = 0;
  char header[64]{}, response[72]{};
  unsigned used = 0;
  bool discard = false;

  static bool reduced(folio::Value root) {
    if (!folio::dayValid(root)) return false;
    for (auto pair : root.as<JsonObjectConst>()) {
      const char* key = pair.key().c_str();
      if (!strcmp(key, "format") || !strcmp(key, "date") || !strcmp(key, "source") ||
          !strcmp(key, "partial") || !strcmp(key, "priority") || !strcmp(key, "weather") ||
          !strcmp(key, "groups") || !strcmp(key, "omitted"))
        continue;
      if (strcmp(key, "calls") && strcmp(key, "events") && strcmp(key, "agents") && strcmp(key, "emails"))
        return false;
      for (auto row : pair.value().as<folio::Array>())
        for (auto member : row.as<JsonObjectConst>()) {
          const char* name = member.key().c_str();
          if (strcmp(name, "name") && strcmp(name, "time") && strcmp(name, "detail")) return false;
        }
    }
    return true;
  }
  const char* finish() {
    folio::Fingerprint sum;
    sum.write(buffer.get(), received);
    if (sum.code != checksum) return error("checksum");
    folio::Packet doc;
    if (!doc.parse(reinterpret_cast<const char*>(buffer.get()), received) || !reduced(doc.root()))
      return error("invalid");
    auto root = doc.root();
    if (!*folio::str(root["priority"]) && !*folio::str(root["weather"]) && !root["calls"].size() &&
        !root["events"].size() && !root["emails"].size() && !root["agents"].size() && !root["groups"].size())
      return error("invalid");
    if (!Storage.ensureDirectoryExists("/Folio") || !recover()) return error("card");
    CardSnapshot snapshot{Target, Stage, buffer.get(), expected};
    if (!snapshot.matches(Target)) {
      if (Storage.exists(Target)) {
        folio::Packet old;
        if (!old.file(Target, Limit) || !folio::dayValid(old.root())) return error("card");
        if (strcmp(folio::str(root["date"]), folio::str(old.root()["date"])) < 0) return error("older");
      }
      if (!snapshot.publish()) return error("card");
      ++revision;
    }
    snprintf(response, sizeof(response), "FOLIO DAY SAVED %08x", unsigned(checksum));
    reset();
    return response;
  }
  void reset() {
    buffer.reset();
    used = expected = received = 0;
    discard = false;
  }
  const char* error(const char* why) {
    reset();
    snprintf(response, sizeof(response), "FOLIO DAY ERROR %s", why);
    return response;
  }
  const char* next() {
    snprintf(response, sizeof(response), "FOLIO DAY NEXT %u", received);
    return response;
  }
  const char* command(bool available) {
    if (!strcmp(header, "FOLIO DAY?")) return available ? "FOLIO DAY READY" : error("busy");
    if (strncmp(header, "FOLIO DAY ", 10)) return nullptr;
    if (!available) return error("busy");
    unsigned n = 0, value = 0;
    char suffix;
    if (sscanf(header + 10, "%5u %8x%c", &n, &value, &suffix) != 2 || !n || n > Limit) return error("length");
    char normal[40];
    snprintf(normal, sizeof(normal), "FOLIO DAY %u %08x", n, value);
    if (strcmp(header, normal)) return error("length");
    buffer = HalMemory::allocatePsram(n);
    if (!buffer) return error("card");
    expected = n;
    checksum = value;
    return next();
  }

 public:
  static unsigned version() { return revision; }
  // Bluetooth and HTTPS hand over only complete messages on the foreground thread.
  bool save(const uint8_t* data, unsigned n) {
    if (!data || !n || n > Limit || active()) return false;
    reset();
    buffer = HalMemory::allocatePsram(n);
    if (!buffer) return false;
    memcpy(buffer.get(), data, n);
    expected = received = n;
    folio::Fingerprint sum;
    sum.write(data, n);
    checksum = sum.code;
    return !strncmp(finish(), "FOLIO DAY SAVED ", 16);
  }
  static bool recover() { return CardSnapshot::recover(Target); }
  bool active() const { return expected != 0; }
  const char* poll(uint32_t now, bool available) {
    if (active() && !available) return error("busy");
    if ((active() || used || discard) && now - last > 5000) {
      if (active()) return error("timeout");
      reset();
    }
    return nullptr;
  }
  using GameQuery = const char* (*)(const char*);
  const char* accept(uint8_t b, uint32_t now, bool available, GameQuery query = nullptr) {
    last = now;
    if (active()) {
      if (!available) return error("busy");
      buffer[received++] = b;
      if (received == expected) return finish();
      return received % 64 == 0 ? next() : nullptr;
    }
    if (b == '\n') {
      header[used] = 0;
      bool skip = discard;
      used = 0;
      discard = false;
      if (skip) return nullptr;
      // Share only the ASCII header parser. Binary DAY bytes can never
      // request a timing record, even if they contain a complete command.
      if (query && !strncmp(header, "FOLIO GAME?", 11) && (!header[11] || header[11] == ' '))
        return query(header + 11);
      return command(available);
    }
    if (b < 32 || b > 126 || used >= sizeof(header) - 1)
      discard = true;
    else if (!discard)
      header[used++] = char(b);
    return nullptr;
  }
};
}  // namespace core
