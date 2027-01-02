#pragma once
// The device and the browser share this simulation and rasteriser. One input
// commits a complete step. Painting has no clock and cannot advance the world.
namespace arcade {
enum class Action { Left, Right, Up, Down, Fire };
struct Hud {
  int score = 0, lives = 0, stage = 1;
  const char* primary = nullptr;
  const char* message = "";
  const char* extra = "";
  int count = -1;
  bool over = false;
};
struct Ink {
  static constexpr int Width = 432, Height = 512;
  void *context = nullptr;
  void (*put)(void*, int, int, bool) = nullptr;
  void pixel(int x, int y, bool black = true) {
    if (unsigned(x) < Width && unsigned(y) < Height && put) put(context, x, y, black);
  }
  void box(int x, int y, int w, int h, bool black = true) {
    for (int j = 0; j < h; ++j)
      for (int i = 0; i < w; ++i) pixel(x + i, y + j, black);
  }
  void rect(int x, int y, int w, int h, int width = 1, bool black = true) {
    box(x, y, w, width, black);
    box(x, y + h - width, w, width, black);
    box(x, y, width, h, black);
    box(x + w - width, y, width, h, black);
  }
  void line(int x, int y, int u, int v, int width = 1, bool black = true) {
    const int dx = u < x ? x - u : u - x, dy = v < y ? v - y : y - v;
    const int sx = u < x ? -1 : 1, sy = v < y ? -1 : 1;
    int e = dx + dy;
    for (;;) {
      box(x - width / 2, y - width / 2, width, width, black);
      if (x == u && y == v) break;
      const int e2 = 2 * e;
      if (e2 >= dy) { e += dy; x += sx; }
      if (e2 <= dx) { e += dx; y += sy; }
    }
  }
  void ring(int x, int y, int r, int width = 1, bool black = true) {
    const int ri = r - width, outer = r * r + r, inner = ri < 0 ? -1 : ri * ri + ri;
    for (int j = -r; j <= r; ++j)
      for (int i = -r; i <= r; ++i) {
        int d = i*i + j*j;
        if (d > inner && d <= outer) pixel(x+i, y+j, black);
      }
  }
  void disc(int x, int y, int r, bool black = true) { ring(x, y, r, r+1, black); }
};
}  // namespace arcade
