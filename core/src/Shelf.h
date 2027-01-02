#pragma once
#include "CardSnapshot.h"
#include "Chrome.h"
#include "FolioApps.h"
#include "FolioBuiltins.generated.h"
#include "Pins.h"
#include "PocketGames.h"

namespace core {
class Shelf {
  using Value = folio::Value;
  folio::Packet data;
  folio::Mini mini;
  PocketGames games;
  bool running = false;
  bool classic = true;
  int row = 0, action = 0;
  Pins* pins = nullptr;
  const char* id() const {
    return row < installed() ? folio::str(root()["apps"][row]["id"])
                             : PocketGames::shortcut(row - installed());
  }
  const char* name() const {
    return row < installed() ? folio::str(root()["apps"][row]["name"]) : PocketGames::name(row - installed());
  }
  char buf[320]{};
  Value root() const { return data.root(); }
  int installed() const { return root()["apps"].size(); }
  int count() const { return installed() + (classic ? PocketGames::count : 0); }
  folio::Record<uint32_t> viewPreference;
  bool compact = false, writeFailed = false;
  int perPage() const { return compact ? 6 : 3; }
  const char* titleAt(int i) const {
    return i < installed() ? folio::str(root()["apps"][i]["name"]) : PocketGames::name(i - installed());
  }
  const char* descriptionAt(int i) const {
    return i < installed() ? folio::str(root()["apps"][i]["description"])
                           : PocketGames::description(i - installed());
  }
  void shelf(Canvas& c) {
    pageTitle(c, classic ? "My apps" : "Apps");
    const int n = perPage(), start = row / n * n;
    char meta[56];
    snprintf(meta, sizeof(meta), "%d apps    /    %s", count(), compact ? "List" : "Details");
    c.text(24, 183, 21, meta, 290, 1, true);
    snprintf(meta, sizeof(meta), "%d / %d", row / n + 1, (count() + n - 1) / n);
    c.text(359, 183, 20, meta, 96, 1, true, true);
    for (int i = start; i < std::min(count(), start + n); ++i) {
      const int y = 205 + (i - start) * (compact ? 76 : 152);
      const auto* appId =
          i < installed() ? folio::str(root()["apps"][i]["id"]) : PocketGames::shortcut(i - installed());
      const bool pinned = pins && pins->index(appId) >= 0;
      const int baseline = y + (compact ? 43 : 33);
      int font = 25;
      while (font > 18 && *Canvas::fit(c.fonts, titleAt(i), font, 350, fb::StyleBold, false).next) --font;
      c.text(40, baseline, font, titleAt(i), 350, 1, true);
      if (pinned) {
        c.box(414, baseline - 19, 15, 18);
        for (int j = 0; j < 7; j++) c.box(414 + j, baseline - 7 + j, 15 - 2 * j, 1, true);
      }
      if (!compact) {
        const char* description = descriptionAt(i);
        c.text(40, y + 62, 19, description, 400, 4);
      }
      if (row == i) {
        if (classic)
          c.rounded(24, y, 432, compact ? 70 : 146);
        else
          c.outline(24, y, 432, compact ? 70 : 146);
      } else
        c.box(36, y + (compact ? 72 : 148), 408, 1);
    }
    if (writeFailed)
      c.text(24, 713, 20, "Check card. View could not be saved.");
    else {
      c.text(24, 713, 18, pins && pins->index(id()) >= 0 ? "Side up   Unpin" : "Side up   Pin", 200, 1, true);
      c.text(234, 713, 18, compact ? "Side down   Details" : "Side down   List", 223, 1, true);
    }
    c.hints("Open", classic ? "Apps" : "Menu");
  }
  void board(Canvas& c, Value panel) {
    auto grid = panel["board"];
    c.text(24, 95, 27, folio::str(root()["apps"][row]["name"]), 250, 1, true);
    c.text(278, 95, 21, mini.expand(panel["heading"], buf, sizeof(buf)), 182, 1, true, true);
    for (int j = 0; j < 7; j++)
      for (int i = 0; i < 7; i++) {
        const int x = 30 + 60 * i, y = 128 + 60 * j;
        const char tile = folio::str(grid["map"][j])[i];
        if (tile == '#') {
          c.box(x + 1, y + 1, 58, 58);
          c.box(x + 5, y + 5, 37, 3, true);
          c.box(x + 5, y + 8, 3, 16, true);
          c.box(x + 49, y + 49, 6, 6, true);
        } else if (tile == '@') {
          for (int sy = 0; sy < 11; sy++) {
            const char* bits = folio::str(grid["sprite"][sy]);
            for (int sx = 0; sx < 11; sx++)
              if (bits[sx] == '#') c.box(x + 8 + 4 * sx, y + 8 + 4 * sy, 4, 4);
          }
        } else if (tile == '*') {
          const unsigned star[] = {0x20, 0x20, 0x70, 0x70, 0x7ff, 0x3fe, 0x1fc, 0x1fc, 0x1dc, 0x38e, 0x302};
          for (int sy = 0; sy < 11; sy++)
            for (int sx = 0; sx < 11; sx++)
              if (star[sy] & (1u << (10 - sx))) c.box(x + 8 + 4 * sx, y + 8 + 4 * sy, 4, 4);
        } else
          c.box(x + 28, y + 28, 4, 4);
      }
    c.text(28, 595, 22, mini.expand(panel["caption"], buf, sizeof(buf)), 424, 3, true, true);
    c.text(24, 712, 19, "Side keys move up and down", 432, 1, false, true);
    c.hints("Reset", "Save", "Left", "Right");
  }
  void app(Canvas& c) {
    auto panel = mini.panel();
    if (!panel["board"].isNull()) return board(c, panel);
    auto expand = [&](Value v) { return mini.expand(v, buf, sizeof(buf)); };
    c.text(24, 89, 21, folio::str(root()["apps"][row]["name"]), 432, 1, true);
    c.text(24, 139, 32, expand(panel["heading"]), 432, 2, true);
    c.text(24, 218, 22, expand(panel["caption"]), 432, 4);
    if (mini.percent() >= 0) {
      c.box(24, 329, 432, 2);
      c.box(24, 325, 432 * mini.percent() / 100, 10);
    }
    int i = 0;
    for (Value a : panel["actions"].as<folio::Array>()) {
      int check = mini.checked(a);
      char name[330];
      snprintf(name, sizeof(name), "%s%s", check < 0 ? "" : check ? "[x] " : "[ ] ", expand(a["label"]));
      c.item(357 + i * 74, name, i == action, 70);
      ++i;
    }
    c.hints("Choose", "Back");
  }

