#pragma once
#include "DayTransfer.h"
#include "Inbox.h"
#include "Updates.h"

namespace core {
// B contains the feed issue time in big-endian UTC seconds, then one reduced
// day. It cannot set the clock, provision the network or install an app.
inline bool saveBrief(const uint8_t* bytes, size_t length, uint8_t scope, uint32_t now, uint32_t& revision,
                      DayTransfer& transfer) {
  if (!(scope & Delivery::Brief) || length <= 4 || length > 32768 || !WallClock::stamp(now)) return false;
  uint32_t issued = 0;
  for (int i = 0; i < 4; i++) issued = (issued << 8) | bytes[i];
  if (!WallClock::stamp(issued) || issued <= revision || issued > now + 120 || issued + 1800 < now)
    return false;
  folio::Packet doc;
  if (!doc.parse(reinterpret_cast<const char*>(bytes + 4), length - 4)) return false;
  auto day = doc.root();
  if (!folio::same(folio::str(day["source"]), "service") ||
      (!(scope & Delivery::Weather) && !day["weather"].isNull()))
    return false;
  std::tm uk{};
  if (!WallClock::local(issued, WallClock::London, uk)) return false;
  char date[32];
  snprintf(date, sizeof(date), "%04d-%02d-%02d", uk.tm_year + 1900, uk.tm_mon + 1, uk.tm_mday);
  if (!folio::same(folio::str(day["date"]), date) || !transfer.save(bytes + 4, length - 4)) return false;
  revision = issued;
  return true;
}
inline const char* saveArticle(const uint8_t* bytes, size_t length) {
  folio::Packet doc;
  if (!length || length > 4096 || !doc.parse(reinterpret_cast<const char*>(bytes), length) ||
      !doc.root()["text"].is<const char*>())
    return "invalid";
  if (!Storage.ensureDirectoryExists("/Folio")) return "card";
  return Inbox::save(doc.root(), bytes, length, true);
}
}  // namespace core
