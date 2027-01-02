#pragma once
#include "ArcadeBase.h"

namespace arcade {
// Cold Orbit. Coordinates are sixteenths of a pixel, velocities pixels per
// turn. Integrating sixteen times lets even the fastest shot cross a seam
// and hit a small spinning shard in the same turn.
struct Orbit {
  static constexpr int Q = 16, W = Ink::Width, H = Ink::Height;
  static constexpr int Life = 9, Fan = 1, Pulse = 2;
  struct Pair { int x, y; };
  struct Body { short x, y, vx, vy; };
  struct Rock { Body b; unsigned char size, angle, shape; };
  struct Shot { Body b; unsigned char ttl, wide; };
  struct Drop { Body b; unsigned char ttl, type; };
  struct Flash { short x, y; unsigned char ttl; };
  enum Notice { Quiet, Split, Dust, NewFan, NewPulse, Crash, Wave };

  Body ship{};
  Rock rocks[16]{};      // Four large rocks can produce at most 16 shards.
  Shot shots[3 * Life]{};
  Drop drops[4]{};
  Flash debris[6]{};
  Flash trail[5]{};
  unsigned seed = 0, turns = 0;
  int angle = 0, points = 0, stage = 0, lives = 0;
  int weapon = 0, ammo = 0, shield = 0, notice = Quiet;
  unsigned char thrust = 0;

  unsigned next() {
    seed = seed * 1664525u + 1013904223u;
    return seed >> 16;
  }
  static int wrap(int n, int span) { return n < 0 ? n + span : n >= span ? n - span : n; }
  static int delta(int n, int span) { return n < -span/2 ? n+span : n > span/2 ? n-span : n; }
  static int sine(int d) {
    static constexpr int table[] = {0, 66, 128, 181, 222, 247, 256};
    const int a = d % 12;
    return table[a > 6 ? 12-a : a] * ((d / 12) & 1 ? -1 : 1);
  }
  static int scale(int n) { return (n + (n < 0 ? -128 : 128)) / 256; }
  static Pair ray(int heading, int length) {
    return {scale(sine(heading)*length), -scale(sine(heading+6)*length)};
  }
  static Body offset(Body b, Pair p) {
    b.x = short(wrap(b.x+p.x*Q, W*Q));
    b.y = short(wrap(b.y+p.y*Q, H*Q));
    return b;
  }
  static void move(Body& b) {
    b.x = short(wrap(b.x+b.vx, W*Q));
    b.y = short(wrap(b.y+b.vy, H*Q));
  }
  static int norm(int x, int y) { return x*x + y*y; }
  static int range(const Body& a, const Body& b) {
    return norm(delta(a.x-b.x, W*Q), delta(a.y-b.y, H*Q));
  }
  static void accelerate(Body& b, Pair p, int limit) {
    int x = b.vx+p.x, y = b.vy+p.y, speed = limit;
    while (speed*speed < norm(x,y)) ++speed;
    b.vx = short(x*limit/speed);
    b.vy = short(y*limit/speed);
  }

