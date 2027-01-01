#pragma once
#include "DayTransfer.h"
#include "PhoneInstall.h"

namespace core {
// Keep a few lines between repaints. Never hold the day packet open while
// reading a book or using an app, and never substitute the example day.
struct TodayPreview {
  unsigned revision = ~0u;
  unsigned groups = 0;
  bool available = false, partial = false, damaged = false;
  char date[11]{}, agentDay[11]{}, priority[331]{}, event[418]{}, mail[271]{}, agent[271]{}, weather[211]{};

  void invalidate() { revision = ~0u; }
  void refresh() {
    if (revision == DayTransfer::version()) return;
    revision = DayTransfer::version();
    available = partial = damaged = false;
    groups = 0;
    date[0] = agentDay[0] = priority[0] = event[0] = mail[0] = agent[0] = weather[0] = 0;
    using folio::str;
    const char* path = "/Folio/today.day.json";
    if (Storage.exists(path)) {
      folio::Packet data;
      if (data.file(path, 32768) && folio::dayValid(data.root())) {
        auto d = data.root();
        available = true;
        groups = d["groups"].size();
        partial = d["partial"].as<bool>();
        snprintf(date, sizeof(date), "%s", str(d["date"]));
        snprintf(priority, sizeof(priority), "%s", str(d["priority"]));
        snprintf(weather, sizeof(weather), "%s", str(d["weather"]));
        auto row = d["calls"].size() ? d["calls"][0] : d["events"][0];
        const auto* time = str(row["time"]);
        snprintf(event, sizeof(event), "%s%s%s", time, *time ? "  " : "", str(row["name"]));
        snprintf(mail, sizeof(mail), "%s", str(d["emails"][0]["name"]));
        snprintf(agent, sizeof(agent), "%s", str(d["agents"][0]["name"]));
        if (*agent) strcpy(agentDay, date);
      } else
        damaged = true;
    }
    if (CardSnapshot::recover(PhoneInstall::notes) && Storage.exists(PhoneInstall::notes)) {
      folio::Packet notes;
      if (notes.file(PhoneInstall::notes, 4096) && PhoneInstall::validNotes(notes.root()) &&
          PhoneInstall::phoneFirst(date, *agent != 0, str(notes.root()["date"]))) {
        snprintf(agentDay, sizeof(agentDay), "%s", str(notes.root()["date"]));
        snprintf(agent, sizeof(agent), "%s", str(notes.root()["agents"][0]["name"]));
      }
    }
  }
};
}  // namespace core
