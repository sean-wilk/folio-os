#pragma once
#include "ArcadeBase.h"

namespace arcade {
// Starboard. Each key commits a short, fixed amount of simulated motion.
// The state, including the path of the last shot, fits in one card record.
struct Table {
  static constexpr int Unit = 32, Radius = 8, Limit = 8 * Unit;
  struct Point { int x, y; };
  struct Rail { Point a, b; };
  inline static constexpr Point arch[] = {
      {10, 292}, {10, 108}, {19, 74}, {40, 43}, {72, 21}, {114, 10},
      {312, 10}, {352, 16}, {385, 34}, {410, 65}, {422, 108}, {422, 292}, {422, 504}};
  inline static constexpr Point chute[] = {{10, 292}, {18, 338}, {32, 373}, {64, 409}, {95, 433}};
  inline static constexpr Point lamps[] = {{195, 68}, {99, 169}, {291, 169}, {195, 255}};
  // Coordinates of the tip relative to the pivot, sampled along a 55° arc.
  inline static constexpr Point sweep[] = {
      {68, 33}, {71, 27}, {73, 20}, {74, 13}, {75, 6}, {75, -1},
      {75, -8}, {74, -15}, {72, -22}, {70, -29}, {67, -35}};
  static constexpr int Raised = 10;
  inline static constexpr Rail lane = {{380, 126}, {380, 504}};
  // A raked gate sheds slow balls back into play instead of trapping one
  // on a flat ledge after a rebound.
  inline static constexpr Rail gate = {{380, 126}, {422, 107}};
  inline static constexpr Rail guides[] = {{{54, 111}, {78, 79}}, {{48, 294}, {111, 365}}};

  enum Event { Quiet, Launch, Hit, Strike, Cycle, Nudge, Empty, Drain };
  int x, y, vx, vy;  // 1/32 pixel, velocities per physics tick
  int score, balls, stage, power, nudges, lit;
  int left, right, marks;
  Point trail[8];
  int event;
  unsigned sky;
  int ready, inLane;

  void loadBall() {
    ready = inLane = true;
    x = 401 * Unit;
    y = (425 + 14 * power) * Unit;
    vx = vy = left = right = marks = 0;
    nudges = 2;
  }

  void start(unsigned seed) {
    sky = seed;
    score = lit = 0;
    stage = 1;
    balls = 3;
    power = 2;
    event = Quiet;
    for (auto& p : trail) p = {};
    loadBall();
  }

  static bool inside(int n, int size) { return n >= 0 && n < size; }
  bool valid() const {
    if (!inside(x, 432 * Unit) || !inside(y, 512 * Unit) ||
        vx < -Limit || vx > Limit || vy < -Limit || vy > Limit ||
        !inside(score, 1000000) || !inside(balls, 4) || stage < 1 || stage > 99 ||
        power < 1 || power > 3 || !inside(nudges, 3) || !inside(lit, 15) ||
        !inside(left, Raised + 1) || !inside(right, Raised + 1) ||
        !inside(marks, 9) || !inside(event, Drain + 1) || !inside(ready, 2) || !inside(inLane, 2)) return false;
    for (int i = 0; i < marks; ++i)
      if (!inside(trail[i].x, 432) || !inside(trail[i].y, 512)) return false;
    if (ready)
      return inLane && x == 401 * Unit && y == (425 + 14 * power) * Unit &&
             !marks && !left && !right && !vx && !vy;
    return balls && (!inLane || (x >= 380 * Unit && y >= 96 * Unit));
  }

