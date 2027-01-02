#pragma once
#include "ArcadeBase.h"

namespace arcade {
// Breakwater. Units of flight are quarter pixels. Each press moves the
// paddle once. Empty stretches of flight run faster than the approach.
struct Wall {
  static constexpr int Q = 4, Ticks = 28, Columns = 7, Rows = 5, Tiles = Columns * Rows;
  static constexpr int Stages = 6, Radius = 7, Deck = 461, Catch = (Deck - Radius) * Q;
  static constexpr int West = 11 * Q, East = (431 - 11) * Q, North = 8 * Q;
  static constexpr int Trail = 8;
  enum Phase { Serve, Flight, Sunk, Clear };
  enum Event { Aim, Glide, Chip, Break, Drop, Wide, Return, Miss, Next, Last };
  int level, lives, score, phase, event, mirror;
  int paddle, wide, x, y, vx, vy;
  int capsuleX, capsuleY, flash, remaining, chain;
  int trailX[Trail], trailY[Trail], dots;
  unsigned char brick[Tiles];  // 0 empty, 1 glass, 2 armour, 3 a width capsule

  static int clip(int n, int a, int b) { return n < a ? a : n > b ? b : n; }
  static int magnitude(int n) { return n < 0 ? -n : n; }
  static int left(int i) { return 9 + 60 * (i % Columns); }
  static int top(int i) { return 37 + 37 * (i / Columns); }
  int half() const { return wide ? 84 : 56; }

  // Seven columns, five courses. Wider channels invite side and ceiling shots.
  int original(int i) const {
    static constexpr char walls[Stages][Tiles + 1] = {
        ".##.##." "#..#..#" ".#...#." "..#.#.." "...W...",
        "#..#..#" ".#.#.#." "..#X#.." ".W...W." "#.....#",
        "..#.#.." ".#X.X#." "W..#..W" ".#X.X#." "..#.#..",
        "###.###" "#X...X#" ".W.#.W." "..#X#.." "...#...",
        "X#.W.#X" "..X.X.." "#..#..#" "W.#X#.W" ".X...X.",
        "X##X##X" ".W...W." "#.XXX.#" "X.#W#.X" ".#...#."};
    if (mirror) i += Columns - 1 - 2 * (i % Columns);
    char tile = walls[level - 1][i];
    return tile == '#' ? 1 : tile == 'X' ? 2 : tile == 'W' ? 3 : 0;
  }

  void angle(int speed) {
    // Keep the speed near 3.5 pixels/tick without floating point or trig.
    static constexpr int rise[] = {14,14,14,14,13,13,13,12,11,11,10,9,8};
    vx = clip(speed, -12, 12);
    if (magnitude(vx) < 3) vx = speed < 0 ? -3 : 3;
    vy = -rise[magnitude(vx)];
  }
  void dock(int note) {
    phase = Serve;
    event = note;
    wide = chain = dots = capsuleX = capsuleY = 0;
    paddle = 216;
    x = paddle * Q;
    y = Catch;
    flash = -1;
    angle(mirror ? -5 : 5);
  }
  void rack() {
    remaining = 0;
    for (int i = 0; i < Tiles; ++i) {
      brick[i] = static_cast<unsigned char>(original(i));
      if (brick[i]) ++remaining;
    }
    dock(level == 1 ? Aim : Next);
  }
  void start(unsigned seed) {
    level = 1;
    lives = 3;
    score = 0;
    mirror = int(seed & 1u);
    for (int i = 0; i < Trail; ++i) trailX[i] = trailY[i] = 0;
    rack();
  }

