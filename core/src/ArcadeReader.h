#pragma once
#include "Chrome.h"
#include "Records.h"
#include "Arcade.h"
#include <variant>

namespace core {
class ArcadeReader {
  template<class T> struct Slot {
    arcade::Round<T> round;
    folio::Record<arcade::Round<T>> file;
    bool open(const char* path, unsigned seed) {
      if (!file.load(path, 1, round) || !round.valid()) round.reset(seed);
      return !file.failed() && round.valid();
    }
    bool save() { return round.valid() && file.save(round); }
  };
  using Orbit = Slot<arcade::Orbit>;
  using Wall = Slot<arcade::Wall>;
  using Table = Slot<arcade::Table>;
  std::variant<Orbit, Wall, Table> slot;
  // Persist only on leaving a changed board. Redraws and repeated sleep
  // requests must not cause SD writes.
  bool dirty = false;
  static void plot(void* ctx, int x, int y, bool black) {
    auto& frame = static_cast<Canvas*>(ctx)->frame;
    x += 24;
    y += 132;
    uint8_t& b = frame.framebuffer[(479-x)*100 + (y >> 3)];
    const uint8_t mask = 128 >> (y & 7);
    if (black) b &= ~mask;
    else b |= mask;
  }
 public:
  bool begin(int id) {
    dirty = false;
    switch (id) {
      case arcade::ColdOrbit: return slot.emplace<Orbit>().open("arc-orbit", 1);
      case arcade::Breakwater: return slot.emplace<Wall>().open("arc-wall", 1);
      case arcade::Starboard: return slot.emplace<Table>().open("arc-table", 1);
      default: return false;
    }
  }
  bool save() {
    if (dirty && !std::visit([](auto& s) { return s.save(); }, slot)) return false;
    dirty = false;
    return true;
  }
  void key(Key k) {
    using A = arcade::Action;
    if (k == Key::Back || k == Key::Power) return;
    auto a = k == Key::Up ? A::Up : k == Key::Down ? A::Down :
             k == Key::Left ? A::Left : k == Key::Right ? A::Right : A::Fire;
    std::visit([&](auto& s) { s.round.act(a); }, slot);
    dirty = true;
  }
  void paint(Canvas& c) const {
    int id = static_cast<int>(slot.index());
    const auto& ui = arcade::controls[id];
    arcade::Ink ink{&c, plot};
    auto h = std::visit([&](const auto& s) {
      s.round.world.draw(ink);
      return s.round.status();
    }, slot);
    char line[96];
    c.text(24, 81, 26, ui.name, 260, 1, true, false, true);
    snprintf(line, sizeof(line), "%d pts", h.score);
    c.text(287, 81, 21, line, 169, 1, true, true);
    snprintf(line, sizeof(line), "%s %d    /    Lives %d", id == arcade::Breakwater ? "Wall" :
             id == arcade::Starboard ? "Set" : "Wave", h.stage, h.lives);
    c.text(24, 114, 19, line, 258);
    if (h.count >= 0) snprintf(line, sizeof(line), "%s %d", h.extra, h.count);
    else snprintf(line, sizeof(line), "%s", h.extra);
    c.text(287, 114, 19, line, 169, 1, true, true);
    c.outline(21,129,438,518);
    int size = 21;
    while (size > 16 && *Canvas::fit(c.fonts, h.message, size, 432, 0, false).next) --size;
    c.text(24, 681, size, h.message, 432, 1, false, true);
    if (!h.over) {
      snprintf(line, sizeof(line), "Side up   %s     /     Down   %s", ui.up, ui.down);
      c.text(24, 722, 19, line, 432, 1, true, true);
    } else c.text(24, 722, 19, "Select starts a new run", 432, 1, true, true);
    const bool power = id == arcade::Starboard && !strcmp(arcade::primary(id,h), "Launch");
    c.hints(arcade::primary(id,h), "Save", h.over ? nullptr : power ? "Less" : ui.left,
            h.over ? nullptr : power ? "More" : ui.right);
  }
};
}  // namespace core
