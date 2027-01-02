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
EXPORT(label) const char* label(int index) {
  switch(index) {
    case 0: return info.message;
    case 1: return info.extra;
    case 2: return primary(current, info);
    default: return controls[current].name;
  }
}
}
