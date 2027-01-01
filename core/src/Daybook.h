#pragma once
#include "Brief.h"
#include "FolioBuiltins.generated.h"
#include "FolioFiles.h"
#include "PhoneInstall.h"

namespace core {
class Daybook {
  using A = folio::Action;
  using Value = folio::Value;
  folio::Packet data, inbox;
  int personal = 0, firstPersonal = 0;
  A active;
  const char* title;
  int row = 0, briefPages = 1;
  bool sample = false;
  Brief::Index sections;
  int selection = -1;
  Value root() const { return data.root(); }
  int count() const {
    auto d = root();
    switch (active) {
      case A::Brief:
        return briefPages;
      case A::Calendar:
        return d["calls"].size() + d["events"].size();
      case A::Agents:
        return personal + d["agents"].size();
      case A::Mail:
        return d["emails"].size();
      case A::Custom:
        return d["page"]["rows"].size();
      default:
        return 1;
    }
  }
  Value entry() const {
    auto d = root();
    switch (active) {
      case A::Calendar: {
        int n = d["calls"].size();
        return row < n ? d["calls"][row] : d["events"][row - n];
      }
      case A::Agents:
        return fromPhone() ? inbox.root()["agents"][row - firstPersonal]
                           : d["agents"][firstPersonal ? row : row - personal];
      case A::Mail:
        return d["emails"][row];
      case A::Custom:
        return d["page"]["rows"][row];
      default:
        return {};
    }
  }

