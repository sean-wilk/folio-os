#pragma once
#include "Daily.h"
#include "ReadingHome.h"
#include "TodayPreview.h"
#include "ReadingTools.h"
#include "AppsTab.h"

namespace core {
// Navigation belongs to the reader. Installed apps, settings and the phone
// share the same controllers in both layouts, including their saved state.
class Homes {
  using A = folio::Action;
  enum class Page { Read, Today, Apps, Games, Menu, Customise, GamesList, Count };
  Daily& daily;
  ReadingHome& books;
  Library& library;
  Inbox& inbox;
  TodayPreview brief;
  ReadingTools tools;
  AppsTab apps;
  int editionPage = -1, editionTotal = 0;
  bool readingEdition() const { return editionPage >= 0; }
  int layoutEdition(fb::FontChain& font, fb::FontChain& body, Canvas* target = nullptr) const {
    Brief::Flow flow{font, body, target, editionPage, 0, 207};
    flow.entries(apps.snapshot()["rows"], "");
    return flow.page + 1;
  }
  void drawEdition(Canvas& c) const {
    const auto d = apps.snapshot();
    pageTitle(c, folio::str(d["name"]));
    c.text(25, 174, 20, folio::str(d["source"]), 430, 1, true);
    c.text(25, 199, 18, folio::str(d["at"]), 300);
    char page[24];
    snprintf(page, sizeof(page), "%d / %d", editionPage + 1, editionTotal);
    c.text(339, 199, 18, page, 116, 1, true, true);
    layoutEdition(c.fonts, c.prose ? *c.prose : c.fonts, &c);
    c.hints(editionTotal > 1 ? (editionPage + 1 == editionTotal ? "First" : "Next") : nullptr, "Apps",
            editionPage ? "Prev" : nullptr, editionPage + 1 < editionTotal ? "Next" : nullptr);
  }
  // Older cards used bit 1 to opt into Games. The four-tab layout is now
  // the default, with an independent opt-out that keeps the other choices.
  enum Preference : uint32_t { Classic = 1, StartToday = 4, HideGames = 8 };
  uint32_t settings = 0;
  folio::Record<uint32_t> preferences;
  Page page = Page::Read, section = Page::Read;
  static constexpr int MenuRows = 8;
  int cursors[int(Page::Count)]{};
  bool files = false, shares = false;
  const char* problem = nullptr;
  int& cursor() { return cursors[int(page)]; }
  int cursor() const { return cursors[int(page)]; }
  bool games() const { return !(settings & HideGames); }
  int sections() const { return games() ? 4 : 3; }
  bool top() const { return page <= Page::Games; }
  bool browsing() const {
    return !readingEdition() && !tools.active() && daily.atHome() && !daily.sync.visible && !files &&
           !shares && !library.current();
  }
  bool save(uint32_t value) {
    if (!preferences.save(value)) return false;
    settings = value;
    return true;
  }
  struct ReadChoices {
    const Inbox::Item* lead;
    const Inbox::Item* story;
    // A book and a story can exchange places, but never show one article twice.
    bool secondBook;
  };
  ReadChoices choices() const {
    auto* lead = inbox.article(true);
    if (!lead && !library.count()) lead = inbox.article(false);
    return {lead, inbox.article(false, lead), lead && library.count() > 0};
  }
  bool playingList() const { return page == Page::Games || page == Page::GamesList; }
  bool appList() const { return page == Page::Apps || playingList(); }
  int todayCount() const {
    const int phone = (daily.sync.mask & Delivery::Notifications) ? 1 : 0;
    if (brief.available) return 5 + phone;
    return 1 + phone + int(*brief.agent != 0) + int(daily.weather.latest.valid());
  }
  int size() const {
    switch (page) {
      case Page::Read:
        return inbox.size(true) ? 6 : 5;
      case Page::Today:
        return todayCount();
      case Page::Apps:
        return apps.size();
      case Page::Count:
        return 0;
      case Page::Games:
      case Page::GamesList:
        return std::max(2, apps.size());
      case Page::Menu:
        return MenuRows + daily.pins.list.count;
      case Page::Customise:
        return 4;
    }
    return 0;
  }
  void refresh() {
    if (page == Page::Read) inbox.refresh();
    if (page == Page::Today) brief.refresh();
    if (appList()) {
      apps.enter(playingList());
      cursor() = apps.arrival(cursor());
    }
    if (cursor() >= size()) cursor() = 0;
  }
  void sync() {
    auto& panel = daily.sync;
    panel.visible = true;
    panel.row = 0;
    if (!panel.pairing) panel.key(Key::Open);
  }
  void openRead(fb::FontChain& font, fb::FontChain& body) {
    auto pair = choices();
    int i = cursor();
    if (i == size() - 1) {
      tools.open();
      return;
    }
    if (i == 0 || i == 1) {
      if ((i == 0 && !pair.lead) || (i == 1 && pair.secondBook)) {
        library.select(books.recentIndex());
        library.key(Key::Open, font);
        files = !library.current();
        if (files) library.browse();
      } else if (auto* item = i ? pair.story : pair.lead) {
        inbox.resume(item->slot, body);
        shares = true;
      } else if (daily.sync.hasRelay())
        tools.openRelay();
      else
        sync();
    } else if (i == 2) {
      daily.sync.relayBook = false;
      library.openShelf();
      files = true;
    } else {
      inbox.open(i == 3 ? Inbox::List::Articles : Inbox::List::Photos,
                 i == 3 && daily.sync.relayArticle && daily.sync.relayArticleArchived);
      if (i == 3) daily.sync.relayArticle = daily.sync.relayArticleArchived = false;
      shares = true;
    }
  }
  void openToday(fb::FontChain& font, fb::FontChain& body) {
    if ((daily.sync.mask & Delivery::Notifications) && cursor() == todayCount() - 1)
      return daily.sync.openUpdates(false, true);
    const A actions[] = {A::Brief, A::Calendar, A::Mail, A::Agents, A::Weather};
    if (!brief.available && !cursor()) return sync();
    A action = brief.available ? actions[cursor()] : cursor() == 1 && *brief.agent ? A::Agents : A::Weather;
    daily.launch(action, font, body, "Today");
  }
  void menu(fb::FontChain& font, fb::FontChain& body) {
    switch (cursor()) {
      case 0:
        return sync();
      case 1:
        return tools.openRelay(true);
      case 2:
        return daily.sync.openWifi(true);
      case 3:
        return daily.launch(A::Shelf, font, body, "Menu");
      case 4:
        page = Page::GamesList;
        break;
      case 5:
        page = Page::Customise;
        cursor() = 0;
        break;
      case 6:
        return daily.launch(A::Settings, font, body, "Menu");
      case 7:
        return daily.sync.openUpdates();
      default: {
        auto id = daily.pins.list.items[cursor() - MenuRows].id;
        if (!strcmp(id, "#cargo") || !strcmp(id, "#night"))
          daily.game(!strcmp(id, "#cargo"), "Menu");
        else
          daily.launch(A::Shelf, font, body, "Menu", id);
      }
    }
  }
  void customise() {
    if (cursor() == 2) {
      if (!library.toggleView()) problem = "Cannot save. Check the card.";
      return;
    }
    const Preference option = cursor() == 0 ? StartToday : cursor() == 1 ? HideGames : Classic;
    if (!save(settings ^ option)) {
      problem = "Cannot save. Check the card.";
      return;
    }
    if (!games() && section == Page::Games) section = Page::Read;
    if (classic()) daily.resetLauncher();
  }

