#pragma once
#include "Chrome.h"
#include "Records.h"
#include "Daybook.h"
#include "Icons.h"
#include "Shelf.h"
#include "SyncPanel.h"
#include "Weather.h"
#include "SleepArt.h"
#include "SoftwareUpdate.h"
#include "DeveloperTools.h"
#include <variant>

namespace core {
// Only one module owns an open packet. Returning home drops its arena.
class Daily {
  using A = folio::Action;
  struct Sky {};
  struct About {
    bool confirm = false, saveFailed = false;
  };
  folio::Record<uint32_t> keys;
  bool swapped = false;
  using Home = std::monostate;
  std::variant<Home, Daybook, Shelf, PocketGames, Sky, About, const char*> view;
  folio::Layout layout;
  A shortcuts[9]{};
  int total = 0, cursor = 0;
  bool invalidLayout = false;
  void include(A a) {
    if (a == A::Library) a = A::Read;
    if (a > A::Read && a != A::Custom) return;
    if (std::find(shortcuts, shortcuts + total, a) == shortcuts + total) shortcuts[total++] = a;
  }
  bool pinned(int i) const { return i > 0 && i <= pins.list.count; }
  A at(int i) const { return pinned(i) ? A::Shelf : shortcuts[i == 0 ? 0 : i - pins.list.count]; }
  A active() const { return at(cursor); }
  int size() const { return total + pins.list.count; }
  bool direct = false;
  const char* parent = nullptr;
  void selectShelf() {
    for (int i = 0; i < size(); i++)
      if (!pinned(i) && at(i) == A::Shelf) {
        cursor = i;
        break;
      }
  }
  const char* label(A a) const {
    static constexpr const char* labels[] = {"Daily brief", "Calendar", "Weather", "Mail digest",
                                             "Agents",      "About",    "My apps", "Reading"};
    return a == A::Custom ? layout.pageTitle : labels[int(a)];
  }
  static int tileX(int id) { return 18 + 150 * (id % 3); }
  static int tileY(int id) { return 396 + 167 * ((id % 6) / 3); }
  static constexpr int TileWidth = 144, TileHeight = 157;
  static void invertTile(Canvas& c, int id) { c.rounded(tileX(id), tileY(id), TileWidth, TileHeight); }
  void home(Canvas& c, const DeviceInfo& info) {
    info.status(c, false);
    weather.landscape(c, info, layout);
    tabs(c, 314, false, layout.first);
    int start = cursor / 6 * 6;
    for (int i = start; i < std::min(size(), start + 6); ++i) {
      const int x = tileX(i), y = tileY(i);
      const auto* icon = ICONS[int(at(i))];
      if (pinned(i)) {
        static constexpr uint16_t star[] = {0,     0x40,  0xe0,  0xe0,  0x1ffc, 0xff8, 0x7f0,
                                            0x3e0, 0x7f0, 0x770, 0xc18, 0,      0};
        static constexpr uint16_t cargo[] = {0,     0xffe, 0x802, 0xa0a, 0x912, 0x8a2, 0x842,
                                             0x8a2, 0x912, 0xa0a, 0x802, 0xffe, 0};
        static constexpr uint16_t night[] = {0,     0xffe, 0x842, 0xb5a, 0xb5a, 0x842, 0xffe,
                                             0x842, 0xb5a, 0xb5a, 0x842, 0xffe, 0};
        auto id = pins.list.items[i - 1].id;
        icon = !strcmp(id, "#cargo") ? cargo : !strcmp(id, "#night") ? night : star;
      }
      for (int r = 0; r < 13; r++)
        for (int col = 0; col < 13; col++)
          if (icon[r] & (1 << (12 - col))) c.box(x + 46 + 4 * col, y + 34 + 4 * r, 4, 4);
      const char* name = pinned(i) ? pins.list.items[i - 1].name : label(at(i));
      int size = 25;
      while (size > 18 && *Canvas::fit(c.fonts, name, size, 134, fb::StyleBold, false).next) --size;
      c.text(x + 5, y + 128, size, name, 134, 1, true, true);
      if (cursor == i) invertTile(c, i);
    }
    int pages = (size() + 5) / 6;
    for (int i = 0; i < pages; i++) c.box(240 - pages * 12 + i * 24, 735, i == start / 6 ? 16 : 6, 5);
    c.hints("Open", pinned(cursor) ? "Unpin" : nullptr);
  }

