#include "ArcadeOrbit.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <type_traits>
using namespace arcade;
using A = Action;
constexpr int Q = Orbit::Q;
static_assert(std::is_trivially_copyable<Orbit>::value, "State lives in a save record");

static Orbit openSpace() {
  Orbit g;
  g.start(0);
  for (auto& r : g.rocks) r = {};
  for (auto& d : g.drops) d = {};
  // A distant rock prevents a board clear in movement and weapon tests.
  g.rock({373*Q,437*Q,1,0},1);
  return g;
}
static int count(const Orbit& g) {
  int n=0;
  for (const auto& s : g.shots) if (s.ttl) ++n;
  return n;
}
static void flight() {
  auto g = openSpace();
  g.step(A::Left);
  assert(g.angle==23);
  for (int i=0; i<7; ++i) g.step(A::Right);
  assert(g.angle==6 && g.ship.x==216*Q);
  g.step(A::Up);
  assert(g.ship.vx==6 && g.ship.vy==0 && g.ship.x==222*Q);
  for (int i=0; i<6; ++i) g.step(A::Left);
  g.step(A::Down);
  assert(g.angle==0 && g.ship.vx==6 && g.ship.vy==0 && g.ship.x==264*Q);
  g.step(A::Fire);
  assert(count(g)==1 && g.shots[0].b.vx==6 && g.shots[0].b.vy==-42);
  assert(g.ship.x==g.shots[0].b.x && g.ship.y-g.shots[0].b.y==57*Q);
  g.step(A::Up);
  assert(g.ship.vx==6 && g.ship.vy==-6);
  g.ship = {2*Q,510*Q,-8,9};
  g.step(A::Down);
  assert(g.ship.x==426*Q && g.ship.y==7*Q && g.ship.vx==-8 && g.ship.vy==9);
  for (int i=0; i<30; ++i) {
    g.step(A::Up);
    assert(g.valid() && Orbit::norm(g.ship.vx,g.ship.vy)<=400);
  }
}
static void impacts() {
  auto g = openSpace();
  g.ship = {406*Q,150*Q,12,0};
  g.angle = 6;
  g.rock({18*Q,150*Q,-3,0},1);
  // Neither endpoint overlaps the target. The actual hit is across a seam.
  g.step(A::Fire);
  assert(g.points==25 && g.lives==3 && !count(g) && !g.rocks[1].size);
  assert(g.notice==Orbit::Dust && g.valid());

  g = openSpace();
  g.rock({216*Q,156*Q,2,0},3);
  g.step(A::Fire);
  assert(g.points==0 && g.rocks[1].b.x==218*Q);
  g.step(A::Down);
  auto a=g.rocks[1], b=g.rocks[2];
  assert(g.points==75 && a.size==2 && b.size==2 && g.notice==Orbit::Split);
  assert(a.b.vx>2 && b.b.vx<2 && a.b.vx+b.b.vx==4);
  assert(a.b.vy<0 && b.b.vy<0 && a.b.x>b.b.x);
  assert(g.drops[0].type==Orbit::Pulse && g.drops[0].ttl>0);

  g = openSpace();
  g.rocks[0].b={216*Q,210*Q,0,0};
  g.step(A::Fire);
  assert(g.valid() && g.stage==2 && g.points==25 && g.lives==3);
  assert(g.notice==Orbit::Wave && !count(g));
  Hud hud;
  g.hud(hud);
  assert(hud.stage==2 && hud.count==4 && !hud.over);
}
static void power() {
  Orbit g;
  g.start(3);
  for (int i=0; i<4; ++i) g.step(A::Up);
  assert(g.ammo==4 && g.weapon==Orbit::Fan);
  g = openSpace();
  g.ship.x=1*Q;
  g.drop({430*Q,256*Q,0,0},Orbit::Fan);
  g.step(A::Down);
  assert(g.ammo==4);
  g.step(A::Left);
  g.step(A::Right);
  g.step(A::Down);
  assert(g.ammo==4);
  g.step(A::Fire);
  assert(count(g)==3 && g.ammo==3);
  assert(g.shots[0].b.vx<0 && g.shots[1].b.vx==0 && g.shots[2].b.vx>0);
  for (int i=0; i<3; ++i) g.step(A::Fire);
  assert(g.ammo==0 && !g.weapon && count(g)==12);
  g.step(A::Fire);
  assert(count(g)==13);
  g = openSpace();
  g.drop(g.ship,Orbit::Pulse);
  g.step(A::Down);
  assert(g.ammo==6 && g.weapon==Orbit::Pulse);
  for (int i=0; i<6; ++i) g.step(A::Fire);
  assert(g.shots[0].wide && g.shots[0].b.vy==-53 && !g.ammo && !g.weapon);
  for (int i=0; i<Orbit::Life; ++i) g.step(A::Down);
  assert(!count(g));
}
static void protection() {
  auto g = openSpace();
  g.ship = {2*Q,1*Q,0,0};
  g.rocks[0].b={429*Q,509*Q,0,0};
  g.step(A::Down);
  assert(g.lives==2 && g.shield==3 && g.ship.x!=2*Q);
  for (int left=2; left; --left) {
    g.rocks[0].b=g.ship;
    for (int n=0; n<3; ++n) {
      g.step(A::Down);
      assert(g.lives==left && g.valid());
    }
    g.step(A::Down);
    assert(g.lives==left-1 && g.valid());
  }
  Hud hud;
  g.hud(hud);
  assert(hud.over);
  const unsigned stopped=g.turns;
  g.step(A::Up);
  assert(g.turns==stopped);
}
// A complete run from the Classic's opening seed, with real controls and no
// changes to the board. One large and two medium rocks yield thirteen hits.
static void clearFirstWave() {
  Orbit game;
  game.start(1);
  const char path[]="UUURFLFFLFLFFRFFRFFURRRRFLL";
  for (const char* p=path; *p; ++p) {
    game.step(*p=='U' ? A::Up : *p=='F' ? A::Fire : *p=='L' ? A::Left : A::Right);
    assert(game.valid());
  }
  assert(game.stage==2 && game.points==475 && game.lives==3);
}
static void leadSight() {
  auto g=openSpace();
  g.ship={404*Q,35*Q,5,-4};
  g.angle=6;
  g.rocks[0].b={56*Q,31*Q,-4,1};
  assert(g.lastShard() && g.linedUp(*g.lastShard()));
  Hud hud;
  g.hud(hud);
  assert(std::strstr(hud.message,"Fire"));
  g.step(A::Fire);
  g.step(A::Down);
  assert(g.stage==2);
  g=openSpace();
  g.ship={0,0,-10,-10};
  g.rocks[0].b={400*Q,480*Q,4,4};
  assert(g.closePass());
  g.shield=1;
  assert(!g.closePass());

  // Verify the sight against actual impacts with drift, rotation, seams,
  // all three weapon types and a full lifetime of coast after each shot.
  unsigned seed=76;
  auto random=[&](int n) {
    seed=seed*1664525u+1013904223u;
    return int((seed>>16)%unsigned(n));
  };
  for (int weapon=0; weapon<=2; ++weapon) {
    int hits=0;
    for (int i=0; i<512; ++i) {
      g=openSpace();
      g.ship.vx=short(random(27)-13);
      g.ship.vy=short(random(27)-13);
      auto& b=g.rocks[0].b;
      b.x=short(random(g.W*Q));
      b.y=short(random(g.H*Q));
      b.vx=short(random(21)-10);
      b.vy=short(random(21)-10);
      g.angle=random(24);
      g.weapon=weapon;
      g.ammo=weapon ? 1 : 0;
      bool expected=g.linedUp(*g.lastShard());
      for (int t=0; t<g.Life && g.stage==1; ++t) {
        g.step(t ? A::Down : A::Fire);
        assert(g.valid());
      }
      assert(expected==(g.stage==2));
      hits+=expected;
    }
    assert(hits>0 && hits<512);
  }
}

