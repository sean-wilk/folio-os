#include "ArcadeWall.h"
#include <cassert>
#include <climits>
#include <cstdio>
#include <cstring>
#include <type_traits>
using namespace arcade;
using A = Action;
constexpr int Q = Wall::Q;
static_assert(std::is_trivially_copyable<Wall>::value && sizeof(Wall) <= 1000);

static unsigned char field[512][432];
static unsigned image(const Wall& w) {
  std::memset(field, 0, sizeof(field));
  Ink ink{nullptr, [](void*, int x, int y, bool black) { field[y][x] = black; }};
  w.draw(ink);
  unsigned bits = 0, hash = 0;
  for (auto& row : field)
    for (auto pixel : row) { hash = hash * 31u + pixel; bits += pixel; }
  assert(bits > 2000 && bits < 80000);
  return hash;
}

static void launch() {
  Wall w{};
  w.start(0);
  int initial = w.remaining;
  Hud h;
  w.hud(h);
  assert(w.valid() && w.phase == Wall::Serve && !std::strcmp(h.primary, "Serve"));
  auto before = image(w);
  assert(image(w) == before);
  w.step(A::Left);
  assert(w.paddle == 156 && w.x == 156 * Q && w.vx == -9);
  w.step(A::Down);
  assert(w.paddle == 186 && w.vx == 4 && w.y == Wall::Catch && w.phase == Wall::Serve);
  // The compressed climb must end at the same first impact as single ticks.
  auto expected = w;
  expected.phase = Wall::Flight;
  int ticks = 0;
  while (expected.flash < 0 && ticks < 4 * Wall::Ticks) {
    expected.tick(0);
    ++ticks;
  }
  w.step(A::Fire);
  w.hud(h);
  assert(ticks > Wall::Ticks && w.flash >= 0 && w.flash == expected.flash);
  assert(w.y == expected.y && w.x == expected.x && w.vy == expected.vy && w.vx == expected.vx);
  assert(w.phase == Wall::Flight && w.dots && !std::strcmp(h.primary, "Coast"));
  assert(initial == w.remaining + 1 && w.valid() && image(w) != before);
  w.angle(4);
  int vx = w.vx, vy = w.vy;
  w.x = Wall::East - 2;
  w.tick(0);
  assert(w.vx == -vx && w.x == Wall::East - 2);
  w.y = Wall::North + 1;
  w.tick(0);
  assert(w.vy == -vy && w.valid());
}

static Wall incoming(int offset, A move) {
  Wall w{};
  w.start(0);
  w.phase = Wall::Flight;
  int target = w.paddle + (move == A::Right ? 60 : move == A::Left ? -60 : 0);
  w.x = (target + offset) * Q - w.vx;
  w.vy = -w.vy;
  w.y = Wall::Catch - 1;
  assert(w.landing() == target + offset && w.valid());
  w.step(move);
  assert(w.valid());
  return w;
}

static void physics() {
  Wall square = incoming(0, A::Fire);
  assert(square.vx == 5 && square.vy == -13);
  assert(incoming(0, A::Right).vx > square.vx);
  assert(incoming(0, A::Left).vx < square.vx);
  assert(incoming(-54, A::Fire).vx < 0 && incoming(54, A::Fire).vx == 12);
  assert(incoming(63, A::Fire).lives == 2);

  Wall w{};
  w.start(0);
  w.level = 2;
  w.rack();
  int armour = 2 * Wall::Columns + 3;
  int count = w.remaining;
  for (int i = 0; i < 2; ++i) {
    // Two separate flights, one chip and then a break, with all other tiles intact.
    w.phase = Wall::Flight;
    w.x = (Wall::left(armour) + 27) * Q;
    w.y = (Wall::top(armour) + 27 + Wall::Radius) * Q + 1;
    w.angle(-5);
    w.tick(0);
    assert(w.vy > 0 && w.brick[armour] == 1 - i && w.remaining == count - i);
    assert(w.score == (i ? 15 : 5) && w.valid());
    for (int j = 0; j < Wall::Tiles; ++j) if (j != armour) assert(w.brick[j] == w.original(j));
  }
  // Strike a supply brick on the side, then let it fall to the paddle.
  int drop = 3 * Wall::Columns + 1;
  w.x = (Wall::left(drop) - Wall::Radius) * Q - 1;
  w.y = (Wall::top(drop) + 14) * Q;
  w.angle(4);
  w.tick(0);
  assert(w.vx == -4 && w.vy < 0 && w.capsuleY && w.valid());
  w.paddle = w.capsuleX;
  int score = w.score;
  for (int n = 0; n < 9 && w.capsuleY; ++n) w.fall();
  assert(w.score == score + 25 && w.wide == 4 && w.half() == 84 && !w.capsuleY);
  for (int n = 0; n < 4; ++n) w.bounce(0);
  assert(!w.wide && w.half() == 56 && w.valid());
}

