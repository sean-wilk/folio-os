#pragma once
#include "BookCover.h"
#include "BookOrder.h"
#include <new>

namespace core {
// Both layouts share one page of artwork. Only a settled shelf can start a new EPUB decode.
// The main loop checks for keys after each book and paints the finished batch once.
class BookView {
  struct Tile {
    BookCover cover;
    char path[192]{};
    bool pending = false;
    void bind(const char* next) {
      if (!strcmp(next, path)) return;
      snprintf(path, sizeof(path), "%s", next);
      cover.reset();
      pending = false;
      if (*next && strcasecmp(strrchr(next, '.'), ".txt")) {
        bool cached = cover.load(path, nullptr, nullptr, nullptr, true, true);
        pending = !cached || !cover.hasDetails();
      }
    }
  };
  static constexpr int GridSize = 4, ListSize = 5;
  folio::Record<uint32_t> preference;
  bool list = false;
  struct PageArt {
    Tile tiles[std::max(GridSize, ListSize)];
  };
  HalMemory::PsramBuffer memory;
  PageArt* page = nullptr;
  bool changed = false;
  static void fallback(Canvas& c, int x, int y, const char* name, bool text, bool small = false) {
    // Use the same jacket at half size in List. The row already shows the file type there.
    folio::Fingerprint f;
    f.write(reinterpret_cast<const uint8_t*>(name), strlen(name));
    const int scale = small ? 2 : 1, height = 164 / scale;
    c.box(x + 6 / scale, y, 2 / scale, height);
    c.box(x + 10 / scale, y, 1, height);
    c.box(x + 18 / scale, y + 18 / scale, 84 / scale, 2 / scale);
    if (small) {
      c.box(x + 9, y + 14, 30, 1);
    } else {
      c.text(x + 16, y + 48, 17, text ? "TXT" : "EPUB", 88, 1, true, true);
      c.box(x + 18, y + 63, 84, 2);
    }
    const int sun = (36 + int(f.code % 45)) / scale, radius = 12 / scale;
    for (int i = -radius; i <= radius; i++)
      for (int j = -radius; j <= radius; j++)
        if (i * i + j * j <= radius * radius) c.pixel(x + sun + i, y + (small ? 40 : 99) + j);
    for (int i = 12 / scale; i < 112 / scale; i++) {
      int h = (42 - std::abs(i * scale - int(22 + f.code % 68)) / 2) / scale;
      for (int j = 0; j < h; j++)
        if ((i + j) % 4 == 0) c.pixel(x + i, y + height - 1 - j);
      int b = (24 - std::abs(i * scale - int(95 - f.code % 51)) / 3) / scale;
      if (b > 0) c.box(x + i, y + height - b, 1, b);
    }
  }

 public:
  void begin() {
    uint32_t stored = 0;
    list = preference.load("book_view", 1, stored) && stored == 1;
  }
  bool listView() const { return list; }
  bool toggleView() {
    if (!preference.save(list ? 0u : 1u)) return false;
    list = !list;
    clear();
    return true;
  }
  void clear() {
    memory.reset();
    page = nullptr;
    changed = false;
  }
  bool prepare() {
    if (!page) return false;
    for (auto& tile : page->tiles) {
      if (!tile.pending) continue;
      tile.pending = false;
      if (tile.cover.load(tile.path, nullptr, nullptr, nullptr, false, true) || *tile.cover.title() ||
          *tile.cover.author())
        changed = true;
      return false;
    }
    if (!changed) return false;
    changed = false;
    return true;
  }
  template <class Entry>
  void paint(Canvas& c, const BookOrder& order, const Entry* books, bool limited) {
    if (!page) {
      memory = HalMemory::allocatePsram(sizeof(PageArt));
      if (memory) page = new (memory.get()) PageArt{};
    }
    changed = false;
    const int perPage = list ? ListSize : GridSize;
    const int first = order.cursor() / perPage * perPage;
    for (int i = 0; i < perPage; i++) {
      int at = first + i;
      if (at >= order.count) {
        if (page) page->tiles[i].bind("");
        continue;
      }
      const auto& entry = books[order.index(at)];
      bool selected = at == order.cursor();
      bool text = !strcasecmp(strrchr(entry.path, '.'), ".txt");
      char title[192];
      snprintf(title, sizeof(title), "%s", entry.name());
      char* ext = strrchr(title, '.');
      if (ext && (!strcasecmp(ext, ".epub") || !strcasecmp(ext, ".txt"))) *ext = 0;
      for (char* p = title; *p; ++p)
        if (*p == '_') *p = ' ';
      const char* name = title;
      const char* author = "";
      if (page) {
        auto& tile = page->tiles[i];
        tile.bind(entry.path);
        if (*tile.cover.title()) name = tile.cover.title();
        author = tile.cover.author();
      }
      if (list) {
        int y = 202 + i * 99;
        if (selected) c.outline(20, y, 440, 96);
        c.outline(32, y + 5, 60, 86);
        if (!page || !page->tiles[i].cover.thumbnail(c, 34, y + 7)) fallback(c, 34, y + 7, name, text, true);
        const bool wraps = *Canvas::fit(c.fonts, name, 25, 334, selected ? fb::StyleBold : 0, true).next;
        c.text(108, y + (wraps ? 29 : 41), 25, name, 334, 2, selected);
        c.text(108, y + (wraps ? 85 : 72), 20, *author ? author : text ? "Text file" : "EPUB", 334);
      } else {
        int x = 20 + (i % 2) * 224, y = 202 + (i / 2) * 246;
        if (selected) c.outline(x, y, 216, 240);
        int left = x + 52, top = y + 10;
        c.outline(left - 2, top - 2, 116, 168);
        if (!page || !page->tiles[i].cover.paint(c, left, top)) fallback(c, left, top, name, text);
        c.text(x + 9, y + 199, 24, name, 198, 2, selected, true);
      }
      if (selected) {
        char count[32];
        snprintf(count, sizeof(count), "%d / %d", at + 1, order.count);
        c.text(24, 725, 21, count, 112, 1, true);
        if (list && !limited) {
          snprintf(count, sizeof(count), "Page %d of %d", at / perPage + 1,
                   (order.count + perPage - 1) / perPage);
          c.text(312, 725, 20, count, 148, 1, false, true);
        } else {
          c.text(140, 725, 22, limited ? "Some files omitted" : (*author ? author : name), 316);
        }
      }
    }
  }
};
}  // namespace core