  // The same eight vertices define both the dark silhouette and contact.
  // Test a disc against the edges in the nearest periodic image of the rock.
  static int radius(const Rock& r) { return 2 + r.size*10; }
  static Pair vertex(const Rock& r, int i) {
    static constexpr int cut[] = {100, 88, 104, 93, 84, 101, 87, 96};
    return ray(r.angle+3*i, radius(r)*cut[(i+r.shape)&7]/100);
  }
  static bool touches(const Rock& r, const Body& b, int rad) {
    const int reach = (radius(r)+rad+4)*Q;
    if (range(r.b,b) > reach*reach) return false;
    const int x = delta(b.x-r.b.x,W*Q)/Q, y = delta(b.y-r.b.y,H*Q)/Q;
    Pair a = vertex(r,7);
    bool inside = true;
    for (int i=0; i<8; ++i) {
      Pair v = vertex(r,i);
      int dx = v.x-a.x, dy = v.y-a.y, px = x-a.x, py = y-a.y;
      if (dx*py-dy*px < 0) inside = false;
      int t = dx*px+dy*py, d = norm(dx,dy);
      if (t < 0) t = 0;
      if (t > d) t = d;
      if (norm(px-dx*t/d,py-dy*t/d) <= rad*rad) return true;
      a = v;
    }
    return inside;
  }
  void rock(Body b, int size) {
    for (auto& r : rocks) if (!r.size) {
      r.b = b;
      r.size = static_cast<unsigned char>(size);
      r.angle = static_cast<unsigned char>(next()%24);
      r.shape = static_cast<unsigned char>(next()%8);
      return;
    }
  }
  void drop(Body b, int type) {
    for (auto& d : drops) if (!d.ttl) {
      b.vx /= 3;
      b.vy /= 3;
      d = {b, 32, static_cast<unsigned char>(type)};
      return;
    }
  }
  void spark(const Body& b) {
    for (auto& f : debris) if (!f.ttl) {
      f = {b.x,b.y,3};
      return;
    }
  }
  void wave() {
    if (stage < 99) ++stage;
    for (auto& s : shots) s.ttl = 0;
    for (auto& d : drops) d.ttl = 0;
    for (auto& t : trail) t.ttl = 0;
    for (auto& f : debris) f.ttl = 0;
    ship = {W*Q/2,H*Q/2,0,0};
    angle = 0;
    thrust = false;
    shield = 0;
    notice = Wave;
    if (stage == 1) {
      // Give a new pilot a clear shot and a collectible on the thrust line.
      rock({208*Q,118*Q,2,1},3);
      rock({67*Q,353*Q,3,-2},2);
      rock({365*Q,157*Q,-4,3},2);
      drop({216*Q,186*Q,0,0},Fan);
    } else {
      const int phase = int(next()%24);
      for (int i=0; i<4; ++i) {
        int dir = phase+6*i;
        Body b = offset(ship,ray(dir,148+int(next()%42)));
        accelerate(b,ray(dir+9+int(next()%7),stage<6 ? stage+2 : 8),9);
        rock(b, i<stage ? 3 : 2);
      }
      drop(offset(ship,ray(phase+3,66)), stage&1 ? Fan : Pulse);
    }
  }
  void start(unsigned value) {
    *this = Orbit{};
    seed = value;
    lives = 3;
    wave();
  }
  Body projectile(int dir) const {
    Body b = offset(ship,ray(dir,15));
    const Pair velocity = ray(dir,weapon==Pulse ? 53 : 42);
    b.vx += velocity.x;
    b.vy += velocity.y;
    return b;
  }
  void fire() {
    const int n = weapon==Fan ? 1 : 0;
    for (int k=-n; k<=n; ++k) {
      const int dir = angle+24+k;
      for (auto& s : shots) if (!s.ttl) {
        s.b = projectile(dir);
        s.ttl = Life;
        s.wide = weapon==Pulse;
        break;
      }
    }
    if (ammo && !--ammo) weapon=0;
  }
  static void spin(Rock& r, unsigned turn) {
    if (turn%r.size==0)
      r.angle=static_cast<unsigned char>(wrap(r.angle+(r.shape&1 ? 1 : -1),24));
  }
  void destroy(Rock& target, const Body& shot) {
    const int old = target.size;
    const Body body = target.b;
    target.size = 0;
    spark(body);
    points += old*25;
    if (points>99999) points=99999;
    if (notice==Quiet) notice = old>1 ? Split : Dust;
    if (old==1) return;
    if (old==3) drop(body,Pulse);
    else if (next()%3==0) drop(body,Fan);
    // The fragments carry the parent's drift and a small shot impulse.
    // A pair of equal, opposite kicks separates them across the impact axis.
    const int tx = shot.vy-body.vy, ty = body.vx-shot.vx;
    int length=1;
    while (length*length < norm(tx,ty)) ++length;
    for (int i=0; i<2; ++i) {
      const int dist = (i ? 1 : -1)*(4+10*(old-1));
      const int kick = (i ? 1 : -1)*(old==3 ? 5 : 7);
      Body piece = offset(body,{tx*dist/length,ty*dist/length});
      accelerate(piece,{tx*kick/length + shot.vx/18,ty*kick/length + shot.vy/18},15);
      rock(piece,old-1);
    }
  }
  void crash() {
    spark(ship);
    notice = Crash;
    if (!--lives) return;
    // Pick the safest of nine landing points instead of dropping the next
    // ship into a rock. Protection lasts three complete subsequent turns.
    int best = -1;
    for (int i=0; i<9; ++i) {
      Body spot{short((72+144*(i%3))*Q),short((86+170*(i/3))*Q),0,0};
      int nearest = W*W*Q*Q;
      for (const auto& r : rocks) if (r.size) {
        int d = range(spot,r.b);
        if (d<nearest) nearest=d;
      }
      if (nearest>best) { ship=spot; best=nearest; }
    }
    shield=4;
    thrust=false;
    angle=0;
    for (auto& t : trail) t.ttl=0;
  }
  void step(Action action) {
    if (!lives) return;
    ++turns;
    notice=Quiet;
    thrust=action==Action::Up;
    if (action==Action::Left) angle=wrap(angle-1,24);
    if (action==Action::Right) angle=wrap(angle+1,24);
    if (thrust) accelerate(ship,ray(angle,6),20);
    if (action==Action::Fire) fire();
    for (int i=4; i>0; --i) trail[i]=trail[i-1];
    trail[0]={ship.x,ship.y,1};
    for (auto& f : debris) if (f.ttl) --f.ttl;
    for (auto& r : rocks) if (r.size) spin(r,turns);
    for (int frame=0; frame<Q; ++frame) {
      move(ship);
      for (auto& r : rocks) if (r.size) move(r.b);
      for (auto& s : shots) if (s.ttl) {
        move(s.b);
        for (auto& r : rocks) if (r.size && touches(r,s.b,s.wide ? 7 : 2)) {
          destroy(r,s.b);
          s.ttl=0;
          break;
        }
      }
      for (auto& d : drops) if (d.ttl) {
        move(d.b);
        if (range(d.b,ship) <= 22*22*Q*Q) {
          weapon=d.type;
          ammo=weapon==Fan ? 4 : 6;
          notice=weapon==Fan ? NewFan : NewPulse;
          d.ttl=0;
        }
      }
      if (!shield) for (const auto& r : rocks) if (r.size && touches(r,ship,10)) {
        crash();
        if (!lives) return;
        break;
      }
    }
    if (shield) --shield;
    for (auto& s : shots) if (s.ttl) --s.ttl;
    for (auto& d : drops) if (d.ttl) --d.ttl;
    for (const auto& r : rocks) if (r.size) return;
    wave();
  }