  bool valid() const {
    if (level < 1 || level > Stages || score < 0 || score > 999999 || lives < 0 || lives > 4 ||
        phase < Serve || phase > Clear || (phase == Sunk) != (lives == 0) ||
        (phase == Clear && level != Stages) || event < Aim || event > Last ||
        mirror < 0 || mirror > 1 || wide < 0 || wide > 4 || chain < 0 || chain > 9 ||
        paddle < half() + 4 || paddle > 427 - half() || x < West || x > East || y < North || y > Catch ||
        vx < -12 || vx > 12 || magnitude(vx) < 3 || vy < -14 || vy > 14 || magnitude(vy) < 8 ||
        (phase == Serve && (x != paddle * Q || y != Catch || vy >= 0)) ||
        capsuleX < 0 || capsuleX >= 432 || capsuleY < 0 || capsuleY >= Deck ||
        flash < -1 || flash >= Tiles || dots < 0 || dots > Trail) return false;
    int total = 0;
    for (int i = 0; i < Tiles; ++i) {
      if (!brick[i]) continue;
      int value = original(i);
      if (brick[i] != value && !(brick[i] == 1 && value == 2)) return false;
      ++total;
    }
    for (int i = 0; i < dots; ++i)
      if (trailX[i] < 0 || trailX[i] >= 432 || trailY[i] < 0 || trailY[i] >= 512) return false;
    return total == remaining && (total == 0) == (phase == Clear) &&
           (phase != Flight || contact(x, y) < 0);
  }

  // Circle against the closest point of each live tile, including its corners.
  int contact(int a, int b) const {
    if (b < (top(0) - Radius) * Q || b > (top(Tiles - 1) + 27 + Radius) * Q) return -1;
    for (int i = 0; i < Tiles; ++i) {
      if (!brick[i]) continue;
      int u = a - left(i) * Q, v = b - top(i) * Q;
      int dx = u - clip(u, 0, 54 * Q), dy = v - clip(v, 0, 27 * Q);
      if (dx * dx + dy * dy <= Radius * Radius * Q * Q) return i;
    }
    return -1;
  }
  void award(int points) { score = clip(score + points, 0, 999999); }
  void strike(int i) {
    flash = i;
    if (brick[i] == 2) {
      brick[i] = 1;
      award(5);
      event = Chip;
      return;
    }
    if (brick[i] == 3 && !capsuleY) {
      capsuleX = left(i) + 27;
      capsuleY = top(i) + 13;
      event = Drop;
    } else if (event != Drop) event = Break;
    brick[i] = 0;
    award(10 + 5 * chain);
    chain = clip(chain + 1, 0, 9);
    if (--remaining) return;
    award(level * 100);
    if (level == Stages) {
      phase = Clear;
      return;
    }
    if (lives < 4) ++lives;
    ++level;
    rack();
  }
  void fall() {
    if (!capsuleY) return;
    capsuleY += 54;
    if (capsuleY < Deck - 8) return;
    if (magnitude(paddle - capsuleX) <= half() + 8) {
      wide = 4;
      paddle = clip(paddle, half() + 4, 427 - half());
      award(25);
      event = Wide;
    }
    capsuleY = 0;
  }

  // A square strike preserves the incoming horizontal momentum. Bank off
  // either edge or sweep during the return to add spin in that direction.
  void bounce(int travel) {
    int impact = (x - paddle * Q) * 10 / (half() * Q);
    int spin = travel * 4 / 60;
    int next = impact + spin + vx;
    angle(next ? next : (vx < 0 ? -3 : 3));
    chain = 0;
    if (wide) --wide;
    if (event == Glide) event = remaining == 1 ? Last : Return;
  }

  void tick(int travel) {
    // Resolve the two axes separately. Both displacements are well below
    // the radius, so even the thinnest tile can't be skipped between tests.
    int u = x + vx;
    if (u < West || u > East) {
      u = 2 * (u < West ? West : East) - u;
      vx = -vx;
    }
    int side = contact(u, y);
    if (side >= 0) {
      vx = -vx;
      strike(side);
      if (phase != Flight) return;
    } else x = u;

    int v = y + vy;
    if (v < North) {
      v = 2 * North - v;
      vy = -vy;
    }
    if (v >= Catch && vy > 0) {
      if (magnitude(x - paddle * Q) > (half() + Radius / 2) * Q) {
        if (--lives) dock(Miss);
        else {
          phase = Sunk;
          y = Catch;
        }
        return;
      }
      y = 2 * Catch - v;
      bounce(travel);
      return;
    }
    int face = contact(x, v);
    if (face >= 0) {
      vy = -vy;
      if (face != side) strike(face);  // a corner strike is one impact on armour
    } else y = v;
  }