 public:
  Weather weather;
  Pins pins;
  SleepArt display;
  DeveloperTools developer;
  bool begin() {
    developer.log.begin();
    pins.begin();
    display.begin();
    weather.begin();
    uint32_t saved = 0;
    swapped = keys.load("buttons", 1, saved) && saved == 1;
    constexpr auto path = "/Folio/layout.folio.json";
    if (Storage.exists(path)) {
      folio::Packet doc;
      invalidLayout = !doc.file(path, 2048) || !folio::readLayout(doc.root(), layout);
    }
    for (int i = 0; i < layout.count; i++) include(layout.order[i]);
    for (auto a : {A::Brief, A::Calendar, A::Weather, A::Mail, A::Agents, A::Shelf, A::Settings}) include(a);
    // On the default six-cell grid, give the app library the last shortcut.
    if (!layout.title[0]) std::swap(shortcuts[5], shortcuts[6]);
    return layout.first;
  }
  Key map(Key k) const { return mappedKey(k, swapped); }
  const Shelf* shelfView() const { return std::get_if<Shelf>(&view); }
  bool sameHints(int before) const { return pinned(before) == pinned(cursor); }
  int focus() const { return atHome() ? cursor : -1; }
  struct Window {
    int x, y, w, h;
  };
  // In portrait, display columns run along the reader's vertical axis.
  // Panel x and width must be byte-aligned. Keep both tiles in one refresh.
  Window highlight(Canvas& c, int previous) const {
    invertTile(c, previous);
    invertTile(c, cursor);
    const int x = std::min(tileY(previous), tileY(cursor)) & ~7;
    const int right = (std::max(tileY(previous), tileY(cursor)) + TileHeight + 7) & ~7;
    const int y = 480 - std::max(tileX(previous), tileX(cursor)) - TileWidth;
    return {x, y, right - x, 480 - std::min(tileX(previous), tileX(cursor)) - y};
  }
  SyncPanel sync;
  SoftwareUpdate software;
  void resetLauncher() {
    view.emplace<Home>();
    cursor = 0;
    parent = nullptr;
  }
  void layoutFailed() { std::get<About>(view).saveFailed = true; }
  const folio::Layout& loadout() const { return layout; }
  bool canRestore() const {
    auto* settings = std::get_if<About>(&view);
    return settings && !parent && !settings->confirm && !display.visible && !sync.visible;
  }
  bool inWeather() const { return std::holds_alternative<Sky>(view); }
  int timedGame() const {
    if (sync.visible || sync.wifi.showing()) return -1;
    if (auto* play = std::get_if<PocketGames>(&view)) return play->timedGame();
    if (auto* shelf = std::get_if<Shelf>(&view)) return shelf->timedGame();
    return -1;
  }
  bool suspendGame() {
    if (auto* play = std::get_if<PocketGames>(&view)) return play->suspend();
    if (auto* shelf = std::get_if<Shelf>(&view)) return shelf->suspendGame();
    return true;
  }
  bool inGame() const { return std::holds_alternative<PocketGames>(view); }
  void game(int index, const char* back) {
    parent = back;
    if (!view.emplace<PocketGames>().start(index)) view = "Could not load game.";
  }
  void launch(A action, fb::FontChain& sans, fb::FontChain& body, const char* back = nullptr,
              const char* id = nullptr) {
    parent = back;
    const char* error = nullptr;
    if (action == A::Weather && weather.latest.valid())
      view.emplace<Sky>();
    else if (action == A::Settings)
      view.emplace<About>();
    else if (action == A::Shelf) {
      direct = id != nullptr;
      error = view.emplace<Shelf>().open(&pins, id, !parent);
    } else {
      // The new homes show only the owner's content. Classic keeps its
      // labelled sample until a real brief or a network is connected.
      error = view.emplace<Daybook>(action, label(action)).open(sans, body, sync.linked || parent);
    }
    if (error) view = error;
  }
  bool readingFirst() const { return layout.first; }
  bool atHome() const { return std::holds_alternative<Home>(view); }
  bool failed() const { return std::holds_alternative<const char*>(view); }
  bool isExample() const {
    auto* page = std::get_if<Daybook>(&view);
    return page && page->isExample();
  }
  const Daybook* daybook() const { return std::get_if<Daybook>(&view); }
  bool key(Key key, fb::FontChain& sans, fb::FontChain& body) {
    const char* error = nullptr;
    auto* shelf = std::get_if<Shelf>(&view);
    if (auto* play = std::get_if<PocketGames>(&view)) {
      if (play->key(key) && !play->active()) view.emplace<Home>();
      return false;
    }
    if (auto* settings = std::get_if<About>(&view)) {
      if (developer.active())
        developer.key(key);
      else if (software.active())
        software.key(key);
      else if (parent && key == Key::Up && !settings->confirm && !display.visible && !sync.visible)
        software.open();
      else if (display.visible)
        display.key(key);
      else if (sync.visible) {
        sync.key(key);
      } else if (settings->confirm) {
        if (key == Key::Open) {
          settings->saveFailed = !keys.save(!swapped);
          if (!settings->saveFailed) swapped = !swapped;
        }
        settings->confirm = false;
      } else if (parent && key == Key::Right)
        developer.open();
      else if (horizontal(key))
        display.open();
      else if (key == Key::Open)
        sync.visible = true;
      else if (key == Key::Down)
        settings->confirm = true;
      else if (key == Key::Back)
        view.emplace<Home>();
      return false;
    }
    if (atHome() && key == Key::Back && pinned(cursor)) {
      auto item = pins.list.items[cursor - 1];
      if (auto msg = pins.toggle(item.id, item.name))
        view = msg;
      else
        cursor = 0;
      return false;
    }
    if (key == Key::Back && !(shelf && shelf->inApp()) && !(daybook() && daybook()->choosing()))
      view.emplace<Home>();
    else if (atHome()) {
      if (key != Key::Open)
        cursor = move(cursor, size(), key);
      else if (active() == A::Read)
        return true;
      else
        launch(active(), sans, body, nullptr, pinned(cursor) ? pins.list.items[cursor - 1].id : nullptr);
    } else if (shelf) {
      if (key == Key::Up && !shelf->inApp()) {
        error = shelf->pin();
        selectShelf();
      } else {
        error = shelf->key(key);
        if (!error && direct && !shelf->inApp()) view.emplace<Home>();
      }
    } else if (auto* page = std::get_if<Daybook>(&view))
      page->key(key);
    if (error) view = error;
    return false;
  }
  void paint(Canvas& c, const DeviceInfo& info) {
    if (atHome()) {
      home(c, info);
      return;
    }
    info.status(c);
    auto back = parent ? parent : "Apps";
    if (inWeather() && !weather.latest.valid()) {
      pageTitle(c, "Weather");
      c.text(24, 218, 24, "Weather is off. Choose a town in the companion to turn it on.", 432, 4);
      c.hints(nullptr, back, nullptr, nullptr);
    } else if (inWeather())
      weather.latest.paint(c, info, back);
    else if (auto* play = std::get_if<PocketGames>(&view))
      play->paint(c);
    else if (auto* page = std::get_if<Daybook>(&view))
      page->paint(c, back);
    else if (auto* shelf = std::get_if<Shelf>(&view))
      shelf->paint(c);
    else if (auto* error = std::get_if<const char*>(&view)) {
      pageTitle(c, "Unavailable");
      c.text(24, 218, 27, *error, 432, 5);
      c.hints(nullptr, back, nullptr, nullptr);
    } else {
      if (developer.active()) return developer.paint(c);
      if (software.active()) return software.paint(c);
      if (display.visible) return display.paint(c);
      if (sync.visible) return sync.paint(c);
      const auto& settings = std::get<About>(view);
      pageTitle(c, parent ? "Settings" : "Folio Core");
      if (parent) {
        c.text(24, 185, 26, "Phone and Wi-Fi", 432, 1, true);
        c.text(24, 222, 22, "Press OK to manage connections.", 432, 1);
        c.rule(251);
        c.text(24, 291, 26, "Sleep screen", 432, 1, true);
        c.text(24, 328, 22, "Press Left to change it.", 432, 1);
        c.rule(357);
        c.text(24, 397, 26, "Software update", 432, 1, true);
        c.text(24, 434, 22, "Press Side up for update options.", 432, 1);
        c.rule(463);
        c.text(24, 503, 26, "Front buttons", 432, 1, true);
        c.text(24, 540, 21, swapped ? "OK first. Side down to swap." : "Back first. Side down to swap.", 432, 1);
        c.rule(569);
        c.text(24, 609, 26, "Developer tools", 432, 1, true);
        c.text(24, 646, 22, developer.log.enabled() ? "Recording games. Right for options." : "Press Right for game timings.", 432, 1);
        if (settings.confirm) {
          c.text(24, 710, 23, "Swap OK and Back?", 432, 1, true);
          c.hints("Save", "Cancel", nullptr, nullptr);
        } else {
          c.text(24, 710, 20,
                 settings.saveFailed ? "Could not save. Keys unchanged." : "Folio Daily   /   " FOLIO_VERSION,
                 432, 1, true);
          c.hints("Sync", "Menu", "Display", "Tools");
        }
        return;
      }
      c.text(24, 212, 24, "Daily   /   " FOLIO_VERSION, 432, 1, true);
      c.text(24, 260, 24,
             invalidLayout     ? "Invalid layout. Using defaults."
             : layout.title[0] ? layout.title
                               : "Default layout",
             432, 3);
      c.text(24, 350, 22, "Left or right sets the sleep screen. Side down swaps OK and Back.", 432, 4);
      c.text(24, 442, 21, "Side up restores Read and Today.", 432, 1, true);
      c.rule(468);
      c.text(24, 511, 24, "Button check", 432, 1, true);
      char line[80];
      if (info.key) {
        snprintf(line, sizeof(line), "%s   /   GPIO %d", info.key, info.pin);
        c.text(24, 549, 23, line);
      }
      if (info.focus.count) {
        snprintf(line, sizeof(line), "Last icon move (ms)    %u %s", info.focus.count,
                 info.focus.count == 1 ? "tap" : "taps");
        c.text(24, 594, 20, line, 432, 1, true);
        snprintf(line, sizeof(line), "Wait %u    Draw %u    Panel %u", unsigned(info.focus.wait),
                 unsigned(info.focus.draw), unsigned(info.focus.display));
        c.text(24, 632, 21, line, 432, 2);
      } else {
        c.text(24, 607, 21, "Move between icons to measure.");
      }
      if (settings.confirm) {
        c.text(24, 710, 23, "Swap OK and Back?", 432, 1, true);
        c.hints("Save", "Cancel", nullptr, nullptr);
      } else {
        c.text(24, 710, 21,
               settings.saveFailed ? "Could not save. Keys unchanged."
               : swapped           ? "OK and Back swapped"
                                   : "Default Back and Select",
               432, 1, true);
        c.hints("Sync", back, "Display", "Display");
      }
    }
  }
};
}  // namespace core