  static bool sane(const Body& b,int speed) {
    return b.x>=0 && b.y>=0 && b.x<W*Q && b.y<H*Q &&
      b.vx>=-speed && b.vx<=speed && b.vy>=-speed && b.vy<=speed && norm(b.vx,b.vy)<=speed*speed;
  }
  bool valid() const {
    if (stage<1 || stage>99 || lives<0 || lives>3 || points<0 || points>99999 ||
        angle<0 || angle>=24 || thrust>1 || shield<0 || shield>3 || weapon<0 || weapon>2 ||
        ammo<0 || ammo>(weapon==Pulse ? 6 : 4) || bool(weapon)!=bool(ammo) ||
        notice<Quiet || notice>Wave || !sane(ship,20)) return false;
    int mass=0;
    for (const auto& r : rocks) if (r.size) {
      if (r.size>3 || r.angle>=24 || r.shape>=8 || !sane(r.b,15)) return false;
      mass+=1<<(r.size-1);
    }
    for (const auto& s : shots) if (s.ttl && (s.ttl>Life || s.wide>1 || !sane(s.b,75))) return false;
    for (const auto& d : drops) if (d.ttl && (d.ttl>32 || d.type<1 || d.type>2 || !sane(d.b,6))) return false;
    for (const auto& f : debris) if (f.ttl>3 || (f.ttl && !sane({f.x,f.y,0,0},0))) return false;
    for (const auto& f : trail) if (f.ttl>1 || (f.ttl && !sane({f.x,f.y,0,0},0))) return false;
    return mass>0 && mass<=16;
  }
  // A single small shard can slip between two headings. Bracket it only
  // when a shot fired now would actually meet it, including across a seam.
  const Rock* lastShard() const {
    const Rock* last=nullptr;
    for (const auto& r : rocks) if (r.size) {
      if (last || r.size>1) return nullptr;
      last=&r;
    }
    return last;
  }
  bool linedUp(const Rock& target) const {
    const int n=weapon==Fan ? 1 : 0;
    for (int k=-n; k<=n; ++k) {
      Rock rock=target;
      Body shot=projectile(angle+24+k);
      for (int t=1; t<=Life; ++t) {
        spin(rock,turns+t);
        for (int frame=0; frame<Q; ++frame) {
          move(rock.b);
          move(shot);
          if (touches(rock,shot,weapon==Pulse ? 7 : 2)) return true;
        }
      }
    }
    return false;
  }
  bool closePass() const {
    if (shield) return false;
    for (const auto& r : rocks) if (r.size) {
      const int near=(radius(r)+15)*Q;
      for (int t=1; t<=2; ++t) {
        const Body relative=offset(r.b,{(r.b.vx-ship.vx)*t,(r.b.vy-ship.vy)*t});
        if (range(ship,relative) < near*near) return true;
      }
    }
    return false;
  }
  void hud(Hud& h) const {
    h.score=points; h.stage=stage; h.lives=lives; h.over=!lives;
    h.extra=weapon==Fan ? "Spread" : weapon==Pulse ? "Pulse" : "Rocks";
    h.count=ammo;
    if (!weapon) for (const auto& r : rocks) if (r.size) ++h.count;
    const Rock* last=lastShard();
    h.message=!lives ? "Ship lost. Press Replay." :
      notice==Crash ? "Hull lost. Shield up." :
      notice==NewFan ? "Spread ready. Four triple shots." :
      notice==NewPulse ? "Pulse ready. Six heavy shots." :
      closePass() ? "Close pass! Watch your drift." :
      last && linedUp(*last) ? "Last shard lined up. Fire!" :
      notice==Split ? "Rock split. Watch the shards." :
      notice==Dust ? "Shard cleared." :
      notice==Wave && stage>1 ? "Belt clear. New wave." :
      shield==1 ? "One turn of shield left." :
      shield ? "Shield active. Keep moving." :
      ammo==1 ? (weapon==Fan ? "One spread shot left." : "One pulse shot left.") :
      last ? "Lead the shard. Watch its trail." :
      ammo ? "Only firing spends a shot." :
      "Break rocks. Catch diamonds.";
  }