  int prepare(Action action) {
    int delta = action == Action::Left ? -60 : action == Action::Right ? 60 :
                action == Action::Up ? -30 : action == Action::Down ? 30 : 0;
    const int old = paddle;
    paddle = clip(paddle + delta, half() + 4, 427 - half());
    const int travel = paddle - old;
    if (phase == Serve && delta) {
      x = paddle * Q;
      angle(delta < 0 ? (delta == -60 ? -9 : -4) : (delta == 60 ? 9 : 4));
      event = Aim;
      return 0;
    }
    event = Glide;
    phase = Flight;
    dots = 0;
    flash = -1;
    fall();
    return travel;
  }

  void step(Action action) {
    if (phase == Clear || phase == Sunk) return;
    const int travel = prepare(action);
    if (phase == Serve) return;
    // Compress long flights but stop for a tile or ceiling hit. Take normal
    // steps near the paddle and whenever a capsule needs catching.
    const int stride = capsuleY ? 1 : vy < 0 ? 4 : Catch - y >= 4 * Ticks * vy ? 2 : 1;
    const int before = vy;
    for (int t = 0; t < Ticks * stride && phase == Flight; ++t) {
      if (t % (4 * stride) == 0) {
        trailX[dots] = x / Q;
        trailY[dots++] = y / Q;
      }
      tick(travel);
      if (stride > 1 && (before != vy || flash >= 0)) break;
    }
  }

  // Only predict when there is no possible tile between ball and deck.
  // The little chevron is the actual landing column, including rail bounces.
  int landing() const {
    if (phase != Flight || vy <= 0) return -1;
    int u = x, v = y, dx = vx;
    while (v < Catch) {
      u += dx;
      if (u < West || u > East) {
        u = 2 * (u < West ? West : East) - u;
        dx = -dx;
      }
      if (contact(u, v) >= 0 || contact(u, v + vy) >= 0) return -1;
      v += vy;
    }
    return u / Q;
  }

  bool returning() const {
    return phase == Flight && vy > 0 && Catch - y <= Ticks * vy;
  }

  // Trace a real return, including paddle movement, spin and rail rebounds.
  // A copy keeps the preview independent of scoring, drops and the save.
  bool preview(Action action, Ink* ink = nullptr) const {
    if (phase != Serve && !returning()) return false;
    Wall shot = *this;
    const int travel = shot.prepare(action);
    while (shot.phase == Flight && shot.vy > 0) shot.tick(travel);
    if (shot.phase != Flight) return false;
    for (int t = 1; shot.y + shot.vy < Catch; ++t) {
      shot.tick(0);
      if (shot.phase != Flight || shot.flash >= 0) return true;
      if (ink && t % 5 == 0) ink->disc(shot.x / Q, shot.y / Q, 1);
      if (shot.vy > 0 && (phase == Serve || remaining > 1)) break;
    }
    return false;
  }

  // Offer a bank shot for the last brick if a single press can line it
  // up now. Direction labels match the buttons, even for a mirrored wall.
  struct Hint { Action action; const char* message; };
  Hint guide() const {
    if (remaining == 1 && returning()) {
      static constexpr Hint keys[] = {
        {Action::Fire, "Coast to hit the last brick."},
        {Action::Up, "Fine left to hit the last brick."},
        {Action::Down, "Fine right to hit the last brick."},
        {Action::Left, "Move left to hit the last brick."},
        {Action::Right, "Move right to hit the last brick."}
      };
      for (auto key : keys) if (preview(key.action)) return key;
    }
    return {Action::Fire, nullptr};
  }

