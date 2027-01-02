// clang++ -std=c++20 -O1 -fsanitize=address,undefined -Icore/src core/test/arcade-table.cpp -o /tmp/starboard
#include "ArcadeTable.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <type_traits>

using arcade::Action;
using arcade::Hud;
using arcade::Ink;
using arcade::Table;
static_assert(std::is_trivially_copyable_v<Table> && sizeof(Table) <= 1000);

static Table fresh() {
  Table table{};
  table.start(1);
  assert(table.valid() && table.ready && table.balls == 3);
  return table;
}

static void step(Table& table, Action a) {
  table.step(a);
  assert(table.valid());
  assert(table.vx * table.vx + table.vy * table.vy <= Table::Limit * Table::Limit);
  Hud hud;
  table.hud(hud);
  assert(hud.score == table.score && hud.lives == table.balls && hud.stage == table.stage);
  assert(hud.over == (table.balls == 0) && hud.primary && std::strlen(hud.message) <= 34);
  assert(std::strlen(hud.extra) <= 9 && hud.count == (table.ready ? table.power : table.nudges));
}

static void coast(Table& t, int turns) {
  for (int i = 0; i < turns; ++i) step(t, Action::Down);
}

static void launchAndDrain() {
  int previous = 0;
  for (int power = 1; power <= 3; ++power) {
    auto t = fresh();
    for (int i = 0; i < 4; ++i) step(t, Action::Left);
    for (int i = 1; i < power; ++i) step(t, Action::Right);
    if (power == 3) step(t, Action::Right);
    assert(t.ready && t.power == power && !t.vy);
    for (int balls = 3; balls; --balls) {
      step(t, Action::Fire);
      if (balls == 3) {
        assert(-t.vy > previous);
        previous = -t.vy;
      }
      assert(t.inLane && !t.vx && t.vy < 0 && t.marks == 8);
      int rising = t.vy;
      coast(t, 1);
      assert(t.vy > rising && t.vy < 0);  // climbing against gravity
      coast(t, 3);
      assert(!t.inLane && t.vx < 0 && t.x < 380 * Table::Unit);
      for (int i = 0; i < 250 && !t.ready; ++i) step(t, Action::Down);
      assert(t.balls == balls - 1 && t.ready && t.event == Table::Drain && !t.marks);
    }
    assert(t.score > 0);
    const auto after = t;
    step(t, Action::Fire);  // the parent handles replay
    assert(!std::memcmp(&after, &t, sizeof(t)));
  }
}

static void flippers() {
  auto incoming = fresh();
  step(incoming, Action::Fire);
  coast(incoming, 13);
  assert(incoming.vy > 0 && incoming.y / Table::Unit == 402 && incoming.lit == 9);
  // Shoot off a moving bat. Flipping the opposite side must have exactly
  // the same effect on the ball as coasting, and less energy than a hit.
  for (int side = 0; side < 2; ++side) {
    if (side) {
      incoming.x = 390 * Table::Unit - incoming.x;
      incoming.vx = -incoming.vx;
    }
    assert(incoming.opportunity() == side);
    auto correct = incoming, other = incoming, down = incoming, both = incoming;
    step(correct, side ? Action::Right : Action::Left);
    step(other, side ? Action::Left : Action::Right);
    step(both, Action::Up);
    step(down, Action::Down);
    assert(other.x == down.x && other.y == down.y && other.vy == down.vy);
    assert(correct.event == Table::Strike && correct.vy < down.vy - 100);
    assert(correct.y < incoming.y && correct.vy == both.vy && correct.vx == both.vx);
    assert(both.left > 0 && both.right > 0);
    assert(side ? (!correct.left && correct.right) : (correct.left && !correct.right));
    coast(correct, 1);
    assert(!correct.left && !correct.right);
  }
}

static void lightAllFour() {
  auto t = fresh();
  step(t, Action::Fire);
  int shots = 0;
  for (int i = 0; i < 80 && t.stage == 1; ++i) {
    const bool flip = t.y > 398 * Table::Unit && t.vy > 0;
    auto side = t.x < 195 * Table::Unit ? Action::Left : Action::Right;
    step(t, flip ? side : Action::Down);
    shots += t.event == Table::Strike;
  }
  assert(t.stage == 2 && !t.lit && t.score >= 900 && shots >= 3 && t.balls == 3);
}

