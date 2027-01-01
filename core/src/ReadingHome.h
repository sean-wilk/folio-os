#pragma once
#include "Chrome.h"
#include "FolioScenes.generated.h"
#include "Icons.h"
#include "Inbox.h"
#include "Library.h"

namespace core {
class ReadingHome {
  enum class View { Home, Files, Help, Shares };
  View view = View::Home;
  int row = 0;
  struct Last {
    char path[192]{}, title[160]{}, author[128]{};
    uint32_t percent = 0;
  } last;
  folio::Record<Last> record;
  int recent = 0;
  static void link(Canvas& c, int y, folio::Action a, const char* name, const char* hint, bool active) {
    const auto* icon = ICONS[int(a)];
    for (int i = 0; i < 13; i++)
      for (int j = 0; j < 13; j++)
        if (icon[i] & (1 << (12 - j))) c.box(40 + j * 2, y + 32 + i * 2, 2, 2);
    c.text(86, y + 54, 27, name, 232, 1, true);
    c.text(321, y + 52, 20, hint, 126, 1, false, true);
    if (active) c.rounded(24, y, 432, 90);
  }

 public:
  Inbox inbox;
  int recentIndex() const { return recent; }
  bool hasBook() const { return last.path[0] != 0; }
  const char* title(const Library& lib) const { return last.title[0] ? last.title : lib.name(recent); }
  const char* author() const { return last.author; }
  unsigned percent() const { return last.percent; }
  bool atHome() const { return view == View::Home; }
  bool inFiles() const { return view == View::Files; }
  void begin(const Library& lib) {
    inbox.begin();
    Last saved{};
    if (!record.load("recent", 1, saved) || saved.percent > 100 || saved.path[191] || saved.title[159] ||
        saved.author[127])
      return;
    for (int i = 0; i < lib.count(); i++)
      if (!strcmp(lib.path(i), saved.path)) {
        recent = i;
        last = saved;
        break;
      }
  }
  void rescan(const Library& lib) {
    recent = 0;
    last = {};
    begin(lib);
    if (!last.path[0]) record.save(last);
  }
  void remember(const Library& lib) {
    auto* reader = lib.current();
    if (!reader || !reader->count() || !reader->chapters()) return;
    inbox.bookOpened();
    recent = lib.selection();
    snprintf(last.path, sizeof(last.path), "%s", lib.path(recent));
    snprintf(last.title, sizeof(last.title), "%s", reader->title() ? reader->title() : "");
    snprintf(last.author, sizeof(last.author), "%s", reader->author() ? reader->author() : "");
    auto pos = reader->position();
    last.percent = (100 * pos.spine + 100 * (pos.page + 1) / reader->count()) / reader->chapters();
    record.save(last);
  }
  void key(Key k, Library& lib, fb::FontChain& fonts, SleepArt& sleep, fb::FontChain& body) {
    if (lib.current()) {
      if (k == Key::Back) remember(lib);
      lib.key(k, fonts);
      if (!lib.current() && view == View::Files) lib.browse();
    } else if (view == View::Files) {
      if (k == Key::Back)
        view = View::Home;
      else
        lib.browseKey(k, fonts);
    } else if (view == View::Shares) {
      if (!inbox.key(k, body, sleep)) view = View::Home;
    } else if (view == View::Help) {
      if (k == Key::Back || k == Key::Open) view = View::Home;
    } else if (k == Key::Open) {
      if (row == 3) {
        inbox.open();
        view = View::Shares;
      } else if (row == 2 || !lib.count())
        view = View::Help;
      else if (row == 1) {
        lib.openShelf();
        view = View::Files;
      } else {
        lib.select(recent);
        lib.key(k, fonts);
        if (!lib.current()) {
          lib.browse();
          view = View::Files;
        }
      }
    } else if (k != Key::Back)
      row = move(row, 4, k);
  }
  void paint(Canvas& c, const DeviceInfo& info, bool readingFirst, Library& lib) {
    if (lib.current() || view == View::Files) {
      lib.paint(c, info);
      return;
    }
    info.status(c);
    if (view == View::Shares) {
      inbox.paint(c);
      return;
    }
    if (view == View::Help) {
      pageTitle(c, "Add books");
      c.text(25, 223, 27, "EPUB and TXT", 430, 1, true);
      c.text(25, 289, 26,
             "Turn the reader off. Use a card adapter to copy your books into "
             "/Books or the top folder of the "
             "microSD card. Reinsert the card and restart Folio.",
             430, 12, false, false, true);
      c.hints("Reading", "Reading", nullptr, nullptr);
      return;
    }
    tabs(c, 60, true, readingFirst);
    bool saved = last.path[0] != 0;
    c.text(24, 186, 21, saved ? "CONTINUE READING" : "START READING", 432, 1, true);
    if (lib.count()) {
      // Generated cover when no embedded cover has been decoded.
      const auto* art = SCENES[recent % 6];
      c.box(42, 231, 122, 171);
      c.box(44, 233, 118, 167, true);
      const char* title = last.title[0] ? last.title : lib.name(recent);
      if (!lib.drawCover(c, recent, 47, 234)) {
        for (int y = 0; y < 84; ++y)
          for (int x = 0; x < 118; ++x) {
            int px = 110 + x * 3, py = 2 + y * 3;
            if (art[py * 60 + (px >> 3)] & (128 >> (px & 7))) c.pixel(44 + x, 316 + y);
          }
        c.text(51, 257, 17, title, 105, 3, true, false, true);
      }
      c.text(184, 260, 30, title, 253, 2, true, false, true);
      const char* format = !strcasecmp(strrchr(lib.path(recent), '.'), ".txt") ? "TXT" : "EPUB";
      c.text(184, 333, 22, last.author[0] ? last.author : format, 249);
      c.box(184, 355, 250, 8);
      c.box(185, 356, 248, 6, true);
      c.box(185, 356, 248 * last.percent / 100, 6);
      char progress[32];
      snprintf(progress, sizeof(progress), "~%u%% read", unsigned(last.percent));
      c.text(184, 394, 20, saved ? progress : "Open book", 252);
    } else {
      c.text(44, 279, 30, "Your library is empty", 389, 1, true);
      c.text(44, 340, 24, "OK   How to add books", 389);
    }
    if (!row && lib.count()) c.box(42, 231, 122, 171, true);
    if (!row)
      c.rounded(24, 211, 432, 212);
    else {
      c.rule(211);
      c.rule(421);
    }
    char count[22];
    snprintf(count, sizeof(count), "%d book%s", lib.count(), lib.count() == 1 ? "" : "s");
    link(c, 436, folio::Action::Library, "My library", count, row == 1);
    link(c, 535, folio::Action::Files, "Add books", "microSD", row == 2);
    link(c, 634, folio::Action::Mail, "Inbox", "Phone", row == 3);
    if (lib.error())
      c.footer(lib.error());
    else
      c.hints("Open", "Apps");
  }
};
}  // namespace core