  void hud(Hud& h) const {
    h.score = score;
    h.stage = level;
    h.lives = lives;
    h.count = remaining;
    h.extra = "Bricks";
    h.over = phase == Sunk || phase == Clear;
    h.primary = phase == Serve ? "Serve" : "Coast";
    if (phase == Sunk) h.message = "Lost at sea. Press Replay.";
    else if (phase == Clear) h.message = "Six walls clear! Press Replay.";
    else if (event == Miss) h.message = "Miss! Aim and serve again.";
    else if (event == Next) h.message = "New wall. Aim, then serve.";
    else if (phase == Serve) h.message = "Aim, then press Serve.";
    else if (remaining == 1 && returning()) {
      const auto hint = guide();
      h.message = hint.message ? hint.message : "Use the paddle edge to bank.";
    } else if (event == Wide) h.message = "Wide paddle for four returns!";
    else if (capsuleY) h.message = "Catch the stripes to grow.";
    else if (event == Chip) h.message = "Armour cracked! Hit it again.";
    else if (returning() && magnitude(landing() - paddle) <= half()) h.message = "Dots show the return on Coast.";
    else if (landing() >= 0) h.message = "Catch under the arrow.";
    else if (event == Last) h.message = "Last brick. Use an edge shot.";
    else if (event == Break) h.message = "Glass broken. Keep it going!";
    else if (event == Return) h.message = "Edge hits cut a sharper angle.";
    else if (level > 1) h.message = "Solid bricks take two hits.";
    else h.message = "Coast or move to intercept.";
  }