  // Repeat only the clipped edge of each seam-crossing object.
  template<typename Draw>
  static void copies(int x, int y, int pad, Draw render) {
    const int dx=x<pad ? W : x>=W-pad ? -W : 0;
    const int dy=y<pad ? H : y>=H-pad ? -H : 0;
    render(x,y);
    if (dx) render(x+dx,y);
    if (dy) render(x,y+dy);
    if (dx && dy) render(x+dx,y+dy);
  }
  static void asteroid(Ink& g, const Rock& r, int x, int y) {
    Pair edge[8];
    for (int i=0; i<8; ++i) edge[i]=vertex(r,i);
    const int rad=radius(r);
    // Two short streaks trail the rock. Their length reflects speed.
    const int vx=r.b.vx*Q, vy=r.b.vy*Q;
    if (vx || vy) {
      int speed=1;
      while (speed*speed < norm(vx,vy)) ++speed;
      for (int side=-1; side<=1; side+=2) {
        const int d=rad+4, off=side*rad/3;
        const int u=x+(-vx*d+vy*off)/speed, v=y+(-vy*d-vx*off)/speed;
        const int length=side<0 ? speed/Q+8 : speed/(2*Q)+5;
        g.line(u,v,u-vx*length/speed,v-vy*length/speed,2);
      }
    }
    for (int j=-rad-3; j<=rad+3; ++j) {
      int left=50, right=-50;
      for (int i=0; i<8; ++i) {
        Pair a=edge[i], b=edge[(i+1)&7];
        if ((a.y>j)==(b.y>j)) continue;
        int k=a.x+(j-a.y)*(b.x-a.x)/(b.y-a.y);
        if (k<left) left=k;
        if (k>right) right=k;
      }
      if (right>=left) g.box(x+left,y+j,right-left+1,1);
    }
    // A lit lip, an offset crater and a pair of tiny pits turn with the rock.
    for (int i=0; i<2; ++i) {
      Pair a=edge[i], b=edge[i+1];
      g.line(x+a.x*3/4,y+a.y*3/4,x+b.x*3/4,y+b.y*3/4,r.size==3 ? 3 : 2,false);
    }
    Pair p=ray(r.angle+17,rad/3);
    g.ring(x+p.x,y+p.y,rad/4,2,false);
    p=ray(r.angle+9,rad/2);
    g.disc(x+p.x,y+p.y,r.size,false);
    g.disc(x+p.x/2,y+p.y/2,1,false);
  }
  void pilot(Ink& g,int x,int y) const {
    // A swept dart with an open tail. A two-dot sight marks the nose.
    const Pair tip=ray(angle,16), a=ray(angle+9,16), b=ray(angle+15,16);
    const Pair tail=ray(angle+12,6);
    g.disc(x,y,8,false);
    g.line(x+tip.x,y+tip.y,x+a.x,y+a.y,3);
    g.line(x+tip.x,y+tip.y,x+b.x,y+b.y,3);
    g.line(x+tail.x,y+tail.y,x+a.x,y+a.y,3);
    g.line(x+tail.x,y+tail.y,x+b.x,y+b.y,3);
    g.disc(x,y,3);
    for (int i=0; i<2; ++i) {
      const Pair p=ray(angle,24+8*i);
      g.disc(x+p.x,y+p.y,2-i);
    }
    if (weapon==Fan) for (int side=-1; side<=1; side+=2) {
      const Pair p=ray(angle+24+side,28);
      g.disc(x+p.x,y+p.y,2);
    }
    if (weapon==Pulse) {
      const Pair p=ray(angle,32);
      g.ring(x+p.x,y+p.y,4,2);
    }
    if (thrust) {
      const Pair end=ray(angle+12,21);
      g.line(x+tail.x,y+tail.y,x+end.x,y+end.y,3);
    }
    if (shield) g.ring(x,y,22,2);
  }
  void draw(Ink& g) const {
    // Static reference stars make drift visible even between sparse turns.
    for (int i=0; i<61; ++i) {
      int x=(i*79+31)%W, y=(i*i*37+29*i+53)%H;
      g.box(x,y,2,2);
      if (!(i%11)) { g.box(x-2,y,6,1); g.box(x,y-2,1,6); }
    }
    for (int i=0; i<5; ++i) if (trail[i].ttl)
      copies(trail[i].x/Q,trail[i].y/Q,4,[&](int x,int y){ g.disc(x,y,i<2 ? 2 : 1); });
    for (const auto& r : rocks) if (r.size)
      copies(r.b.x/Q,r.b.y/Q,64,[&](int x,int y){ asteroid(g,r,x,y); });
    const Rock* last=lastShard();
    if (lives && last && linedUp(*last))
      copies(last->b.x/Q,last->b.y/Q,22,[&](int x,int y){
        for (int a=-1; a<=1; a+=2) for (int b=-1; b<=1; b+=2) {
          g.line(x+18*a,y+18*b,x+10*a,y+18*b,2);
          g.line(x+18*a,y+18*b,x+18*a,y+10*b,2);
        }
      });
    for (const auto& f : debris) if (f.ttl)
      copies(f.x/Q,f.y/Q,30,[&](int x,int y){
        for (int i=0; i<24; i+=3) {
          Pair p=ray(i,30-6*f.ttl), q=ray(i,30-4*f.ttl);
          g.line(x+p.x,y+p.y,x+q.x,y+q.y,2);
        }
      });
    for (const auto& d : drops) if (d.ttl)
      copies(d.b.x/Q,d.b.y/Q,17,[&](int x,int y){
        g.disc(x,y,12,false);
        for (int a=-1; a<=1; a+=2)
          for (int b=-1; b<=1; b+=2) g.line(x+14*a,y,x,y+14*b,3);
        if (d.type==Fan) {
          g.line(x,y+5,x-5,y-3,2);
          g.line(x,y+5,x+5,y-3,2);
          g.line(x,y+5,x,y-6,2);
        } else g.disc(x,y,5);
      });
    for (const auto& s : shots) if (s.ttl)
      copies(s.b.x/Q,s.b.y/Q,22,[&](int x,int y){
        g.line(x,y,x-s.b.vx/4,y-s.b.vy/4,2);
        g.disc(x,y,s.wide ? 7 : 3);
        if (s.wide) g.disc(x,y,3,false);
      });
    if (lives) copies(ship.x/Q,ship.y/Q,38,[&](int x,int y){ pilot(g,x,y); });
  }
};
static_assert(sizeof(Orbit)<=1000, "Orbit save must fit the Classic arcade budget.");
} // namespace arcade