  static Point side(Point p, int hand) { return {hand ? 390 - p.x : p.x, p.y}; }
  static Rail bat(int hand, int pos) {
    auto q = sweep[pos];
    return {side({95, 433}, hand), side({95 + q.x, 433 + q.y}, hand)};
  }
  static int squared(int n) { return n * n; }
  // All inputs are squared distances below 2048².
  static int root(int n) {
    int r = 0;
    for (int bit = 1024; bit; bit >>= 1)
      if (squared(r + bit) <= n) r += bit;
    return r;
  }
  void speedLimit() {
    const int speed = squared(vx) + squared(vy);
    if (speed > squared(Limit)) {
      int d = root(speed) + 1;
      vx = vx * Limit / d;
      vy = vy * Limit / d;
    }
  }
  // Resolve a ball against a round-ended segment. Its contact velocity is
  // the moving tip's displacement scaled by the fraction along the bat.
  bool contact(Rail wall, int radius, Point motion = {}, int kick = 0, int bounce = 12) {
    int dx = wall.b.x - wall.a.x, dy = wall.b.y - wall.a.y;
    int rx = x - wall.a.x * Unit, ry = y - wall.a.y * Unit;
    int length2 = squared(dx) + squared(dy);
    int t = length2 ? (rx * dx + ry * dy) * 16 / length2 : 0;
    if (t < 0) t = 0;
    if (t > 512) t = 512;
    rx -= dx * t / 16;
    ry -= dy * t / 16;
    int d2 = squared(rx) + squared(ry), r = (Radius + radius) * Unit;
    if (d2 >= squared(r)) return false;
    if (!d2) { ry = -1; d2 = 1; }
    int distance = root(d2);
    int nx = rx * 512 / distance, ny = ry * 512 / distance;
    x += nx * (r - distance + 1) / 512;
    y += ny * (r - distance + 1) / 512;
    int impact = ((motion.x * t / 16 - vx) * nx + (motion.y * t / 16 - vy) * ny) / 512;
    if (impact <= 0) return false;
    // Rails keep 12/16 of the incoming normal speed. Powered bumpers
    // supply a minimum exit speed. Tangential motion survives the bounce.
    int rebound = impact * bounce / 16;
    if (rebound < kick) rebound = kick;
    vx += (impact + rebound) * nx / 512;
    vy += (impact + rebound) * ny / 512;
    speedLimit();
    return true;
  }
  void flip(int hand, int& pos, bool pressed) {
    auto before = bat(hand, pos);
    if (pressed && pos < Raised) ++pos;
    if (!pressed && pos) --pos;
    auto now = bat(hand, pos);
    if (!contact(now, 7, {now.b.x - before.b.x, now.b.y - before.b.y}, 0, pressed ? 12 : 5)) return;
    if (now.b.y < before.b.y && event != Cycle) event = Strike;
    // At crawling speeds the normal impulse can round away the entire
    // downhill component of gravity. Roll to the tip of a resting flipper.
    if (!pos && y < now.b.y * Unit && squared(vx) + squared(vy) < squared(12))
      vx = hand ? -12 : 12;
  }
  void target(int bit) {
    score += (lit & bit) ? 25 : 100;
    lit |= bit;
    if (event != Cycle) event = Hit;
    if (lit == 15) {
      score += 500;
      if (stage < 99) ++stage;
      if (nudges < 2) ++nudges;
      lit = 0;
      event = Cycle;
    }
    if (score > 999999) score = 999999;
  }
  void trace() {
    if (marks && squared(x / Unit - trail[marks - 1].x) + squared(y / Unit - trail[marks - 1].y) < 64) return;
    if (marks == 8) {
      for (int i = 1; i < 8; ++i) trail[i - 1] = trail[i];
      --marks;
    }
    trail[marks++] = {x / Unit, y / Unit};
  }
  void tick(Action action) {
    trace();
    ++vy;
    speedLimit();
    x += vx;
    y += vy;
    if (y < 96 * Unit) inLane = false;
    for (unsigned i = 1; i < sizeof(arch) / sizeof(arch[0]); ++i)
      contact({arch[i - 1], arch[i]}, 3);
    contact(lane, 3);
    if (!inLane) contact(gate, 3);
    for (int hand = 0; hand < 2; ++hand) {
      for (unsigned i = 1; i < sizeof(chute) / sizeof(chute[0]); ++i)
        contact({side(chute[i - 1], hand), side(chute[i], hand)}, 3);
      for (auto guide : guides) contact({side(guide.a, hand), side(guide.b, hand)}, 5);
    }
    flip(0, left, action == Action::Left || action == Action::Up);
    flip(1, right, action == Action::Right || action == Action::Up);
    for (int i = 0; i < 4; ++i)
      if (contact({lamps[i], lamps[i]}, 23, {}, (5 + (stage > 1)) * Unit)) target(1 << i);
    if (y > 498 * Unit || (!inLane && y > 433 * Unit && (x < 95 * Unit || x > 295 * Unit))) {
      --balls;
      event = Drain;
      loadBall();
    }
  }
  void step(Action action) {
    if (!balls) return;
    event = Quiet;
    if (ready) {
      if (action == Action::Left && power > 1) --power;
      if (action == Action::Right && power < 3) ++power;
      loadBall();
      if (action != Action::Fire) return;
      ready = false;
      vy = -(171 + 23 * power);
      event = Launch;
    } else if (action == Action::Fire && nudges && !inLane) {
      --nudges;
      vy -= 82;
      vx += x < 195 * Unit ? 77 : -77;
      event = Nudge;
    }
    // Slow the approach to the flippers so a fast falling ball offers a
    // decision before the drain. No movement occurs between presses.
    const bool approach = y >= 340 * Unit && vy >= 0;
    const bool drift = y < 340 * Unit && !inLane && (!nudges || squared(vx) + squared(vy) < squared(2 * Unit));
    const int ticks = approach ? 9 : drift ? 32 : 18;
    for (int i = 0; i < ticks && !ready; ++i) {
      tick(action);
      if (!approach && y >= 340 * Unit && vy > 0) break;
      if (drift && (event == Hit || event == Cycle)) break;
    }
  }