static void firstMoves() {
  Orbit g{};
  g.start(1);
  assert(!g.lastShard());
  g.step(A::Fire);
  g.step(A::Down);
  g.step(A::Down);
  assert(g.points==75 && g.notice==Orbit::Split);
  g.start(1);
  for (int i=0; i<2000 && g.lives; ++i) {
    g.step(A::Fire);
    assert(g.valid() && g.stage==1);
  }
}
static unsigned char image[Ink::Height][Ink::Width];
static void drawTest() {
  auto g = openSpace();
  g.rocks[0].b = {1*Q,511*Q,2,-1};
  g.rocks[0].size=3;
  Ink painter{nullptr, [](void*,int x,int y,bool ink){ image[y][x]=ink; }};
  g.draw(painter);
  for (int corner=0; corner<4; ++corner) {
    int pixels=0;
    for (int y=0; y<24; ++y)
      for (int x=0; x<24; ++x)
        pixels+=image[corner&2 ? 511-y : y][corner&1 ? 431-x : x];
    assert(pixels>200);
  }
  unsigned char before[sizeof(g)];
  std::memcpy(before,&g,sizeof(g));
  g.draw(painter);
  assert(!std::memcmp(&g,before,sizeof(g)));
}
static void saves() {
  auto g = openSpace();
  g.rocks[0].b.vx = g.rocks[0].b.vy = -32768;
  assert(!g.valid());
  g = openSpace();
  g.rocks[0].size = 255;
  assert(!g.valid());
  unsigned rng=33;
  for (int trial=0; trial<48; ++trial) {
    g.start(rng);
    Orbit copy{};
    std::memcpy(&copy,&g,sizeof(g));
    for (int i=0; i<500 && g.lives; ++i) {
      rng=rng*1664525u+1013904223u;
      const auto key=A((rng>>16)%5);
      g.step(key);
      copy.step(key);
      assert(g.valid() && !std::memcmp(&g,&copy,sizeof(g)));
      Hud h;
      g.hud(h);
      assert(std::strlen(h.extra)<=9 && std::strlen(h.message)<=34);
    }
  }
}
int main() {
  flight(); impacts(); power(); protection(); clearFirstWave(); firstMoves(); leadSight(); drawTest(); saves();
  std::printf("PASS · Cold Orbit. Dynamics, seams, fragments, pickups, waves, shields and saves (%zu bytes)\n",sizeof(Orbit));
}
