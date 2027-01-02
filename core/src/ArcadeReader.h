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
  void restart() {
    std::visit([](auto& s) { s.round.reset(1); }, slot);
    dirty = true;
  }
  void guide(Canvas& c, bool confirm) const {
    const int id = int(slot.index());
    pageTitle(c, arcade::controls[id].name);
    if (confirm) {
      c.text(24, 223, 30, "Start a new run?", 432, 1, true);
      c.text(24, 282, 24, "You’ll lose this run. Your other games will stay as they are.", 432, 4);
      c.hints("Start", "Cancel", nullptr, nullptr);
      return;
    }
    struct Tip { const char *goal, *arrows, *sides, *select, *tip; };
    static constexpr Tip tips[] = {
      {"Break every rock in the wave.", "Turn the ship left or right",
       "Thrust with Up, coast with Down", "Fire in the direction you face",
       "Keep your momentum as you turn. Fly over a diamond for four spread shots or six heavy shots."},
      {"Clear all six walls.", "Slide the paddle",
       "Fine left with Up, right with Down", "Serve the ball or let it travel",
       "Aim with the edges of your paddle. Catch a striped block to widen it for four returns."},
      {"Light four bumpers for 500 points.", "Set power, then flip left or right",
       "Flip both with Up, coast with Down", "Launch or nudge the ball",
       "When a flipper darkens, press that arrow to strike. Coast to roll the ball towards the tip."}
    };
    const auto& t = tips[id];
    auto hud = std::visit([](const auto& s) { return s.round.status(); }, slot);
    char summary[80];
    snprintf(summary, sizeof(summary), "%d pts    /    %s %d    /    %d %s", hud.score,
             id == 0 ? "Wave" : id == 1 ? "Wall" : "Set", hud.stage, hud.lives,
             hud.lives == 1 ? "life" : "lives");
    c.text(24, 180, 22, summary, 432, 1, true);
    c.text(24, 231, 23, t.goal, 432, 2);
    auto row = [&](int y, const char* name, const char* meaning) {
      c.box(24, y - 26, 432, 1);
      c.text(24, y + 9, 20, name, 116, 1, true);
      c.text(144, y + 9, 21, meaning, 310, 2);
    };
    row(325, "Arrows", t.arrows);
    row(415, "Side keys", t.sides);
    row(505, "Select", t.select);
    c.box(24, 571, 432, 1);
    c.text(24, 610, 21, t.tip, 432, 5);
    c.hints("Resume", "Save+exit", nullptr, "New run");
  }
  void key(Key k) {
    using A = arcade::Action;
    if (k == Key::Back || k == Key::Power) return;
    auto a = k == Key::Up ? A::Up : k == Key::Down ? A::Down :
             k == Key::Left ? A::Left : k == Key::Right ? A::Right : A::Fire;
    std::visit([&](auto& s) {
      if (s.round.act(a)) dirty = true;
    }, slot);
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
    const bool power = id == arcade::Starboard && !strcmp(arcade::primary(id,h), "Launch");
    if (power) {
      c.text(24, 722, 19, "Arrows set the launch power", 432, 1, true, true);
    } else if (!h.over) {
      snprintf(line, sizeof(line), "Side up   %s     /     Down   %s", ui.up, ui.down);
      c.text(24, 722, 19, line, 432, 1, true, true);
    } else c.text(24, 722, 19, "Select starts a new run", 432, 1, true, true);
    c.hints(arcade::primary(id,h), "Menu", h.over ? nullptr : power ? "Less" : ui.left,
            h.over ? nullptr : power ? "More" : ui.right);
  }
};
}  // namespace core
