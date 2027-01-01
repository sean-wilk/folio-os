#pragma once
#include <cstdint>
namespace core {
enum class Key : uint8_t { Back, Open, Left, Right, Up, Down, Power };
// InputManager supplies these physical positions in the same order as
// the keys under the X4 Classic screen. Keep icons and dispatch in sync.
constexpr Key bottomKeys[] = {Key::Back, Key::Open, Key::Left, Key::Right};
constexpr Key mappedKey(Key k, bool swapped) {
  if (!swapped) return k;
  return k == Key::Back ? Key::Open : k == Key::Open ? Key::Back : k;
}
inline int direction(Key k) { return k == Key::Up || k == Key::Left ? -1 : 1; }
inline int move(int at, int length, Key k) { return length ? (at + length + direction(k)) % length : 0; }
inline bool horizontal(Key k) { return k == Key::Left || k == Key::Right; }
inline const char* keyName(Key k) {
  constexpr const char* names[] = {"Back", "OK", "Left", "Right", "Side up", "Side down", "Power"};
  return names[unsigned(k)];
}

// Do not make a queued key wait behind a clock tick or Wi-Fi commit.
constexpr bool quietForBackground(uint32_t now, uint32_t lastInput, unsigned pending) {
  return !pending && now - lastInput >= 750;
}
struct Press {
  Key key;
  uint32_t at;
};

// Classic has seven discrete buttons. This is the only consumer of the raw
// SDK bitmask. One press per stable down edge, including while drawing or
// loading a book. Never repeat a held key or act on the power-on press.
class Controls {
  uint8_t last = 0xff, latch = 0;
  uint32_t changed = 0;
  bool armed = false;

 public:
  bool sample(uint8_t state, uint32_t now, Press& out) {
    if (state != last) {
      last = state;
      changed = now;
      return false;
    }
    if (now - changed < (state ? 15u : 20u)) return false;
    if (!state) {
      armed = true;
      latch = 0;
      return false;
    }
    if (!armed || state == latch || (state & (state - 1))) return false;
    // One button at a time. An overlap cannot retrigger the key still down.
    latch = state;
    for (unsigned i = 0; i <= unsigned(Key::Power); ++i) {
      if (state != (1u << i)) continue;
      out = {Key(i), changed};
      return true;
    }
    return false;
  }
};
}  // namespace core
