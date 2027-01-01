#pragma once
#include "FolioApps.h"
#include "FolioBuiltins.generated.h"
#include "Inbox.h"

namespace core {
struct PhoneInstall {
  static constexpr const char* shelf = "/Folio/apps.json";
  static constexpr const char* live = "/Folio/edition.json";
  // A delivery can mark a tab, never change the page a person is reading.
  inline static char arrival[19]{};
  inline static bool focus = false;
  static bool validEdition(folio::Value v) {
    if (v.size() != 5 || !folio::same(folio::str(v["format"]), "folio.live/1") ||
        !folio::line(v["name"], 20) || !folio::line(v["source"], 48) || !folio::line(v["at"], 20) ||
        !v["rows"].size() || !folio::rows(v["rows"], 8))
      return false;
    for (auto row : v["rows"].as<folio::Array>())
      if (row.size() != 3 || !row["time"].is<const char*>() || !row["detail"].is<const char*>()) return false;
    return true;
  }
  static constexpr const char* notes = "/Folio/agents.json";
  // Both dates are validated ISO calendar days. Local decisions break a tie.
  static bool phoneFirst(const char* day, bool hasAgents, const char* phoneDay) {
    return !hasAgents || strcmp(phoneDay, day) >= 0;
  }
  static bool validNotes(folio::Value v) {
    if (v.size() != 3 || !folio::same(folio::str(v["format"]), "folio.agent/1") ||
        !folio::calendarDate(v["date"]) || !v["agents"].size() || !folio::rows(v["agents"], 3))
      return false;
    for (auto row : v["agents"].as<folio::Array>())
      if (row.size() != 3 || !row["time"].is<const char*>() || !row["detail"].is<const char*>()) return false;
    return true;
  }
  static const char* install(folio::Value app) {
    if (!folio::identifier(app["id"]) || !folio::same(folio::str(app["format"]), "folio.app/1") ||
        folio::lookup(folio::str(app["icon"]), icons, 6) < 0)
      return "invalid";
    char scratch[320];
    folio::Packet base;
    if (!CardSnapshot::recover(shelf) ||
        !(Storage.exists(shelf) ? base.file(shelf, 65536) : base.embedded(folio::SHELF)) ||
        !folio::Mini::valid(base.root(), scratch))
      return "card";
    auto list = base.root()["apps"].as<folio::Array>();
    for (auto existing : list)
      if (existing["id"] == app["id"]) return existing == app ? "installed" : "duplicate";
    if (list.size() >= 12) return "full";
    folio::Arena arena;
    JsonDocument next(&arena);
    if (!next.set(base.root()) || !next["apps"].as<JsonArray>().add(app) || next.overflowed()) return "full";
    if (!folio::Mini::valid(next.as<folio::Value>(), scratch)) return "invalid";
    size_t n = measureJson(next);
    if (n > 65536) return "full";
    auto out = HalMemory::allocatePsram(n + 1);
    if (!out || serializeJson(next, reinterpret_cast<char*>(out.get()), n + 1) != n) return "full";
    // The whole shelf must still fit the interpreter's nesting and memory
    // limits.
    folio::Packet verify;
    if (!verify.parse(reinterpret_cast<const char*>(out.get()), n) ||
        !folio::Mini::valid(verify.root(), scratch))
      return "invalid";
    return CardSnapshot{shelf, "/Folio/apps.json.tmp", out.get(), unsigned(n)}.publish() ? "installed"
                                                                                         : "card";
  }
  static constexpr const char* icons[] = {"cup", "book", "bag", "leaf", "star", "flag"};
  static const char* save(char type, const uint8_t* bytes, unsigned n) {
    folio::Packet doc;
    if (!bytes || !n || n > 32768 || !doc.parse(reinterpret_cast<const char*>(bytes), n)) return "invalid";
    if (!Storage.ensureDirectoryExists("/Folio")) return "card";
    if (type == 'R')
      return folio::same(folio::str(doc.root()["format"]), "folio.clip/1") ? Inbox::save(doc.root(), bytes, n)
                                                                           : "invalid";
    if (type == 'A' && n <= 16384) {
      const bool edition = validEdition(doc.root());
      if (edition) {
        CardSnapshot snap{live, "/Folio/edition.json.tmp", bytes, n};
        if (!CardSnapshot::recover(live) || (!snap.matches(live) && !snap.publish())) return "card";
      } else {
        const char* result = install(doc.root());
        if (!folio::same(result, "installed")) return result;
      }
      snprintf(arrival, sizeof(arrival), "%s", edition ? "#edition" : folio::str(doc.root()["id"]));
      focus = true;
      return "installed";
    }
    if (type != 'N' || n > 4096 || !validNotes(doc.root())) return "invalid";
    CardSnapshot snap{notes, "/Folio/agents.json.tmp", bytes, n};
    return CardSnapshot::recover(notes) && (snap.matches(notes) || snap.publish()) ? "updated" : "card";
  }
};
}  // namespace core
