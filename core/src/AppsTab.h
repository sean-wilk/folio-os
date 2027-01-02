#pragma once
#include "Shelf.h"
#include "PhoneInstall.h"
#include <optional>

namespace core {
// A read-only view of the live shelf. Keep the parsed page only while it is
// visible. Opening a choice hands its ID to the same controller used by pins.
class AppsTab {
  std::optional<folio::Packet> packet;
  const char* error = nullptr;
  int index[12]{}, count = 0;
  bool games = false;
  std::optional<folio::Packet> edition;
  bool builtIn(int i) const { return games && i < PocketGames::count; }
  folio::Value app(int i) const { return packet->root()["apps"][index[i - (games ? PocketGames::count : 0)]]; }
  static void mark(Canvas& c, int y, const char* icon) {
    // Thirteen-pixel marks correspond to the six folio.app/1 icon names.
    static constexpr struct {
      const char* name;
      uint16_t rows[13];
    } marks[] = {
        {"cup", {0x440, 0x220, 0x440, 0, 0x1ff8, 0x100f, 0x1009, 0x1009, 0x100f, 0x810, 0x7e0, 0, 0x1ffc}},
        {"bag", {0xe0, 0x110, 0x110, 0x7fc, 0x802, 0x882, 0x1fff, 0x1249, 0x1249, 0x1249, 0x1249, 0xffe, 0}},
        {"leaf", {0, 0x1e, 0xe2, 0x102, 0x214, 0x42c, 0x444, 0x488, 0x510, 0x5e0, 0x600, 0x800, 0}},
        {"star", {0x40, 0xe0, 0xe0, 0x1f0, 0x1fff, 0xffe, 0x7fc, 0x3f8, 0x3f8, 0x7fc, 0x71c, 0x604, 0}},
        {"flag", {0, 0xff0, 0x8de, 0x8b2, 0x8b2, 0x8b2, 0xf92, 0x87e, 0x800, 0x800, 0x800, 0x800, 0}},
        {"book",
         {0, 0x1c1c, 0x13e4, 0x1144, 0x1144, 0x1d5c, 0x1144, 0x1d5c, 0x1144, 0x1144, 0x1e7c, 0x180, 0}}};
    for (const auto& m : marks) {
      if (strcmp(icon, m.name)) continue;
      for (int j = 0; j < 13; j++)
        for (int i = 0; i < 13; i++)
          if (m.rows[j] & (1 << (12 - i))) c.box(38 + 3 * i, y + 22 + 3 * j, 3, 3);
      break;
    }
  }