 public:
  // Menu management and the direct Apps tab must accept exactly the same shelf.
  static const char* load(folio::Packet& data, char (&scratch)[320]) {
    const char* path = "/Folio/apps.json";
    if (!CardSnapshot::recover(path)) return "Could not recover My apps. Check the card.";
    const bool bundled = !Storage.exists(path);
    if (!(bundled ? data.embedded(folio::SHELF) : data.file(path, 65536)) ||
        !folio::Mini::valid(data.root(), scratch))
      return "Check /Folio/apps.json on the card.";
    return nullptr;
  }
  const char* open(Pins* saved = nullptr, const char* shortcut = nullptr, bool includeGames = true) {
    pins = saved;
    classic = includeGames;
    uint32_t stored = 0;
    compact = viewPreference.load("shelf_view", 1, stored) && stored == 1;
    if (const char* error = load(data, buf)) return error;
    if (shortcut) {
      for (row = 0; row < count(); ++row)
        if (!strcmp(shortcut, id())) return key(Key::Open);
      if (!classic) return "Pinned app missing. Return to Menu and use Side up to unpin.";
      return "Pinned app missing. Press Back, then Back on the pin to remove "
             "it.";
    }
    return nullptr;
  }
  int selection() const { return row; }
  bool isCompact() const { return compact; }
  const char* pin() { return pins->toggle(id(), name()); }
  int timedGame() const { return games.timedGame(); }
  bool suspendGame() { return games.suspend(); }
  bool inApp() const { return running || games.active(); }
  const char* key(Key key) {
    if (games.active()) {
      games.key(key);  // The game handles retry without dropping its in-memory board.
      return nullptr;
    }
    if (key == Key::Back)
      running = false;
    else if (!running) {
      if (key == Key::Down) {
        compact = !compact;
        writeFailed = !viewPreference.save(compact ? 1u : 0u);
      } else if (key != Key::Open)
        row = move(row, count(), key);
      else if (row >= installed()) {
        if (!games.start(row - installed())) return "Could not load game.";
      } else {
        if (!mini.start(root()["apps"][row])) return "Could not load app progress.";
        running = true;
        action = 0;
      }
    } else if (!mini.panel()["board"].isNull()) {
      int button = key == Key::Up      ? 0
                   : key == Key::Down  ? 1
                   : key == Key::Left  ? 2
                   : key == Key::Right ? 3
                   : key == Key::Open  ? 4
                                       : -1;
      if (button >= 0 && !mini.step(button)) return "Could not save. Check the card.";
      action = 0;
    } else if (key != Key::Open)
      action = move(action, mini.panel()["actions"].size(), key);
    else {
      auto previous = mini.panel()["id"];
      if (!mini.step(action)) return "Could not save. Check the card.";
      if (previous != mini.panel()["id"]) action = 0;
    }
    return nullptr;
  }
  void paint(Canvas& c) {
    if (games.active())
      games.paint(c);
    else if (running)
      app(c);
    else
      shelf(c);
  }
};
}  // namespace core