 public:
  bool fromPhone() const { return row >= firstPersonal && row < firstPersonal + personal; }
  Daybook(A a, const char* name) : active(a), title(name) {}
  const char* open(fb::FontChain& sans, fb::FontChain& body, bool linked = false) {
    const char* path = "/Folio/today.day.json";
    if (active == A::Agents && CardSnapshot::recover(PhoneInstall::notes) &&
        Storage.exists(PhoneInstall::notes) && inbox.file(PhoneInstall::notes, 4096) &&
        PhoneInstall::validNotes(inbox.root()))
      personal = inbox.root()["agents"].size();
    if (personal && !Storage.exists(path)) return nullptr;
    sample = !Storage.exists(path);
    if (sample && linked) return "Waiting for the first brief. Check About, then Sync for details.";
    if (!(sample ? data.embedded(folio::EXAMPLE) : data.file(path, 32768)) || !folio::dayValid(root()))
      return "Check /Folio/today.day.json on the card.";
    if (personal && !PhoneInstall::phoneFirst(folio::str(root()["date"]), root()["agents"].size(),
                                              folio::str(inbox.root()["date"])))
      firstPersonal = root()["agents"].size();
    if (active == A::Custom && !folio::same(title, folio::str(root()["page"]["title"])))
      return "The day file needs a page matching this shortcut.";
    if (active == A::Brief && root()["groups"].size()) {
      Brief::index(sections, root(), sans, body);
      briefPages = sections.pages;
    } else if (active == A::Brief)
      briefPages = Brief::layout(root(), sans, body);
    return nullptr;
  }
  bool choosing() const { return selection >= 0; }
  bool isExample() const { return sample; }
  int pageNumber() const { return row + 1; }
  int pages() const { return std::max(1, count()); }
  void key(Key key) {
    if (active == A::Brief) {
      if (sections.size) {
        const int current = sections.at(row);
        if (choosing()) {
          if (key == Key::Open || key == Key::Back) {
            if (key == Key::Open) row = sections.sections[selection].start;
            selection = -1;
          } else
            selection = move(selection, sections.size, key);
        } else if (key == Key::Open)
          selection = current;
        else if (key == Key::Up || key == Key::Down)
          row = sections.sections[move(current, sections.size, key)].start;
        else
          row = std::clamp(row + direction(key), 0, briefPages - 1);
        return;
      }
      // Stop on the last page so an extra tap cannot skip past it.
      if (key == Key::Open)
        row = (row + 1) % briefPages;
      else
        row = std::clamp(row + direction(key), 0, briefPages - 1);
    } else if (key != Key::Open)
      row = move(row, count(), key);
  }
  void paint(Canvas& c, const char* back = "Apps") {
    using folio::str;
    char buf[108], date[36];
    auto d = fromPhone() ? inbox.root() : root();
    if (choosing()) {
      pageTitle(c, "Brief sections");
      snprintf(buf, sizeof(buf), "%d / %d", selection + 1, sections.size);
      c.text(24, 178, 20, "Side keys skip sections", 320, 1, true);
      c.text(350, 178, 20, buf, 105, 1, true, true);
      const int from = selection / 7 * 7;
      for (int i = from; i < std::min(from + 7, sections.size); i++) {
        const auto& entry = sections.sections[i];
        const int top = 202 + (i - from) * 74;
        c.text(38, top + 42, 23, entry.title, 345, 1, true);
        if (entry.group >= 0) {
          snprintf(buf, sizeof(buf), "%d", int(d["groups"][entry.group]["rows"].size()));
          c.text(388, top + 42, 21, buf, 52, 1, false, true);
        }
        if (i == selection) c.outline(22, top, 436, 65);
      }
      return c.hints("Open", "Back");
    }
    pageTitle(c, title);
    DeviceInfo stamp;
    sscanf(str(d["date"]), "%d-%d-%d", &stamp.year, &stamp.month, &stamp.day);
    stamp.date(date, sizeof(date));
    snprintf(buf, sizeof(buf), "%s  ·  %s%s",
             fromPhone() ? "Phone"
             : sample    ? "Sample"
                         : str(d["source"]),
             sample && stamp.valid() ? date : str(d["date"]), d["partial"].as<bool>() ? "  ·  Partial" : "");
    if (sections.size) {
      auto entry = sections.sections[sections.at(row)];
      if (row) {
        c.text(25, 182, 22, entry.title, 313, 1, true);
        Brief::section(d, entry.group, c.fonts, c.prose ? *c.prose : c.fonts, &c, row - entry.start);
      } else {
        if (d["omitted"].as<int>())
          snprintf(buf, sizeof(buf), "Partial · %d more online", d["omitted"].as<int>());
        c.text(25, 182, 20, buf, 307, 1, true);
        Brief::paint(c, d, 0);
      }
      snprintf(buf, sizeof(buf), "%d / %d", row + 1, briefPages);
      c.text(336, 182, 19, buf, 120, 1, true, true);
      return c.hints("Groups", back, row ? "Prev" : nullptr, row + 1 < briefPages ? "Next" : nullptr);
    }
    c.text(25, 182, 21, buf, 430, 1, true);
    if (active == A::Brief)
      Brief::paint(c, d, row);
    else if (active == A::Weather) {
      const char* s = str(d["weather"]);
      c.text(24, 250, 23, "FORECAST");
      c.text(24, 310, 32, *s ? s : "No update in this brief.", 432, 9, true, false, true);
    } else if (!count())
      c.text(24, 255, 27, "No items in this brief.");
    else {
      auto v = entry();
      int baseline = c.text(24, 240, 22, str(v["time"]), 432, 3);
      baseline = c.text(24, baseline + 22, 27, str(v["name"]), 432, 5, true);
      c.text(24, baseline + 20, 22, str(v["detail"]), 432, 1 + (725 - baseline - 20) / 28, false, false,
             true);
    }
    const bool multiple = pages() > 1;
    c.hints(active == A::Brief && multiple ? (pageNumber() == pages() ? "First" : "Next") : nullptr, back,
            multiple && (active != A::Brief || row > 0) ? "Prev" : nullptr,
            multiple && (active != A::Brief || row + 1 < pages()) ? "Next" : nullptr);
    if (pages() > 1) {
      snprintf(buf, sizeof(buf), "%d / %d", pageNumber(), pages());
      c.text(359, 182, 20, buf, 106, 1, true, true);
    }
  }
};
}  // namespace core
