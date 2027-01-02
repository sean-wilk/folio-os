// Browser port of the same 432 × 512 monochrome field used by Daily.
// No network, file access, timer, JS callbacks or dynamically supplied code.
#include "../core/src/Arcade.h"
namespace {
using namespace arcade;
unsigned char pixels[Ink::Width * Ink::Height];
Round<Orbit> orbit;
Round<Wall> wall;
Round<Table> table;
int current;
Hud info;
unsigned turns;
void dot(void*, int x, int y, bool black) {
  pixels[y * Ink::Width + x] = black ? 1 : 0;
}
template<class T> void apply(Round<T>& state, int command, unsigned seed) {
  if (!state.seed || seed) state.reset(seed);
  if (command >= 0 && command <= 4) state.act(Action(command));
  info = state.status();
  turns = state.turns;
  Ink ink{nullptr, dot};
  state.world.draw(ink);
}
}
extern "C" {
void* memset(void* ptr, int n, __SIZE_TYPE__ length) {
  auto *p = static_cast<unsigned char*>(ptr);
  for (__SIZE_TYPE__ i=0; i<length; i++) p[i]=n;
  return ptr;
}
void* memcpy(void* ptr, const void* data, __SIZE_TYPE__ length) {
  auto *p = static_cast<unsigned char*>(ptr);
  auto *q = static_cast<const unsigned char*>(data);
  for (__SIZE_TYPE__ i=0; i<length; i++) p[i]=q[i];
  return ptr;
}
#define EXPORT(name) __attribute__((export_name(#name)))
EXPORT(play) const unsigned char* play(int game, int command, unsigned seed) {
  if (unsigned(game)>=Count) return nullptr;
  current = game;
  memset(pixels,0,sizeof(pixels));
  if (game==ColdOrbit) apply(orbit,command,seed);
  else if (game==Breakwater) apply(wall,command,seed);
  else apply(table,command,seed);
  return pixels;
}
EXPORT(metric) int metric(int index) {
  switch(index) {
    case 0: return info.score;
    case 1: return info.lives;
    case 2: return info.stage;
    case 3: return info.count;
    case 4: return info.over;
    default: return turns;
  }
}
// Read-only coordinates for a spoken alternative to the playfield. Keep
// prediction in the same world that draws the sight and landing arrow.
EXPORT(cue) int cue(int index) {
  if (current == ColdOrbit) {
    const auto& w = orbit.world;
    if (!index) return w.angle * 15;
    const Orbit::Rock* nearest = nullptr;
    for (const auto& r : w.rocks) if (r.size &&
        (!nearest || Orbit::range(w.ship, r.b) < Orbit::range(w.ship, nearest->b))) nearest = &r;
    if (nearest) {
      if (index == 1) return Orbit::delta(nearest->b.x - w.ship.x, Orbit::W * Orbit::Q) / Orbit::Q;
      if (index == 2) return Orbit::delta(nearest->b.y - w.ship.y, Orbit::H * Orbit::Q) / Orbit::Q;
      if (index == 3) return w.linedUp(*nearest);
    }
  } else if (current == Breakwater) {
    const auto& w = wall.world;
    if (index == 0) return w.paddle;
    if (index == 1) return w.landing();
    if (index == 2) return w.half();
    if (index == 3) return w.y / Wall::Q;
    if (index == 4) return w.vy > 0;
  } else if (current == Starboard) {
    const auto& w = table.world;
    if (index == 0) return w.x / Table::Unit;
    if (index == 1) return w.y / Table::Unit;
    if (index == 2) return w.vy > 0;
  }
  return 0;
}
EXPORT(label) const char* label(int index) {
  switch(index) {
    case 0: return info.message;
    case 1: return info.extra;
    case 2: return primary(current, info);
    default: return controls[current].name;
  }
}
}
