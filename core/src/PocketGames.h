#pragma once
#include "Chrome.h"
#include "Records.h"
#include "ArcadeReader.h"

namespace core {
// Untimed puzzles and arcade games. No animation or per-move card writes.
class PocketGames {
  struct State {
    uint32_t level = 0, moves = 0, cursor = 0, board = 0;
  } s;
  folio::Record<State> record;
  ArcadeReader arcadeGame;
  int game = -1;
  enum class Prompt { None, Guide, Restart, SaveFailed, Discard };
  Prompt prompt = Prompt::None;
  bool puzzleChanged = false;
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
  static constexpr int count = 2 + arcade::Count;
  static const char* shortcut(int i) {
    static constexpr const char* ids[] = {"#night","#cargo","#orbit","#wall","#table"};
    return ids[i];
  }
  static int find(const char* id) {
    for(int i=0; i<count; ++i) if (!strcmp(shortcut(i),id)) return i;
    return -1;
  }
  static const char* name(int id) {
    if (id >= 2) return arcade::controls[id-2].name;
    return id ? "Cargo Bay" : "Night Shift";
  }
  bool suspend() {
    if (game >= 2) return arcadeGame.save();
    if (active() && puzzleChanged && !record.save(s)) return false;
    puzzleChanged = false;
    return true;
  }
  static const char* description(int id) {
    if (id >= 2) return arcade::controls[id-2].description;
    return id ? "Guide the little robot. Push one crate onto the X in each of six bays."
              : "Put the town to sleep. One switch changes up to five windows at once.";
  }
  int timedGame() const { return prompt == Prompt::None && game >= 2 ? game - 2 : -1; }
  bool active() const { return game >= 0; }
  bool solved() const { return !game ? s.board == 0 : bays[s.level][s.board] == 'x'; }
  unsigned level() const { return s.level; }
  bool start(int id) {
    if (id < 0 || id >= count) return false;
    game = id;
    prompt = Prompt::None;
    puzzleChanged = false;
    if (game >= 2) return arcadeGame.begin(game-2);
    if (!record.load(id ? "cargo" : "windows", 1, s) || !valid()) setup(0);
    return !record.failed();
  }
  bool key(Key k) {
    // No input in the guide advances the board. Leaving via Back twice
    // saves once. Failed saves have their own retry and discard flow.
    if (game >= 2 && prompt == Prompt::None && k == Key::Back) {
      prompt = Prompt::Guide;
      return true;
    }
    if (prompt == Prompt::Restart) {
      if (k == Key::Back) prompt = Prompt::Guide;
      if (k == Key::Open) {
        arcadeGame.restart();
        prompt = Prompt::None;
      }
      return true;
    }
    if (prompt == Prompt::Guide) {
      if (k == Key::Open) prompt = Prompt::None;
      if (k == Key::Right) prompt = Prompt::Restart;
      if (k != Key::Back) return true;
      prompt = Prompt::None;
    }
    if (prompt == Prompt::Discard) {
      if (k == Key::Back) prompt = Prompt::SaveFailed;
      if (k == Key::Open) game = -1;
      return true;
    }
    if (prompt == Prompt::SaveFailed) {
      if (k == Key::Back) prompt = Prompt::None;
      if (k == Key::Right) prompt = Prompt::Discard;
      if (k != Key::Open) return true;
      k = Key::Back;  // Retry the same save without taking another turn.
    }
    if (k == Key::Back) {
      if (!suspend()) {
        prompt = Prompt::SaveFailed;
        return false;
      }
      game = -1;
      return true;
    }
    if (game >= 2) {
      arcadeGame.key(k);
      return true;
    }
    puzzleChanged = true;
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
    if (prompt == Prompt::Guide || prompt == Prompt::Restart)
      return arcadeGame.guide(c, prompt == Prompt::Restart);
    if (prompt != Prompt::None) {
      pageTitle(c, name(game));
      if (prompt == Prompt::Discard) {
        c.text(24, 222, 29, "Leave without saving?", 432, 1, true);
        c.text(24, 286, 24, "You’ll lose any progress since the last save.", 432, 3);
        c.hints("Leave", "Cancel", nullptr, nullptr);
      } else {
        c.text(24, 222, 29, "Couldn’t save to the card", 432, 1, true);
        c.text(24, 286, 24, "Your game is still open. Retry to save and leave, or resume playing.", 432, 4);
        c.text(24, 466, 22, "If the reader goes to sleep, you may lose unsaved progress.", 432, 4);
        c.hints("Retry", "Resume", nullptr, "Leave?");
      }
      return;
    }
    if (game >= 2) return arcadeGame.paint(c);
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
