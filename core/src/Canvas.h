#pragma once
#include "Reader.h"
#include "Controls.h"
#include <cstdio>

namespace core {
struct Canvas {
  fb::FontChain& fonts;
  fb::FrameTarget frame;
  fb::FontChain* prose = nullptr;
  Canvas(fb::FontChain& f, uint8_t* b, bool preserve = false)
      : fonts(f), frame{b, 800, 480, 100, fb::FrameFormat::Mono1Dithered, fb::FrameRotation::Portrait} {
    if (!preserve) clear();
  }
  void clear() { memset(frame.framebuffer, 255, 48000); }
  void pixel(int x, int y, bool toggle = false) {
    if (unsigned(x) >= 480 || unsigned(y) >= 800) return;
    uint8_t& b = frame.framebuffer[(479 - x) * 100 + (y >> 3)];
    const auto mask = 128 >> (y & 7);
    if (toggle)
      b ^= mask;
    else
      b &= ~mask;
  }
  void box(int x, int y, int width, int height, bool toggle = false) {
    for (int i = 0; i < width; i++)
      for (int j = 0; j < height; j++) pixel(x + i, y + j, toggle);
  }
  void rule(int y) { box(24, y, 432, 2); }
  void outline(int x, int y, int width, int height) {
    box(x, y, width, 3, true);
    box(x, y + height - 3, width, 3, true);
    box(x, y + 3, 3, height - 6, true);
    box(x + width - 3, y + 3, 3, height - 6, true);
  }
  // Measure once with the same font metrics used by the compositor. Split only at UTF-8 boundaries.
  struct Line {
    const char* next;
    int width;
  };
  static Line fit(fb::FontChain& font, const char* p, int size, int width, uint8_t flags, bool wrap) {
    const char* q = p;
    int used = 0;
    uint32_t prev = 0;
    Line space{nullptr, 0};
    while (*q) {
      const char* start = q;
      uint32_t cp = uint8_t(*q++);
      if (cp >= 128) {
        int n = cp < 224 ? 1 : cp < 240 ? 2 : 3;
        cp &= (1u << (6 - n)) - 1;
        while (n-- && (uint8_t(*q) & 192) == 128) cp = (cp << 6) | (uint8_t(*q++) & 63);
      }
      if (cp == '\n') return {q, used};
      if (cp == ' ' && start != p) space = {q, used};
      int next = used + font.advance(cp, size, flags) + (prev ? font.kerning(prev, cp, size, flags) : 0);
      if (next > width && start != p) return wrap && space.next ? space : Line{start, used};
      used = next;
      prev = cp;
    }
    return {q, used};
  }
  void run(fb::FontChain& font, int x, int y, int size, const char* p, const char* end, uint8_t flags = 0) {
    while (end > p && (end[-1] == ' ' || end[-1] == '\n')) --end;
    fb::PageTextRun r{p, uint16_t(end - p), int16_t(x), int16_t(y), uint16_t(size), flags};
    fb::Page page{};
    page.runs = &r;
    page.runCount = 1;
    fb::PageRenderer::renderText(page, font, frame);
  }
  int text(int x, int y, int size, const char* p, int width = 432, int lines = 1, bool bold = false,
           bool centered = false, bool serif = false) {
    auto flags = uint8_t(bold ? fb::StyleBold : 0);
    auto& font = serif && prose ? *prose : fonts;
    if (!p) return y;
    while (*p && lines-- > 0 && y < 800) {
      auto line = fit(font, p, size, width, flags, lines > 0);
      // A clipped preview should never read like a complete decision or time.
      constexpr char dots[] = "…";
      int tail = modern && !lines && *line.next ? font.advance(0x2026, size, flags) : 0;
      if (tail) line = fit(font, p, size, width - tail, flags, false);
      int left = x + (centered ? (width - line.width - tail) / 2 : 0);
      run(font, left, y, size, p, line.next, flags);
      if (tail) run(font, left + line.width, y, size, dots, dots + sizeof(dots) - 1, flags);
      p = line.next;
      y += size + 6;
    }
    return y;
  }
  void rounded(int x, int y, int width, int height) {
    for (int j = 0; j < height; j++) {
      int edge = std::min(j, height - 1 - j);
      int inset = edge < 2 ? 7 : edge < 4 ? 4 : edge < 7 ? 2 : 0;
      box(x + inset, y + j, width - 2 * inset, 1, true);
    }
  }
  void item(int top, const char* name, bool active, int height = 72) {
    text(40, top + height / 2 + 8, 26, name, 398, 1, active);
    if (active) {
      if (modern)
        outline(24, top, 432, height);
      else
        box(24, top, 432, height, true);
    }
  }
  bool swapped = false, modern = false;
  void hints(const char* ok, const char* back, const char* left = "Prev", const char* right = "Next",
             const char* progress = nullptr) {
    rule(744);
    const char* labels[] = {back, ok, left, right};
    for (int i = 0; i < 4; i++) {
      const auto action = mappedKey(bottomKeys[i], swapped);
      const char* label = labels[unsigned(action)];
      if (!label) continue;
      const int x = progress && i == 3 ? 437 : 14 + i * 116, y = 772;
      if (action == Key::Open) {
        for (int j = 0; j < 7; j++) box(x + j, y + j, 3, 3);
        for (int j = 0; j < 14; j++) box(x + 6 + j, y + 6 - j, 3, 3);
      } else {
        const int sign = action == Key::Right ? -1 : 1, tip = x + (sign == 1 ? 1 : 19);
        for (int j = 0; j < 9; j++) {
          box(tip + j * sign, y - j, 3, 3);
          box(tip + j * sign, y + j, 3, 3);
        }
        box(x + 2, y, 18, 3);
        if (action == Key::Back) box(x + 18, y - 9, 3, 10);
      }
      if (!*label) continue;
      int size = 19;
      while (size > 14 && *fit(fonts, label, size, 84, 0, false).next) --size;
      text(x + 28, 780, size, label, 84);
    }
    if (progress) {
      int size = 18;
      while (size > 12 && *fit(fonts, progress, size, 163, 0, false).next) --size;
      text(270, 780, size, progress, 163, 1, false, true);
    }
  }
  void footer(const char* help) {
    rule(744);
    text(24, 780, 20, help);
  }
};
}  // namespace core
