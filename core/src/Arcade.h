#pragma once
#include "ArcadeOrbit.h"
#include "ArcadeWall.h"
#include "ArcadeTable.h"

namespace arcade {
enum Title { ColdOrbit, Breakwater, Starboard, Count };
struct Controls {
  const char *name, *description, *key, *left, *right, *up, *down;
};
constexpr Controls controls[Count] = {
  {"Cold Orbit", "Split rocks. Catch a spread shot.", "Fire", "Turn", "Turn", "Thrust", "Coast"},
  {"Breakwater", "Clear six walls with a paddle.", "Serve", "Move", "Move", "Fine left", "Fine right"},
  {"Starboard", "Light every bumper on the table.", "Launch", "Flip", "Flip", "Both", "Coast"},
};
inline const char* primary(int id, const Hud& h) {
  if (h.over) return "Replay";
  if (h.primary) return h.primary;
  return controls[id].key;
}

// Slots retain independent worlds. A new seed is used only on a fresh run.
// Shape and rules are firmware code. Card data contains no instructions.
template<class World> struct Round {
  unsigned seed = 0, turns = 0;
  World world{};
  void reset(unsigned next) {
    seed = next ? next : 1;
    turns = 0;
    world = {};
    world.start(seed);
  }
  Hud status() const {
    Hud h;
    world.hud(h);
    return h;
  }
  bool valid() const { return seed && world.valid(); }
  void act(Action input) {
    if (status().over) {
      if (input == Action::Fire) reset(seed * 1664525u + 1013904223u);
      return;
    }
    world.step(input);
    ++turns;
  }
};
}  // namespace arcade