  // The outline lives outside the text and artwork. Its XOR is reversible
  // so two rows can be updated without recompositing text or touching SD.
  struct Frame {
    int top, height;
    void toggle(Canvas& c) const { c.outline(20, top, 440, height); }
  };
  Frame row(int i) const {
    switch (page) {
      case Page::Read:
        if (i < 2) return i == 0 ? Frame{136, 222} : Frame{368, 128};
        return inbox.size(true) ? Frame{505 + (i - 2) * 59, 54} : Frame{507 + (i - 2) * 76, 70};
      case Page::Count:
        return {};
      case Page::Apps:
        return {AppsTab::top(i), 83};
      case Page::Today:
        if (i && (daily.sync.mask & Delivery::Notifications)) return {501 + (i - 1) * 47, 44};
        return i == 0 ? Frame{380, 115} : Frame{502 + (i - 1) * 59, 54};
      case Page::Games:
      case Page::GamesList:
        if (apps.size() > 2) return {AppsTab::top(i), 83};
        return {178 + i * 229, 213};
      case Page::Menu:
        return i < MenuRows ? Frame{153 + i * 40, 40} : Frame{511 + (i - MenuRows) * 46, 44};
      case Page::Customise:
        return {158 + i * 108, 100};
    }
    return {};
  }
  static void icon(Canvas& c, int x, int y, A action) {
    auto pattern = ICONS[int(action)];
    for (int j = 0; j < 13; j++)
      for (int i = 0; i < 13; i++)
        if (pattern[j] & (1 << (12 - i))) c.box(x + i * 2, y + j * 2, 2, 2);
  }
  static void chevron(Canvas& c, int x, int y) {
    for (int j = -7; j <= 7; ++j) c.box(x - abs(j), y + j, 3, 3);
  }
  void tabs(Canvas& c) const {
    const char* titles[] = {"Read", "Today", "Apps", "Games"};
    const int width = 404 / sections();
    c.rule(117);
    for (int i = 0; i < sections(); ++i) {
      const int x = 20 + width * i;
      if (*PhoneInstall::arrival && i == (strncmp(PhoneInstall::arrival, "game_", 5) == 0 ? 3 : 2))
        c.box(x + width / 2 - 4, 59, 8, 8);
      c.text(x, 99, 25, titles[i], width, 1, i == int(page), true);
      if (i == int(page)) c.box(x + 3, 112, width - 6, 6);
    }
    for (int i = -7; i <= 7; ++i) {
      c.box(444 + i, 77 + abs(i), 3, 3);
      c.box(444 + i, 101 - abs(i), 3, 3);
    }
  }
  void cover(Canvas& c, const Inbox::Item* story) const {
    const auto* art = SCENES[story ? 2 : books.recentIndex() % 6];
    c.box(43, 161, 118, 170);
    c.box(46, 164, 112, 164, true);
    if (!story && library.drawCover(c, books.recentIndex(), 46, 164)) return;
    if (!story || !inbox.drawCover(c, *story))
      for (int y = 0; y < 126; ++y)
        for (int x = 0; x < 112; ++x) {
          int px = 124 + x * 2, py = 2 + y * 2;
          if (art[py * 60 + (px >> 3)] & (128 >> (px & 7))) c.pixel(46 + x, 202 + y);
        }
    drawMark(c, 89, story ? 173 : 180);
    c.box(52, 164, 2, 164);
  }
  void read(Canvas& c) const {
    auto pair = choices();
    cover(c, pair.lead);
    char file[192]{};
    if (library.count() && !books.hasBook()) {
      snprintf(file, sizeof(file), "%s", library.name(books.recentIndex()));
      if (auto extension = strrchr(file, '.')) *extension = 0;
      for (char* p = file; *p; ++p)
        if (*p == '_' || *p == '-') *p = ' ';
    }
    const char* title = books.hasBook() ? books.title(library) : file;
    if (pair.lead) {
      auto& story = *pair.lead;
      char meta[56];
      const int saved = inbox.savedPage(story);
      snprintf(meta, sizeof(meta), "Page %d    ·    %d min read", saved + 1, story.minutes);
      const char* label = inbox.article(true) ? "CONTINUE ARTICLE" : "SAVED ARTICLE";
      c.text(184, 184, 18, *story.source ? story.source : label, 252, 1, true);
      if (*story.author) {
        c.text(183, 218, 25, story.title, 253, 2, true, false, true);
        char by[150];
        snprintf(by, sizeof(by), "By %s", story.author);
        c.text(184, 285, 18, by, 252);
      } else
        c.text(183, 227, 29, story.title, 253, 3, true, false, true);
      c.text(184, 329, 20, meta, 252);
    } else if (library.count()) {
      c.text(184, 184, 18, books.hasBook() ? "CONTINUE READING" : "START READING", 252, 1, true);
      c.text(183, 226, 30, title, 253, 2, true, false, true);
      if (*books.author()) c.text(184, 292, 20, books.author(), 252);
      if (books.hasBook()) {
        char s[16];
        snprintf(s, sizeof(s), "~%u%%", books.percent());
        c.box(184, 316, 169, 8);
        c.box(186, 318, 165, 4, true);
        c.box(186, 318, 165 * books.percent() / 100, 4);
        c.text(358, 327, 18, s, 80, 1, true, true);
      } else
        c.text(184, 326, 20, "Open book", 248);
    } else {
      c.text(184, 185, 18, "YOUR LIBRARY", 249, 1, true);
      c.text(183, 233, 31, "Add a book", 249, 2, true, false, true);
      c.text(184, 280, 22, "Read EPUB or TXT from your card.", 244, 2);
    }
    if (pair.secondBook) {
      c.text(40, 404, 18, books.hasBook() ? "LAST BOOK" : "FROM YOUR LIBRARY", 395, 1, true);
      c.text(39, 443, 27, title, 395, 2, true, false, true);
    } else if (pair.story) {
      char meta[56];
      snprintf(meta, sizeof(meta), "SAVED ARTICLE    ·    %d min read", pair.story->minutes);
      char credit[308];
      pair.story->credit(credit);
      c.text(40, 404, 18, *credit ? credit : meta, 395, 1, true);
      c.text(39, 443, 27, pair.story->title, 395, 2, true, false, true);
    } else if (daily.sync.hasRelay()) {
      c.text(40, 407, 18, "FOLIO RELAY", 395, 1, true);
      c.text(39, 449, 25,
             daily.sync.relayCanSkip  ? "Review a waiting item"
             : daily.sync.relayPaused ? "Manage delivery"
             : daily.sync.relayBusy   ? "Checking your library…"
                                      : "Check for books and articles",
             395, 1, true, false, true);
    } else {
      c.text(40, 407, 18, "SYNC PHONE", 395, 1, true);
      c.text(40, 452, 26, "Send a story to read offline", 395, 1, true, false, true);
    }
    const char* names[] = {"Books", "Articles", "Photos"};
    const A icons[] = {A::Library, A::Brief, A::Custom};
    const int counts[] = {library.count(), inbox.size(false), inbox.size(true)};
    for (int i = 0; i < size() - 2; ++i) {
      auto line = row(i + 2);
      int y = line.top + (line.height - 70) / 2;
      c.box(25, line.top - 4, 430, 1);
      if (i == size() - 3) {
        icon(c, 42, y + 22, A::Settings);
        c.text(88, y + 44, 24, "Reading tools", 179, 1, true);
        if (daily.sync.hasRelay()) {
          const auto& sync = daily.sync;
          const char* state = sync.relayPaused                                               ? "Relay paused"
                              : !sync.relayReady || sync.relayCanSkip || sync.relaySuspended ? "Check Relay"
                              : !sync.linked && !sync.relayOwnWifi                           ? "Set up Wi-Fi"
                              : sync.relayBusy                                               ? "Checking…"
                                                                                             : "Folio Relay";
          c.text(267, y + 43, 18, state, 145, 1, false, true);
        }
        chevron(c, 430, y + 34);
        continue;
      }
      if (i == 2) {
        c.box(42, y + 24, 27, 22);
        c.box(44, y + 26, 23, 18, true);
        c.box(60, y + 29, 4, 4);
        for (int x = 0; x < 23; ++x) {
          int h = std::max(11 - abs(7 - x), 7 - abs(17 - x));
          c.box(44 + x, y + 44 - h, 1, h);
        }
      } else
        icon(c, 42, y + 22, icons[i]);
      c.text(88, y + 44, 25, names[i], 225, 1, true);
      if ((!i && daily.sync.relayBook) || (i == 1 && daily.sync.relayArticle))
        c.text(250, y + 41, 17, i == 1 && daily.sync.relayArticleArchived ? "ARCHIVED" : "SAVED", 100, 1, true, true);
      char n[12];
      snprintf(n, sizeof(n), "%d", counts[i]);
      c.text(347, y + 43, 22, n, 56, 1, false, true);
      chevron(c, 430, y + 34);
    }
  }
  void today(Canvas& c, const DeviceInfo& info) const {
    daily.weather.landscape(c, info, daily.loadout(), 119);
    char stamp[70], current[40];
    snprintf(current, sizeof(current), "%04d-%02d-%02d", info.year, info.month, info.day);
    if (brief.available) {
      const bool today = info.valid() && !strcmp(current, brief.date);
      const char* partial = brief.partial ? "   ·   Partial" : "";
      if (!today)
        snprintf(stamp, sizeof(stamp), "SAVED BRIEF   ·   %s%s", brief.date, partial);
      else if (brief.groups)
        snprintf(stamp, sizeof(stamp), "TODAY’S BRIEF   ·   %u %s%s", brief.groups,
                 brief.groups == 1 ? "group" : "groups", partial);
      else
        snprintf(stamp, sizeof(stamp), "TODAY’S BRIEF%s", partial);
      c.text(40, 411, 18, stamp, 398, 1, true);
      c.text(40, 448, 25, *brief.priority ? brief.priority : "Open the full brief", 398, 2, true, false,
             true);
    } else {
      c.text(40, 414, 18, "SYNC PHONE", 396, 1, true);
      c.text(40, 453, 24,
             brief.damaged ? "Check the day file on your card." : "Bring your daily brief to Folio", 396, 2,
             true, false, true);
    }
    int i = 1;
    auto link = [&](const char* title, const char* value) {
      int y = row(i++).top;
      c.box(24, y - 3, 432, 1);
      c.text(39, y + 35, 21, title, 121, 1, true);
      c.text(166, y + 35, 20, *value ? value : "No items", 274);
    };
    if (brief.available) {
      link("Calendar", brief.event);
      link("Mail", brief.mail);
    }
    if (*brief.agent && strcmp(current, brief.agentDay)) {
      char saved[288];
      snprintf(saved, sizeof(saved), "Saved   ·   %s", brief.agent);
      link("Agents", saved);
    } else if (brief.available || *brief.agent)
      link("Agents", brief.agent);
    auto& weather = daily.weather.latest;
    if (weather.valid()) {
      if (weather.fresh(info))
        snprintf(stamp, sizeof(stamp), "%d–%d°C   ·   %d%% rain", weather.days[0].low, weather.days[0].high,
                 weather.days[0].rain);
      else
        snprintf(stamp, sizeof(stamp), "%d°C   ·   Saved %s", weather.temp, weather.date);
      link("Weather", stamp);
    } else if (brief.available)
      link("Weather", brief.weather);
    if (daily.sync.mask & Delivery::Notifications) {
      const auto& counts = daily.sync.counts;
      unsigned n = 0;
      for (int j = 0; j < counts.size; j++) n += counts.count[j];
      snprintf(stamp, sizeof(stamp), "%u   ·   %s", n, daily.sync.observed);
      link("Phone", counts.at ? stamp : "No recent snapshot");
    }
    if (!brief.available)
      c.text(32, 677, 20, "Saved books and articles are available offline on Read.", 416, 2, false, true);
  }
  void play(Canvas& c) const {
    for (int i = 0; i < 2; ++i) {
      const int y = row(i).top;
      for (int j = 0; j < 25; ++j) {
        const int x = 42 + (j % 5) * 20, top = y + 56 + (j / 5) * 20;
        if (i == 0) {
          if (0x137c84 & (1 << j))
            c.box(x, top, 16, 16);
          else {
            c.box(x, top, 16, 16);
            c.box(x + 2, top + 2, 12, 12, true);
          }
        } else if (j < 5 || j >= 20 || j % 5 == 0 || j % 5 == 4)
          c.box(x, top, 17, 17);
        else if (j == 12 || j == 13) {
          if (j == 12) {
            c.box(x, top, 17, 17);
            c.box(x + 2, top + 2, 13, 13, true);
          }
          for (int k = 0; k < 11; ++k) {
            c.box(x + 3 + k, top + 3 + k, 2, 2);
            c.box(x + 13 - k, top + 3 + k, 2, 2);
          }
        } else if (j == 11) {
          c.box(x, top, 17, 17);
          c.box(x + 3, top + 5, 4, 4, true);
          c.box(x + 10, top + 5, 4, 4, true);
        }
      }
      c.text(167, y + 57, 28, PocketGames::name(i), 268, 1, true, false, true);
      c.text(168, y + 95, 21, PocketGames::description(i), 266, 4);
    }
    c.text(24, 689, 19, "Back saves your place.", 432, 1, false, true);
  }
  void menuList(Canvas& c) const {
    pageTitle(c, "Menu");
    char updates[64];
    snprintf(updates, sizeof(updates), "Updates    /    %s", daily.sync.modeName());
    const char* entries[] = {"Sync phone", "Folio Relay", "Wi-Fi", "Manage apps", "Games", "Customise", "Settings", updates};
    const A icons[] = {A::Transfer, A::Mail, A::Transfer, A::Shelf, A::Resume, A::Marks, A::Settings, A::Calendar};
    for (int i = 0; i < size(); ++i) {
      int y = row(i).top;
      if (i == MenuRows) {
        c.box(24, y - 36, 432, 1);
        c.text(38, y - 10, 17, "PINNED", 131, 1, true);
        if (cursor() >= MenuRows) c.text(230, y - 10, 17, "Side up to unpin", 207, 1, false, true);
      }
      if (i == 0)
        DeviceInfo::bluetoothMark(c, 53, y + 10);
      else if (i == 2) {
        for (int r : {7, 12, 17})
          for (int dx = -r; dx <= r; ++dx) {
            int dy = r - dx * dx / (2 * r);
            if (std::abs(dx) <= dy + 2) c.box(53 + dx, y + 31 - dy, 2, 3);
          }
        c.box(52, y + 29, 4, 4);
        char label[24];
        snprintf(label, sizeof(label), "%d saved", daily.sync.wifi.count);
        c.text(292, y + 27, 19, label, 125, 1, false, true);
      } else if (i == 5) {
        for (int line = 0; line < 3; ++line) {
          c.box(42, y + 10 + line * 9, 24, 2);
          c.box(line == 1 ? 57 : 46, y + 10 + line * 9, 5, 8);
        }
      } else if (i < MenuRows)
        icon(c, 41, y + 9, icons[i]);
      c.text(i < MenuRows ? 87 : 41, y + 29, i < MenuRows ? 24 : 22, i < MenuRows ? entries[i] : daily.pins.list.items[i - MenuRows].name,
             i < MenuRows ? 315 : 350, 1, true);
      chevron(c, 429, y + 20);
    }
    if (!daily.pins.list.count) {
      c.rule(485);
      c.text(40, 539, 24, "Pin a favourite here", 399, 1, true, false, true);
      c.text(40, 582, 22, "Open Manage apps and press the upper side button to pin an app.", 399, 4);
    }
  }
  void options(Canvas& c) const {
    pageTitle(c, "Customise");
    const char* labels[] = {"Open on wake", "Games tab", "Books view", "Use Classic layout"};
    const char* choices[] = {settings & StartToday ? "Today" : "Read", games() ? "Shown" : "Hidden",
                             library.listView() ? "List" : "Grid", "Switch to the Apps and Reading grid"};
    for (int i = 0; i < size(); ++i) {
      int y = row(i).top;
      c.text(40, y + 40, 26, labels[i], 391, 1, true);
      c.text(40, y + 77, 22, choices[i], 391);
      if (i < 3) chevron(c, 428, y + 49);
    }
    c.rule(601);
    c.text(40, 637, 21, "To return from Classic, open About and press the upper side button.", 394, 3);
  }