// This controller only uses the visible ball, landing arrow and final bank
// hint. A stationary paddle test below deliberately loses each ball.
static void cruise(unsigned seed) {
  Wall w{};
  w.start(seed);
  int walls = 0, chips = 0, caught = 0, hints = 0, presses = 0;
  while (presses < 750) {
    Hud h;
    w.hud(h);
    assert(w.valid() && std::strlen(h.message) <= 34 && std::strlen(h.extra) <= 9);
    assert(h.stage == w.level && h.score == w.score && h.lives == w.lives && h.count == w.remaining);
    if (h.over) break;
    if (w.phase == Wall::Serve) walls |= 1 << (w.level - 1);
    int target = w.landing();
    if (target < 0) target = w.x / Q;
    int d = target - w.paddle;
    auto button = d > 45 ? A::Right : d > 15 ? A::Down : d < -45 ? A::Left : d < -15 ? A::Up : A::Fire;
    auto hint = w.guide();
    if (hint.message) {
      assert(w.remaining == 1 && w.returning() && !std::strcmp(h.message, hint.message));
      button = hint.action;
      ++hints;
      auto prediction = w;
      prediction.step(button);
      assert(prediction.phase == Wall::Flight && prediction.vy < 0);
      for (int i = 0; i < 16 && prediction.score == w.score; ++i) prediction.step(A::Fire);
      assert(prediction.score > w.score && prediction.lives >= w.lives);
    }
    Wall prior = w;
    w.step(button);
    ++presses;
    assert(w.lives >= prior.lives);
    if (w.event == Wall::Chip) ++chips;
    if (w.wide > prior.wide) ++caught;
    if (presses % 71 == 0) {
      // A checkpoint is just world state. Replaying from it gives identical ink.
      Wall resumed{};
      std::memcpy(&resumed, &prior, sizeof(prior));
      resumed.step(button);
      assert(resumed.valid() && image(w) == image(resumed) && w.score == resumed.score);
    }
  }
  assert(walls == 63 && chips && caught && hints && w.phase == Wall::Clear && !w.remaining);
  assert(w.score > 2100 && w.lives > 0);
  auto last = image(w);
  w.step(A::Left);
  assert(image(w) == last);
  std::printf("Breakwater: six walls, %d moves, %d points, %d catches\n", presses, w.score, caught);
}

static void checks() {
  Wall w{};
  for (unsigned seed = 0; seed < 2; ++seed) {
    w.start(seed);
    for (int i = 0; i < 128 && w.phase != Wall::Sunk; ++i) {
      auto before = w;
      w.step(A::Fire);
      if (w.lives < before.lives) assert(!std::memcmp(w.brick, before.brick, sizeof(w.brick)));
    }
    assert(w.phase == Wall::Sunk && !w.lives && w.valid());
    assert(image(w));
  }
  w.start(1);
  auto bad = w;
  bad.brick[0] = 255;
  assert(!bad.valid());
  bad = w; bad.vy = INT_MIN; assert(!bad.valid());
  bad = w; bad.dots = Wall::Trail + 1; assert(!bad.valid());
  bad = w; bad.level = 100; assert(!bad.valid());
  bad = w; bad.capsuleY = INT_MAX; assert(!bad.valid());
  unsigned random = 2027;
  for (int i = 0; i < 50000; ++i) {
    random = random * 1664525u + 1013904223u;
    if (w.phase == Wall::Sunk || w.phase == Wall::Clear) w.start(random);
    w.step(static_cast<A>((random >> 16) % 5));
    assert(w.valid());
  }
}
int main() {
  launch();
  physics();
  cruise(0);
  cruise(1);
  checks();
}