  // Light the bat only when pressing now would genuinely launch the ball.
  // Check on a copy so a redraw cannot move a flipper or spend a nudge.
  int opportunity() const {
    // Allow a fast ball to reach the raised tip before suggesting a stroke.
    // A premature flip can send it sideways into the guide.
    if (ready || inLane || y < (bat(0, Raised).b.y - Radius / 2) * Unit || vy < 0) return -1;
    const int hand = x < 195 * Unit ? 0 : 1;
    Table probe = *this;
    probe.step(hand ? Action::Right : Action::Left);
    return probe.event == Strike && probe.vy <= -3 * Unit ? hand : -1;
  }

  void hud(Hud& h) const {
    h.score = score;
    h.lives = balls;
    h.stage = stage;
    h.over = !balls;
    h.extra = ready ? "Power" : "Nudges";
    h.count = ready ? power : nudges;
    h.primary = ready ? "Launch" : (inLane || !nudges) ? "Coast" : "Nudge";
    if (!balls) h.message = "Game over. Press Replay.";
    else if (ready) h.message = event == Drain ? "Drained. Press Launch to retry." : "Set power, then press Launch.";
    else if (event == Cycle) h.message = "All four lit! 500 bonus.";
    else if (const int hand = opportunity(); hand >= 0)
      h.message = hand ? "Flip right for a strong shot." : "Flip left for a strong shot.";
    else if (event == Hit) h.message = "Bumper! Light all four for 500.";
    else if (event == Strike) h.message = "Flipper shot!";
    else if (event == Nudge) h.message = "Nudged toward the centre.";
    else if (event == Empty) h.message = "No nudges left on this ball.";
    else if (inLane) h.message = "Launching. Down to coast.";
    else if (y > 394 * Unit && y < 465 * Unit && (x < 175 * Unit || x > 215 * Unit) &&
             squared(vx) + squared(vy) < squared(Unit))
      h.message = (x < 195 * Unit ? left : right) ?
        "Held. Coast to roll to the tip." : "Coast toward the tip for power.";
    else h.message = "Down to coast. Up flips both.";
  }

