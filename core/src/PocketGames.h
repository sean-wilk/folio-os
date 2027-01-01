#pragma once
#include "Chrome.h"
#include "Records.h"

namespace core {
// Two original, untimed board games. No animation or per-move card writes.
class PocketGames {
  struct State {
    uint32_t level = 0, moves = 0, cursor = 0, board = 0;
  } s;
  folio::Record<State> record;
  int game = -1;
  static constexpr int Stages = 6;
  // Each level is constructed by applying these switches to a dark board.
  static constexpr uint32_t switches[Stages] = {1u << 12, 0x10040, 0x21008, 0x110044, 0x01050101, 0x111411};
  static constexpr const char* bays[Stages] = {
      "########.....##.....##@B.x.##.....##.....########",
      "#########@..###.....##.B.x.##.....##.#...########",
      "########....####.##.##xB...##@.#..##.....########",
      "########...#.##...B.##x.#..##....####@#..########",
      "########...#.##.#...##..@B.##..#..##x##..########",
      "########....###....###.B.####.#@..##....x########",
  };
  static uint32_t lights(int at) {
    uint32_t m = 1u << at;
    return m | (at >= 5 ? m >> 5 : 0) | (at < 20 ? m << 5 : 0) | (at % 5 ? m >> 1 : 0) |
           (at % 5 != 4 ? m << 1 : 0);
  }
  void setup(int index) {
    s = {unsigned(index), 0, 12, 0};
    if (game == 0) {
      for (int i = 0; i < 25; i++)
        if (switches[index] & (1u << i)) s.board ^= lights(i);
    } else {
      const auto* map = bays[index];
      s.cursor = strchr(map, '@') - map;
      s.board = strchr(map, 'B') - map;
    }
  }
  bool valid() const {
    if (s.level >= Stages || s.moves > 99999) return false;
    if (!game) return s.cursor < 25 && s.board < (1u << 25);
    auto map = bays[s.level];
    return s.cursor < 49 && s.board < 49 && s.cursor != s.board && map[s.cursor] != '#' &&
           map[s.board] != '#';
  }
  void windows(Canvas& c) const {
    for (unsigned i = 0; i < 25; i++) {
      int x = 32 + 84 * (i % 5), y = 208 + 84 * (i / 5);
      if (i == s.cursor) c.rounded(x, y, 80, 80);
      // Four panes and a sill, reversed over the selected tile.
      c.box(x + 17, y + 13, 46, 50, true);
      c.box(x + 21, y + 17, 38, 42, true);
      c.box(x + 12, y + 65, 56, 4, true);
      if (s.board & (1u << i))
        for (int j = 0; j < 4; j++) c.box(x + 24 + (j % 2) * 18, y + 20 + (j / 2) * 20, 14, 16, true);
    }
  }
  static void sprite(Canvas& c, int x, int y, const uint16_t* bits) {
    for (int row = 0; row < 11; row++)
      for (int col = 0; col < 11; col++)
        if (bits[row] & (1u << (10 - col))) c.box(x + 8 + col * 4, y + 8 + row * 4, 4, 4);
  }
  void warehouse(Canvas& c) const {
    static constexpr uint16_t robot[] = {0x020, 0x020, 0x1fc, 0x306, 0x356, 0x306,
                                         0x1fc, 0x2fa, 0x2fa, 0x088, 0x1dc};
    static constexpr uint16_t crate[] = {0x7ff, 0x7ff, 0x603, 0x713, 0x6a3, 0x643,
                                         0x6a3, 0x713, 0x603, 0x7ff, 0x7ff};
    static constexpr uint16_t target[] = {0x000, 0x000, 0x102, 0x084, 0x048, 0x030,
                                          0x048, 0x084, 0x102, 0x000, 0x000};
    for (unsigned i = 0; i < 49; i++) {
      int x = 30 + (i % 7) * 60, y = 205 + (i / 7) * 60;
      char tile = bays[s.level][i];
      if (tile == '#') {
        c.box(x + 1, y + 1, 58, 58);
        c.box(x + 1, y + 29, 58, 2, true);
        c.box(x + 29, y + 1, 2, 28, true);
      } else {
        if (tile == 'x') {
          for (int a : {3, 49})
            for (int b : {3, 49}) c.box(x + a, y + b, 8, 8);
          if (i != s.cursor && i != s.board) sprite(c, x, y, target);
        }
        if (i == s.cursor)
          sprite(c, x, y, robot);
        else if (i == s.board)
          sprite(c, x, y, crate);
        else if (tile != 'x')
          c.box(x + 29, y + 29, 2, 2);
      }
    }
  }

 public:
  static const char* name(int id) { return id ? "Cargo Bay" : "Night Shift"; }
  static const char* description(int id) {
    return id ? "Guide the little robot. Push one crate onto the X in each of six bays."
              : "Put the town to sleep. One switch changes up to five windows at once.";
  }
  bool active() const { return game >= 0; }
  bool solved() const { return !game ? s.board == 0 : bays[s.level][s.board] == 'x'; }
  unsigned level() const { return s.level; }
  bool start(int id) {
    game = id;
    if (!record.load(id ? "cargo" : "windows", 1, s) || !valid()) setup(0);
    return !record.failed();
  }
  bool key(Key k) {
    if (k == Key::Back) {
      game = -1;
      return record.save(s);
    }
    if (solved()) {
      if (k == Key::Open) setup((s.level + 1) % Stages);
      return true;
    }
    if (k == Key::Open) {
      if (game)
        setup(s.level);
      else {
        s.board ^= lights(s.cursor);
        if (s.moves < 99999) ++s.moves;
      }
      return true;
    }
    const int width = game ? 7 : 5;
    const int d = direction(k) * (horizontal(k) ? 1 : width);
    int pos = int(s.cursor) + d;
    if (game) {
      auto map = bays[s.level];
      if (map[pos] == '#') return true;
      if (pos == int(s.board)) {
        if (map[pos + d] == '#') return true;
        s.board = pos + d;
      }
      if (s.moves < 99999) ++s.moves;
    } else if (horizontal(k))
      pos = int(s.cursor / 5) * 5 + (int(s.cursor % 5) + d + 5) % 5;
    else
      pos = (pos + 25) % 25;
    s.cursor = pos;
    return true;
  }
  void paint(Canvas& c) const {
    pageTitle(c, name(game));
    char line[80];
    snprintf(line, sizeof(line), "%s %u / %d      %s %u", game ? "BAY" : "BLOCK", unsigned(s.level + 1),
             Stages, game ? "STEPS" : "SWITCHES", unsigned(s.moves));
    c.text(24, 182, 20, line, 432, 1, true, true);
    if (game)
      warehouse(c);
    else
      windows(c);
    if (solved()) {
      c.text(24, 683, 29, game ? "Delivery complete" : "All windows dark", 432, 1, true, true);
      c.hints(s.level == Stages - 1 ? "Replay" : "Next", "Save", nullptr, nullptr);
    } else {
      c.text(24, 672, 22, game ? "Push the crate onto the X." : "Turn off every lit window.", 432, 1, true,
             true);
      c.text(24, 707, 20, game ? "Use the arrows and side keys." : "OK flips a window and its neighbours.",
             432, 1, false, true);
      c.hints(game ? "Restart" : "Switch", "Save", "Left", "Right");
    }
  }
};
}  // namespace core