 public:
  static constexpr int PerPage = 6;
  static int top(int i) { return 177 + i % PerPage * 89; }
  void enter(bool showGames) {
    if (packet && showGames == games) return;
    leave();
    games = showGames;
    char scratch[320]{};
    error = Shelf::load(packet.emplace(), scratch);
    if (error) return;
    if (!games && CardSnapshot::recover(PhoneInstall::live) && Storage.exists(PhoneInstall::live)) {
      if (!edition.emplace().file(PhoneInstall::live, 16384) || !PhoneInstall::validEdition(edition->root()))
        edition.reset();
    }
    int i = 0;
    for (auto item : packet->root()["apps"].as<folio::Array>()) {
      if ((strncmp(folio::str(item["id"]), "game_", 5) == 0) == games && count < 12) index[count++] = i;
      ++i;
    }
  }
  void leave() {
    packet.reset();
    edition.reset();
    count = 0;
    games = false;
    error = nullptr;
  }
  int size() const { return count + (games ? PocketGames::count : int(edition.has_value())); }
  bool live(int i) const { return edition && i == count; }
  folio::Value snapshot() const { return edition->root(); }
  const char* id(int i) const { return live(i) ? "#edition" : folio::str(app(i)["id"]); }
  bool fresh(int i) const { return !builtIn(i) && folio::same(PhoneInstall::arrival, id(i)); }
  int arrival(int current) const {
    if (PhoneInstall::focus)
      for (int i = 0; i < size(); i++)
        if (fresh(i)) {
          PhoneInstall::focus = false;
          return i;
        }
    return current;
  }
  void paint(Canvas& c, int selected, const Pins& pins) const {
    if (error && !games) {
      c.text(32, 228, 27, "Couldn’t open Apps", 410, 1, true);
      c.text(32, 282, 22, error, 410, 4);
      return;
    }
    const int first = selected / PerPage * PerPage;
    char buf[40];
    snprintf(buf, sizeof(buf), games ? "Games   ·   %d" : "On this reader   ·   %d", size());
    c.text(26, 157, 21, buf, 292, 1, true);
    if (size() > PerPage) {
      snprintf(buf, sizeof(buf), "Page %d of %d", selected / PerPage + 1, (size() + PerPage - 1) / PerPage);
      c.text(310, 157, 19, buf, 150, 1, false, true);
    }
    for (int i = first; i < std::min(first + PerPage, size()); ++i) {
      const int y = top(i);
      if (i > first) c.box(28, y - 3, 424, 1);
      if (builtIn(i) && i >= 2) {
        // Ink clips to the playfield. Offset into the list only after clipping.
        struct Icon { Canvas& canvas; int top; } icon{c, y + 21};
        arcade::Ink art{&icon, [](void* ctx, int x, int v, bool) {
          auto& target = *static_cast<Icon*>(ctx);
          target.canvas.pixel(38 + x, target.top + v);
        }};
        if (i == 2) {
          art.line(19, 2, 2, 38, 4); art.line(19, 2, 36, 38, 4);
          art.line(2, 38, 19, 30, 4); art.line(19, 30, 36, 38, 4);
          art.disc(19, 20, 3);
        } else if (i == 3) {
          for (int r = 0; r < 2; ++r)
            for (int t = 0; t < 3; ++t) art.box(t * 14, r * 9, 11, 6);
          art.disc(22, 25, 4); art.box(3, 34, 25, 5);
        } else {
          art.disc(10, 10, 7); art.ring(28, 20, 7, 3);
          art.line(1, 27, 18, 37, 5); art.line(23, 37, 39, 29, 5);
        }
        c.text(96,y+34,25,PocketGames::name(i),345,1,true);
        c.text(96,y+63,19,PocketGames::description(i),345);
        continue;
      }
      if (builtIn(i)) {
        for (int tile = 0; tile < 25; tile++) {
          const int x = 39 + 8 * (tile % 5), v = y + 22 + 8 * (tile / 5);
          if (!i) {
            c.box(x, v, 7, 7);
            if (!(0x137c84 & (1 << tile))) c.box(x + 1, v + 1, 5, 5, true);
          } else if (tile < 5 || tile >= 20 || tile % 5 == 0 || tile % 5 == 4 || tile == 11 || tile == 12) {
            c.box(x, v, 7, 7);
            if (tile == 12) c.box(x + 1, v + 1, 5, 5, true);
          } else if (tile == 13) {
            for (int d = 0; d < 7; ++d) {
              c.box(x + d, v + d, 1, 1);
              c.box(x + 6 - d, v + d, 1, 1);
            }
          }
        }
        c.text(96, y + 34, 25, PocketGames::name(i), 345, 1, true);
        c.text(96, y + 63, 20, i ? "Push the crate onto the X." : "Turn off every lit window.", 345);
        continue;
      }
      if (fresh(i)) c.text(372, y + 33, 17, "NEW", 72, 1, true, true);
      if (live(i)) {
        mark(c, y, "book");
        c.text(96, y + 34, 25, folio::str(snapshot()["name"]), fresh(i) ? 270 : 345, 1, true);
        char label[100];
        snprintf(label, sizeof(label), "Saved page   ·   %s", folio::str(snapshot()["at"]));
        c.text(96, y + 63, 20, label, 345);
        continue;
      }
      folio::Value sprite;
      if (games)
        for (auto screen : app(i)["screens"].as<folio::Array>()) {
          sprite = screen["board"]["sprite"];
          if (!sprite.isNull()) break;
        }
      if (games && !sprite.isNull()) {
        for (int j = 0; j < 11; j++)
          for (int x = 0; x < 11; x++)
            if (folio::str(sprite[j])[x] == '#') c.box(41 + x * 3, y + 25 + j * 3, 3, 3);
      } else
        mark(c, y, folio::str(app(i)["icon"]));
      const bool pinned = !fresh(i) && pins.index(id(i)) >= 0;
      c.text(96, y + 34, 25, folio::str(app(i)["name"]), fresh(i) ? 270 : pinned ? 310 : 345, 1, true);
      c.text(96, y + 63, 20, folio::str(app(i)["description"]), 345);
      if (pinned) {
        c.box(424, y + 16, 15, 18);
        for (int j = 0; j < 7; ++j) c.box(424 + j, y + 27 + j, 15 - j * 2, 1, true);
      }
    }
    if (!games && !size() && !error) {
      c.text(32, 249, 28, "Add your first app", 416, 1, true);
      c.text(32, 314, 22, "Choose an app in Folio, review it and send it with Menu > Sync phone.", 416, 4);
    }
    c.text(24, 728, 18, games ? "Side keys switch tabs" : "Pin or remove apps in Menu > Manage apps", 432, 1,
           false, true);
  }
};
}  // namespace core