static void nudgeAndRecover() {
  auto t = fresh();
  step(t, Action::Fire);
  step(t, Action::Fire);
  assert(t.nudges == 2);  // cannot bypass the gate
  coast(t, 3);
  step(t, Action::Fire);
  step(t, Action::Fire);
  assert(!t.nudges);
  auto unchanged = t;
  step(t, Action::Fire);
  coast(unchanged, 1);
  assert(!std::memcmp(&t, &unchanged, sizeof(t)) && !t.nudges);
  // A motionless ball on the angled gate must fall back into play,
  // even with no nudges left.
  t.x = 408 * Table::Unit;
  t.y = 98 * Table::Unit;
  t.vx = t.vy = 0;
  coast(t, 8);
  assert(t.x < 380 * Table::Unit);
  // Once behind the hinge the ball drains, never escaping through a side.
  t.x = 104 * Table::Unit;
  t.y = 472 * Table::Unit;
  t.vx = -240;
  t.vy = 5;
  int oldLives = t.balls;
  coast(t, 1);
  assert(t.ready && t.balls == oldLives - 1 && t.nudges == 2);
}

static void holdsAndRolls() {
  // A slow ball used to stay on a lowered flipper indefinitely. Both
  // positions were reproduced from real balls with no nudges remaining.
  const Table::Point stuck[] = {{4410, 13987}, {3000, 13377}};
  for (auto p : stuck) {
    auto t = fresh();
    t.ready = t.inLane = t.nudges = 0;
    t.x = p.x;
    t.y = p.y;
    t.vx = p.x == 4410 ? -1 : 0;
    t.vy = t.vx ? 1 : 2;
    coast(t, 60);
    assert(t.ready && t.balls == 2);
  }
  // A raised bat can still hold intentionally. Release to roll, then hit.
  auto t = fresh();
  step(t, Action::Fire);
  for (int i = 0; i < 100; ++i) step(t, Action::Up);
  Hud h;
  t.hud(h);
  assert(std::strstr(h.message, "Held") && t.opportunity() < 0);
  for (int i = 0; i < 12 && t.opportunity() < 0; ++i) coast(t, 1);
  assert(t.opportunity() >= 0);
  step(t, t.opportunity() ? Action::Right : Action::Left);
  assert(t.vy <= -3 * Table::Unit && t.event == Table::Strike);
}

static void guidedPlay() {
  for (int power = 1; power <= 3; ++power) {
    auto t = fresh();
    if (power != 2) step(t, power == 1 ? Action::Left : Action::Right);
    step(t, Action::Fire);
    int strikes = 0;
    for (int i = 0; i < 120 && t.stage == 1; ++i) {
      const int hand = t.opportunity();
      if (hand < 0) coast(t, 1);
      else {
        Hud h;
        t.hud(h);
        assert(std::strstr(h.message, hand ? "right" : "left"));
        step(t, hand ? Action::Right : Action::Left);
        assert(t.event == Table::Strike && t.vy <= -3 * Table::Unit);
        ++strikes;
      }
    }
    assert(strikes && t.stage == 2 && t.balls == 3);
  }
}

static void rasterAndResume() {
  static bool paper[Ink::Height][Ink::Width];
  Ink ink{nullptr, [](void*, int x, int y, bool black) { paper[y][x] = black; }};
  auto t = fresh();
  step(t, Action::Fire);
  coast(t, 13);
  Table resumed;
  std::memcpy(&resumed, &t, sizeof(t));
  for (int i = 0; i < 2; ++i) {
    std::memset(paper, 0, sizeof(paper));
    t.draw(ink);
    assert(paper[t.y / Table::Unit][t.x / Table::Unit]);
    int inked = 0;
    for (auto& line : paper)
      for (auto dot : line) inked += int(dot);
    assert(inked > 13000 && inked < 60000);
    assert(!std::memcmp(&resumed, &t, sizeof(t)));
  }
  constexpr Action keys[]{Action::Left, Action::Down, Action::Up, Action::Right};
  for (auto k : keys) {
    step(t, k);
    step(resumed, k);
    assert(!std::memcmp(&resumed, &t, sizeof(t)));
  }
  resumed.marks = 9;
  assert(!resumed.valid());
  resumed = t;
  resumed.left = Table::Raised + 1;
  assert(!resumed.valid());
  resumed = t;
  resumed.vy = -Table::Limit - 1;
  assert(!resumed.valid());
}

int main() {
  launchAndDrain();
  flippers();
  lightAllFour();
  nudgeAndRecover();
  holdsAndRolls();
  guidedPlay();
  rasterAndResume();
  auto t = fresh();
  int drains = 0, cycles = 0;
  unsigned seed = 8;
  for (int i = 0; i < 50000; ++i) {
    if (!t.balls) t.start(seed);
    seed = seed * 1664525u + 1013904223u;
    step(t, Action((seed >> 12) % 5));
    drains += t.event == Table::Drain;
    cycles += t.event == Table::Cycle;
  }
  assert(drains > 300 && cycles > 250);
  std::printf("Starboard passed. 50000 mixed presses, %d drains, %d stages, %zu bytes.\n", drains, cycles, sizeof(t));
}