  static void star(Ink& ink, int px, int py, int size, bool black = true) {
    for (int n = -size; n <= size; ++n) {
      int a = size - (n < 0 ? -n : n);
      int half = a * a / (size * 2);
      ink.box(px - half, py + n, 2 * half + 1, 1, black);
      ink.box(px + n, py - half, 1, 2 * half + 1, black);
    }
  }
  static void rubber(Ink& ink, Rail rail, int r) {
    const auto a = rail.a, b = rail.b;
    ink.line(a.x, a.y, b.x, b.y, 2 * r + 1);
    ink.disc(a.x, a.y, r);
    ink.disc(b.x, b.y, r);
    ink.line(a.x, a.y, b.x, b.y, 2 * r - 5, false);
    ink.disc(a.x, a.y, r - 3, false);
    ink.disc(b.x, b.y, r - 3, false);
  }
  void draw(Ink& ink) const {
    // Sparse star chart. A seed changes the pattern without altering a shot.
    unsigned s = sky;
    for (int i = 0; i < 50; ++i) {
      s = s * 1664525u + 1013904223u;
      int px = 36 + int((s >> 16) % 319);
      int py = 74 + int((s >> 4) % 259);
      if (i % 8) ink.box(px, py, 2, 2);
      else star(ink, px, py, 4);
    }
    ink.ring(195, 163, 97, 1);
    ink.ring(195, 163, 91, 1);
    // A ringed crescent, with the near edge of its orbit in front.
    ink.disc(195, 164, 43, false);
    ink.disc(195, 164, 40);
    ink.disc(206, 156, 31, false);
    ink.line(133, 187, 251, 138, 6, false);
    ink.line(133, 187, 251, 138, 2);
    ink.disc(141, 183, 4);
    star(ink, 199, 144, 9);
    star(ink, 223, 165, 6);
    star(ink, 174, 183, 5, false);
    for (int i = 0; i < 4; ++i) {
      const auto p = lamps[i];
      const bool on = lit & (1 << i);
      ink.disc(p.x, p.y, 27, false);
      ink.ring(p.x, p.y, 23, 4);
      ink.disc(p.x, p.y, 16, on);
      star(ink, p.x, p.y, on ? 12 : 10, !on);
      ink.disc(159 + 24 * i, 348, 7, false);
      ink.ring(159 + 24 * i, 348, 6, on ? 7 : 2);
    }
    // The launch track closes once the ball has cleared the gate.
    ink.line(380, 504, 422, 504, 7);
    ink.line(lane.a.x, lane.a.y, lane.b.x, lane.b.y, 7);
    if (!inLane) ink.line(gate.a.x, gate.a.y, gate.b.x, gate.b.y, 6);
    for (int n = 0; n < 3; ++n) {
      int py = 288 - n * 31;
      ink.line(390, py, 401, py - 10, 3);
      ink.line(412, py, 401, py - 10, 3);
      ink.box(390, 369 + n * 18, 22, 12, false);
      ink.rect(390, 369 + n * 18, 22, 12, n < power ? 6 : 2);
    }
    int top = ready ? y / Unit + Radius : 433;
    ink.box(386, top, 30, 6);
    for (int i = 0; i < 6; ++i) {
      int py = top + 6 + (496 - top - 6) * i / 6;
      int end = top + 6 + (496 - top - 6) * (i + 1) / 6;
      ink.line(i % 2 ? 413 : 389, py, i % 2 ? 389 : 413, end, 2);
    }
    ink.box(386, 496, 30, 5);
    for (unsigned i = 1; i < sizeof(arch) / sizeof(arch[0]); ++i) {
      auto a = arch[i - 1], b = arch[i];
      ink.line(a.x, a.y, b.x, b.y, 7);
    }
    const int active = opportunity();
    for (int hand = 0; hand < 2; ++hand) {
      for (unsigned i = 1; i < sizeof(chute) / sizeof(chute[0]); ++i) {
        auto a = side(chute[i - 1], hand), b = side(chute[i], hand);
        ink.line(a.x, a.y, b.x, b.y, 7);
      }
      for (auto g : guides) rubber(ink, {side(g.a, hand), side(g.b, hand)}, 5);
      // Swept wings outside the live rails bracket the drain.
      for (int n = 0; n < 6; ++n) {
        auto a = side({10 + n * 10, 373 + n * 20}, hand);
        auto b = side({139 - n * 13, 498}, hand);
        ink.line(a.x, a.y, b.x, b.y, n ? 2 : 5);
      }
      const auto paddle = bat(hand, hand ? right : left);
      rubber(ink, paddle, 7);
      if (active == hand) ink.line(paddle.a.x, paddle.a.y, paddle.b.x, paddle.b.y, 9);
      ink.disc(paddle.a.x, paddle.a.y, 9);
      ink.disc(paddle.a.x, paddle.a.y, 4, false);
      ink.disc(paddle.b.x, paddle.b.y, 3, active != hand);
    }
    ink.line(182, 483, 195, 495, 3);
    ink.line(195, 495, 208, 483, 3);
    for (int i = 0; i < marks; ++i) {
      int size = 1 + i / 2;
      auto p = trail[i];
      ink.disc(p.x, p.y, size + 1, false);
      ink.ring(p.x, p.y, size, 2);
    }
    if (balls) {
      int px = x / Unit, py = y / Unit;
      ink.disc(px, py, Radius + 2, false);
      ink.disc(px, py, Radius);
      ink.disc(px - 3, py - 3, 2, false);
      ink.pixel(px + 3, py + 4, false);
    }
  }
};
}  // namespace arcade