  // Ink drawing is entirely derived from state, including spray and reflections.
  void draw(Ink& c) const;
};

inline void Wall::draw(Ink& c) const {
  // Tall harbour gates with ranging marks along the side walls.
  for (int side = 0; side < 2; ++side) {
    int edge = side ? 428 : 0;
    c.box(edge, 0, 4, Deck + 18);
    for (int i = 0; i < 12; ++i) {
      int w = i % 3 ? 6 : 10;
      c.box(side ? 432 - w : 0, 12 + 41 * i, w, 2);
    }
    c.box(side ? 414 : 0, 0, 18, 5);
    c.box(side ? 414 : 0, Deck + 14, 18, 5);
  }
  c.box(4, 0, 424, 2);
  for (int k = -2; k <= 2; ++k) {
    int u = 216 + k * 19;
    c.line(u - 6, 1, u, 8, 2);
    c.line(u, 8, u + 6, 1, 2);
  }
  // Cresting water below the paddle. This changes only when a shot scores.
  for (int i = -1; i < 9; ++i) {
    int a = 54 * i + (score % 7) * 3;
    c.line(a, 500, a + 14, 500, 3);
    c.line(a + 14, 500, a + 28, 487, 3);
    c.line(a + 28, 487, a + 39, 487, 3);
    c.line(a + 39, 487, a + 34, 492, 3);
    c.line(a + 34, 492, a + 42, 500, 3);
    c.line(a + 42, 500, a + 54, 500, 3);
    c.box(a + 22, 505, 16, 2);
    c.box(a + 7, 508, 7, 2);
    c.box(a + 17, 490, 2, 2);
  }
  for (int i = 0; i < Tiles; ++i) {
    int a = left(i), b = top(i);
    if (!brick[i]) {
      if (flash == i) {
        for (int k = 0; k < 2; ++k) {
          int u = k ? a + 46 : a + 7, d = k ? 1 : -1;
          c.line(u, b + 4, u - 6*d, b + 9, 3);
          c.line(u, b + 22, u - 6*d, b + 17, 3);
          c.box(u + 3*d, b + 12, 3, 3);
        }
      }
      continue;
    }
    // Faceted glass, riveted armour or a striped supply crate.
    c.box(a + 4, b, 46, 27);
    c.box(a, b + 4, 54, 19);
    c.box(a + 2, b + 2, 50, 23);
    if (brick[i] == 1) {
      c.box(a + 4, b + 3, 46, 18, false);
      c.line(a + 8, b + 11, a + 14, b + 5, 2);
      c.line(a + 9, b + 17, a + 20, b + 6, 2);
      c.box(a + 8, b + 22, 38, 1, false);
    } else if (brick[i] == 2) {
      c.box(a + 6, b + 5, 42, 2, false);
      c.box(a + 6, b + 19, 42, 2, false);
      for (int j = 0; j < 2; ++j) c.disc(a + 10 + 33*j, b + 13, 2, false);
      c.box(a + 22, b + 10, 3, 7, false);
      c.box(a + 29, b + 10, 3, 7, false);
    } else {
      for (int j = 0; j < 4; ++j)
        c.line(a + 6 + 10*j, b + 19, a + 16 + 10*j, b + 6, 4, false);
    }
  }

  if (phase == Clear) {
    // A lighthouse appears behind the final glass wall.
    for (int row = 0; row < 116; ++row) {
      int w = 17 + row / 7;
      c.box(216 - w, 193 + row, 2 * w, 1);
      if ((row / 23) % 2) c.box(221 - w, 193 + row, 2 * w - 10, 1, false);
    }
    c.box(181, 186, 70, 7);
    c.rect(194, 154, 44, 33, 5);
    c.disc(216, 171, 7);
    for (int k = 0; k < 24; ++k) c.box(215 - k, 131 + k, 2 + k * 2, 1);
    c.line(216, 123, 216, 137, 3);
    c.line(216, 123, 232, 123, 3);
    for (int d = -1; d <= 1; d += 2) {
      c.line(216 + 34*d, 171, 216 + 107*d, 171, 5);
      c.line(216 + 34*d, 163, 216 + 89*d, 140, 3);
      c.line(216 + 34*d, 179, 216 + 89*d, 202, 3);
      c.line(216 + 15*d, 309, 216 + 64*d, 309, 6);
      c.line(216 + 64*d, 309, 216 + 87*d, 324, 6);
    }
    c.box(113, 327, 206, 4);
    c.box(139, 338, 108, 2);
    c.box(264, 338, 23, 2);
    return;
  }

  if (phase == Serve || returning()) preview(guide().action, &c);
  for (int i = 0; i < dots; ++i) {
    int r = 1 + i / 2;
    c.ring(trailX[i], trailY[i], r, i < 4 ? 1 : 2);
  }
  int arrow = landing();
  if (arrow >= 0) {
    for (int j = 0; j < 2; ++j) {
      int v = 431 + 10 * j;
      c.line(arrow - 8, v, arrow, v + 7, 3);
      c.line(arrow, v + 7, arrow + 8, v, 3);
    }
  }
  int span = half();
  c.box(paddle - span, Deck, 2 * span, 10);
  c.box(paddle - span + 5, Deck + 10, 2 * span - 10, 4);
  c.box(paddle - span + 12, Deck + 14, 2 * span - 24, 3);
  c.box(paddle - span + 16, Deck + 3, 2 * span - 32, 2, false);
  for (int k = 0; k < wide; ++k) c.box(paddle - 14 + 8*k, Deck + 8, 4, 5, false);
  for (int d = -1; d <= 1; d += 2)
    c.line(paddle + (span - 11)*d, Deck + 2, paddle + (span - 6)*d, Deck + 7, 2, false);

  if (capsuleY) {
    int u = capsuleX, v = capsuleY;
    c.box(u - 16, v - 10, 33, 21, false);
    c.box(u - 14, v - 8, 29, 17);
    for (int j = -1; j <= 1; ++j) {
      int a = u + j * 7;
      c.line(a - 3, v + 4, a + 3, v - 4, 3, false);
    }
    c.box(u - 10, v - 19, 2, 7);
    c.box(u, v - 24, 2, 11);
    c.box(u + 9, v - 19, 2, 7);
  }
  int a = x / Q, b = phase == Sunk ? 487 : y / Q;
  c.disc(a, b, Radius + 2, false);
  c.disc(a, b, Radius);
  c.disc(a - 2, b - 2, 2, false);
}
}  // namespace arcade