 public:
  Homes(Daily& daily, ReadingHome& books, Library& library)
      : daily(daily),
        books(books),
        library(library),
        inbox(books.inbox),
        tools(books, library, daily.sync, daily.display) {}
  bool classic() const { return settings & Classic; }
  bool home() const { return top() && browsing(); }
  bool inTools() const { return tools.hub(); }
  bool finishRelaySetup() {
    if (!daily.sync.returnFromRelaySetup()) return false;
    tools.openRelay(page == Page::Menu);
    return true;
  }
  bool appInstalled() {
    if (!*PhoneInstall::arrival || !browsing()) return false;
    if (appList()) {
      // Do not steal focus mid-navigation. Mark the new row in place.
      PhoneInstall::focus = false;
      apps.leave();
      refresh();
    }
    return true;
  }
  bool showingToday() const { return page == Page::Today && home(); }
  bool shelfVisible() const { return files && inLibrary(); }
  bool inLibrary() const {
    return !tools.active() && page == Page::Read && !shares && !library.current() && !daily.sync.visible;
  }
  void attach(fb::TtfFont& base) { tools.begin(base); }
  void saveHistory() {
    if (!classic()) tools.record(Key::Power);
    tools.saveRange();
    tools.history.flush();
  }
  void begin() {
    if (!preferences.load("homes", 1, settings) || settings > 15) settings = 0;
    page = section = settings & StartToday ? Page::Today : Page::Read;
  }
  void restore() {
    if (!save(settings & ~Classic)) return daily.layoutFailed();
    daily.resetLauncher();
    page = section = Page::Read;
    cursor() = 0;
    brief.invalidate();
  }
  int focus() const { return home() ? cursor() : -1; }
  Daily::Window highlight(Canvas& c, int previous) const {
    auto a = row(previous), b = row(cursor());
    a.toggle(c);
    b.toggle(c);
    const int x = std::min(a.top, b.top) & ~7;
    const int end = (std::max(a.top + a.height, b.top + b.height) + 7) & ~7;
    return {x, 20, end - x, 440};
  }
  void key(Key k, fb::FontChain& font, fb::FontChain& body) {
    if (readingEdition()) {
      if (k == Key::Back) {
        editionPage = -1;
        apps.leave();
        refresh();
      } else if (k == Key::Open)
        editionPage = (editionPage + 1) % editionTotal;
      else
        editionPage = std::clamp(editionPage + direction(k), 0, editionTotal - 1);
      return;
    }
    if (tools.active()) {
      tools.key(k, font, body);
      return;
    }
    if ((shares && inbox.proseOpen()) || library.current()) {
      if (k == Key::Open) {
        tools.open(true);
        return;
      }
      tools.record(k);
    }
    if (!daily.atHome()) {
      daily.key(k, font, body);
      if (daily.atHome()) {
        brief.invalidate();
        if (appList()) refresh();
      }
      return;
    }
    if (daily.sync.visible) {
      const bool done = daily.sync.pairing && !daily.sync.wifi.showing() && !daily.sync.relaySetup && !daily.sync.updates && !daily.sync.relayReview.pending &&
                        daily.sync.phase == SyncPanel::Phase::Ready && k == Key::Back;
      daily.sync.key(k);
      if (done) page = section = Page::Read;
      if (!daily.sync.visible) brief.invalidate();
      return;
    }
    if (shares) {
      if (inbox.articleList() && (k == Key::Up || k == Key::Down)) return tools.manageArticles(true);
      shares = inbox.key(k, body, daily.display);
      if (!shares) cursor() = 0;
      return;
    }
    if (library.current()) {
      if (k == Key::Back) books.remember(library);
      library.key(k, font);
      if (!library.current()) {
        if (library.error()) files = true;
        if (files)
          library.browse();
        else
          cursor() = 0;
      }
      return;
    }
    if (files) {
      if (k == Key::Back) {
        files = false;
        cursor() = 0;
      } else
        library.browseKey(k, font);
      return;
    }
    refresh();
    problem = nullptr;
    if (k == Key::Back) {
      if (top()) {
        if (appList()) apps.leave();
        page = Page::Menu;
        cursor() = 0;
      } else {
        if (appList()) apps.leave();
        page = page == Page::Menu ? section : Page::Menu;
        if (appList()) refresh();
      }
    } else if (top() && (k == Key::Up || k == Key::Down)) {
      if (appList()) apps.leave();
      page = section = Page(move(int(section), sections(), k));
      if (appList()) refresh();
    } else if (page == Page::Menu && cursor() >= MenuRows && k == Key::Up) {
      auto pin = daily.pins.list.items[cursor() - MenuRows];
      problem = daily.pins.toggle(pin.id, pin.name);
      if (cursor() >= size()) cursor() = size() - 1;
    } else if (k != Key::Open)
      cursor() = move(cursor(), size(), k);
    else if (page == Page::Read)
      openRead(font, body);
    else if (page == Page::Today)
      openToday(font, body);
    else if (page == Page::Apps || (playingList() && cursor() >= 2)) {
      if (apps.size()) {
        if (apps.fresh(cursor())) PhoneInstall::arrival[0] = 0;
        if (apps.live(cursor())) {
          editionPage = 0;
          editionTotal = layoutEdition(font, body);
          return;
        }
        char id[19];
        snprintf(id, sizeof(id), "%s", apps.id(cursor()));
        apps.leave();
        daily.launch(A::Shelf, font, body, playingList() ? "Games" : "Apps", id);
      } else {
        apps.leave();
        refresh();
      }
    } else if (page == Page::Menu)
      menu(font, body);
    else if (page == Page::Customise)
      customise();
    else {
      apps.leave();
      daily.game(cursor(), "Games");
    }
  }
  void paint(Canvas& c, const DeviceInfo& info) {
    tools.date(info);
    if (readingEdition()) {
      info.status(c);
      return drawEdition(c);
    }
    if (tools.active()) {
      info.status(c);
      return tools.paint(c);
    }
    if (!daily.atHome()) return daily.paint(c, info);
    if (files || library.current()) return library.paint(c, info);
    info.status(c, !showingToday());
    if (daily.sync.visible) return daily.sync.paint(c);
    if (shares) return inbox.paint(c);
    refresh();
    if (top())
      tabs(c);
    else if (page == Page::GamesList)
      pageTitle(c, "Games");
    switch (page) {
      case Page::Read:
        read(c);
        break;
      case Page::Today:
        today(c, info);
        break;
      case Page::Apps:
        apps.paint(c, cursor(), daily.pins);
        if (!apps.size()) return c.hints("Retry", "Menu", nullptr, nullptr);
        break;
      case Page::Count:
        return;
      case Page::Games:
      case Page::GamesList:
        if (apps.size() > 2)
          apps.paint(c, cursor(), daily.pins);
        else
          play(c);
        break;
      case Page::Menu:
        menuList(c);
        break;
      case Page::Customise:
        options(c);
        break;
    }
    row(cursor()).toggle(c);
    if (problem) return c.footer(problem);
    const char* back = top() ? "Menu" : page == Page::Menu ? "Close" : "Menu";
    const char* open = page == Page::Customise ? "Change" : "Open";
    bool move = size() > 1;
    c.hints(open, back, move ? "Prev" : nullptr, move ? "Next" : nullptr);
  }
};
}  // namespace core
