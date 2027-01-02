// Test harness. Stream a deterministic command trace and export each frame.
// Keeping this independent of player.cpp catches differences in the WASM bridge.
#include "../core/src/Arcade.h"
#include <cassert>
#include <cstdio>
#include <cstring>
namespace {
unsigned char screen[arcade::Ink::Width * arcade::Ink::Height];
void draw(void*, int x, int y, bool ink) {
  assert(x >= 0 && x < arcade::Ink::Width && y >= 0 && y < arcade::Ink::Height);
  screen[y * arcade::Ink::Width + x] = ink;
}
template<class T> void replay(const char* commands) {
  arcade::Round<T> game;
  game.reset(1);
  arcade::Ink pen{nullptr, draw};
  for (const char* key=commands; *key; ++key) {
    if (*key != '-') {
      assert(*key >= '0' && *key <= '4');
      game.act(static_cast<arcade::Action>(*key - '0'));
    }
    assert(game.valid());
    std::memset(screen, 0, sizeof(screen));
    game.world.draw(pen);
    auto h = game.status();
    std::printf("%d,%d,%d,%d,%d,%u\n", h.score, h.lives, h.stage, h.count, h.over ? 1 : 0, game.turns);
    std::fwrite(screen, 1, sizeof(screen), stdout);
  }
}
}
int main(int argc, char** argv) {
  if (argc != 4) return 1;
  replay<arcade::Orbit>(argv[1]);
  replay<arcade::Wall>(argv[2]);
  replay<arcade::Table>(argv[3]);
}
