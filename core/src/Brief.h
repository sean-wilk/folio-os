#pragma once
#include "Chrome.h"
#include "FolioFiles.h"

namespace core {
// The overview mirrors the five enabled highlights in the simulator. The detail
// sheets are measured from real text and font metrics; empty groups add no pages.
class Brief {
  using Value = folio::Value;
  // Cap digest excerpts at two lines. Reserve space for all five labels and
  // separators even if every excerpt needs both lines.
  static bool moreThanTwo(fb::FontChain& font, const char* s) {
    for (int i = 0; i < 2 && *s; ++i) s = Canvas::fit(font, s, 30, 429, 0, true).next;
    return *s;
  }
  static void highlight(Canvas& c, int& y, const char* label, const char* text) {
    if (!*text) return;
    c.text(25, y, 20, label, 430, 1, true);
    y += 31;
    auto& font = c.prose ? *c.prose : c.fonts;
    for (int i = 0; i < 2 && *text; ++i) {
      auto line = Canvas::fit(font, text, 30, 429, 0, true);
      if (i == 1 && *line.next) {
        line = Canvas::fit(font, text, 30, 398, 0, false);
        c.run(font, 25, y, 30, text, line.next);
        c.text(25 + line.width, y, 30, "…", 32, 1, false, false, true);
      } else
        c.run(font, 25, y, 30, text, line.next);
      y += 31;
      text = line.next;
    }
    c.box(25, y - 12, 430, 1);
    y += 14;
  }

 public:
  struct Flow {
    fb::FontChain& sans;
    fb::FontChain& prose;
    Canvas* canvas;
    int wanted;
    int page = 0, top = 0;
    bool visible() const { return canvas && wanted == page; }
    void next() {
      ++page;
      top = 207;
    }
    void line(const char* s, int size, bool label) {
      auto& font = label ? sans : prose;
      auto flags = uint8_t(label ? fb::StyleBold : 0);
      while (*s) {
        if (top + size + 5 > 730) next();
        auto span = Canvas::fit(font, s, size, 430, flags, true);
        if (visible()) canvas->run(font, 25, top + size, size, s, span.next, flags);
        top += size + 6;
        s = span.next;
      }
    }
    void entries(Value rows, const char* label) {
      using folio::str;
      for (Value v : rows.as<folio::Array>()) {
        const auto time = str(v["time"]);
        char caption[320];
        snprintf(caption, sizeof(caption), "%s%s%s", label, *label && *time ? "   ·   " : "", time);
        if (top + 100 > 730) next();
        if (*caption) line(caption, 19, true);
        line(str(v["name"]), 30, false);
        line(str(v["detail"]), 26, false);
        if (visible() && top < 726) canvas->box(25, top + 8, 430, 1);
        top += 23;
      }
    }
  };

  // Section offsets are measured once on open. Reflow just the chosen section on each turn.
  struct Index {
    struct Section {
      const char* title;
      int start, group;
    };
    Section sections[37]{};
    int size = 0, pages = 0;
    void append(const char* label, int group, int n) {
      if (n && size < 37) {
        sections[size++] = {label, pages, group};
        pages += n;
      }
    }
    int at(int row) const {
      for (int n = size - 1; n >= 0; n--)
        if (row >= sections[n].start) return n;
      return 0;
    }
  };
  static int section(Value d, int part, fb::FontChain& sans, fb::FontChain& prose, Canvas* c = nullptr,
                     int wanted = -1) {
    Flow flow{sans, prose, c, wanted, 0, 200};
    if (part >= 0)
      flow.entries(d["groups"][part]["rows"], "");
    else if (part == -1) {
      flow.entries(d["calls"], "CALL");
      flow.entries(d["events"], "ALSO TODAY");
    } else if (part == -2)
      flow.entries(d["agents"], "NEEDS YOU");
    else if (part == -3)
      flow.entries(d["emails"], "MAIL");
    else if (part == -4) {
      flow.line(folio::str(d["priority"]), 30, false);
      flow.top += 18;
      flow.line(folio::str(d["weather"]), 26, false);
    }
    return flow.page + 1;
  }
  static void index(Index& out, Value d, fb::FontChain& sans, fb::FontChain& prose) {
    out = {};
    out.append("Highlights", -5, 1);
    auto add = [&](const char* title, int part) { out.append(title, part, section(d, part, sans, prose)); };
    if (moreThanTwo(prose, folio::str(d["priority"])) || moreThanTwo(prose, folio::str(d["weather"])))
      add("Focus & weather", -4);
    int i = 0;
    for (auto group : d["groups"].as<folio::Array>()) add(folio::str(group["title"]), i++);
    if (d["calls"].size() || d["events"].size()) add("Calendar", -1);
    if (d["agents"].size()) add("Agents", -2);
    if (d["emails"].size()) add("Mail", -3);
  }
  static int layout(Value d, fb::FontChain& sans, fb::FontChain& prose, Canvas* canvas = nullptr,
                    int wanted = -1) {
    Flow flow{sans, prose, canvas, wanted};
    // Longer priorities and forecasts also get a full reading view.
    if (moreThanTwo(prose, folio::str(d["weather"])) || moreThanTwo(prose, folio::str(d["priority"]))) {
      flow.next();
      for (auto key : {"priority", "weather"}) {
        const char* value = folio::str(d[key]);
        if (!*value) continue;
        flow.line(folio::same(key, "weather") ? "WEATHER" : "PRIORITY", 19, true);
        flow.line(value, 30, false);
        flow.top += 21;
      }
    }
    if (d["calls"].size() || d["events"].size()) {
      flow.next();
      flow.entries(d["calls"], "CALENDAR");
      flow.entries(d["events"], "ALSO TODAY");
    }
    if (d["emails"].size() || d["agents"].size()) {
      flow.next();
      flow.entries(d["agents"], "NEEDS YOU");
      flow.entries(d["emails"], "MAIL");
    }
    return flow.page + 1;
  }
  static void paint(Canvas& c, Value d, int row) {
    if (row) {
      layout(d, c.fonts, c.prose ? *c.prose : c.fonts, &c, row);
      return;
    }
    using folio::str;
    char buf[432];
    int y = 228;
    highlight(c, y, "PRIORITY", str(d["priority"]));
    highlight(c, y, "WEATHER", str(d["weather"]));
    auto event = d["calls"].size() ? d["calls"][0] : d["events"][0];
    if (!event.isNull()) {
      const auto time = str(event["time"]);
      snprintf(buf, sizeof(buf), "%s%s%s", time, *time ? " " : "", str(event["name"]));
      highlight(c, y, "CALENDAR", buf);
    }
    if (auto n = d["agents"].size()) {
      snprintf(buf, sizeof(buf), "NEEDS YOU  ·  %u", unsigned(n));
      highlight(c, y, buf, str(d["agents"][0]["name"]));
    }
    if (auto n = d["emails"].size()) {
      auto first = d["emails"][0];
      auto detail = str(first["detail"]);
      snprintf(buf, sizeof(buf), "MAIL  ·  %u", unsigned(n));
      highlight(c, y, buf, *detail ? detail : str(first["name"]));
    }
    if (y == 228) c.text(25, 252, 26, "No highlights shared.");
  }
};
}  // namespace core
