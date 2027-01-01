#pragma once
#include "BookFile.h"
#include <epub/ImageProbe.h>
#include <render/ImageRenderer.h>
#include <strings.h>

namespace core {
// One bit per pixel at the size of the Read card. Stream directly out of the
// EPUB. Never allocate a source-sized bitmap or send a book name off-device.
class BookCover {
  static constexpr unsigned W = 112, H = 164;
  struct Art {
    uint8_t bits[H][W / 8]{};
  } image;
  char current[192]{};
  bool present = false;
  // Separate records let a 0.7.3 jacket appear immediately while its label is indexed.
  struct Details {
    char title[160]{}, author[128]{};
  } details;
  bool indexed = false;
  template <size_t N>
  static void label(char (&out)[N], const char* raw) {
    if (!raw) return;
    size_t n = strnlen(raw, N);
    if (n == N) {
      --n;
      while (n && (uint8_t(raw[n]) & 192) == 128) --n;
    }
    size_t used = 0;
    for (size_t i = 0; i < n; ++i) {
      if (uint8_t(raw[i]) > 32)
        out[used++] = raw[i];
      else if (used && out[used - 1] != ' ')
        out[used++] = ' ';
    }
    if (used && out[used - 1] == ' ') --used;
    out[used] = 0;
  }
  unsigned width = 0, height = 0, rows = 0;
  static bool row(void* ctx, uint16_t y, const uint8_t* gray, uint16_t n) {
    auto& self = *static_cast<BookCover*>(ctx);
    if (y != self.rows || y >= self.height || n != self.width) return false;
    auto* line = self.image.bits[(H - self.height) / 2 + y];
    uint8_t dither[W / 8]{};
    fb::ditherRowOrdered(gray, n, y, dither);
    for (unsigned i = 0; i < n; ++i) {
      unsigned x = (W - n) / 2 + i;
      if (dither[i / 8] & (128 >> (i % 8))) line[x / 8] |= 128 >> (x % 8);
    }
    self.rows++;
    return true;
  }
  bool render(fb::BookSource& file, const fb::Book& book, fb::Arena& work) {
    // The SDK resolves EPUB 2 meta cover IDs and EPUB 3 cover-image properties.
    // Some publishers only supply a clearly named raster alongside an SVG wrapper.
    for (int pass = 0; pass < 2; ++pass) {
      for (size_t i = 0; i < book.manifestCount(); ++i) {
        auto* item = book.manifestItem(i);
        if (!item || !item->href || item->isCoverImage != (pass == 0)) continue;
        const char* base = strrchr(item->href, '/');
        base = base ? base + 1 : item->href;
        if (pass && strncasecmp(base, "cover", 5) && strncasecmp(base, "frontcover", 10) &&
            (!item->id || strncasecmp(item->id, "cover", 5)))
          continue;
        auto* zip = book.zip().find(item->href);
        fb::ImageInfo info{};
        if (!zip || fb::probeImage(file, *zip, work, &info) != Status::Ok || !info.width || !info.height ||
            info.kind == fb::ImageInfo::Kind::Unknown)
          continue;
        width = std::min<unsigned>(W, info.width);
        height = std::min<unsigned>(H, info.height);
        if (width * info.height > height * info.width)
          width = height * info.width / info.height;
        else
          height = width * info.height / info.width;
        if (!width || !height) continue;
        fb::PageImage place{item->href, 0, 0, uint16_t(width), uint16_t(height)};
        image = {};
        rows = 0;
        if (fb::ImageRenderer::render(file, book.zip(), place, work, row, this) == Status::Ok &&
            rows == height)
          return true;
      }
    }
    return false;
  }

 public:
  bool matches(const char* path) const { return !strcmp(path, current); }
  const char* title() const { return details.title; }
  const char* author() const { return details.author; }
  bool hasDetails() const { return indexed; }
  void reset() {
    current[0] = 0;
    present = indexed = false;
    details = {};
  }
  bool load(const char* path, BookFile* source = nullptr, const fb::Book* book = nullptr,
            fb::Arena* scratch = nullptr, bool cachedOnly = false, bool withDetails = false) {
    if (!strcasecmp(strrchr(path, '.'), ".txt")) return false;
    if (matches(path) && (present || !book) && (!withDetails || indexed)) return present;
    reset();
    snprintf(current, sizeof(current), "%s", path);
    BookFile local;
    if (!source && !local.open(path)) return false;
    BookFile& f = source ? *source : local;
    char id[30]{}, key[40]{};
    uint32_t tag;
    if (!f.identity(path, id, tag)) return false;
    snprintf(key, sizeof(key), "cover_%s", id);
    folio::Record<Art> record;
    present = record.load(key, tag, image);
    if (present && !withDetails && !book) return true;
    folio::Record<Details> labels;
    snprintf(key, sizeof(key), "label_%s", id);
    indexed = labels.load(key, tag, details) && !details.title[159] && !details.author[127];
    if (!indexed) details = {};
    if (cachedOnly) {
      if (!present || !indexed) current[0] = 0;
      return present;
    }
    if (present && indexed) return true;
    auto capture = [&](const fb::Book& epub, fb::Arena& temp) {
      if (!indexed) {
        label(details.title, epub.metadata().title);
        label(details.author, epub.metadata().author);
        indexed = true;
        labels.save(details);
      }
      if (!present) {
        temp.reset();
        present = render(f, epub, temp);
        if (present) record.save(image);
      }
    };
    if (book && scratch) {
      capture(*book, *scratch);
    } else {
      // Build an uncached cover directly from the EPUB while the shelf is idle.
      auto a = HalMemory::allocatePsram(512 * 1024), b = HalMemory::allocatePsram(768 * 1024);
      if (!a || !b) {
        reset();
        return false;
      }
      fb::Arena index, temp;
      index.init(a.get(), 512 * 1024);
      temp.init(b.get(), 768 * 1024);
      fb::Book epub;
      if (epub.open(f, index, temp) == Status::Ok) capture(epub, temp);
    }
    return present;
  }
  bool draw(Canvas& c, const char* path, int x, int y) {
    if (!load(path)) return false;
    return paint(c, x, y);
  }
  bool paint(Canvas& c, int x, int y) const {
    if (!present) return false;
    for (unsigned j = 0; j < H; ++j)
      for (unsigned i = 0; i < W; ++i)
        if (image.bits[j][i / 8] & (128 >> (i % 8))) c.pixel(x + i, y + j);
    return true;
  }
  // Downsample the cached one-bit cover without decoding another image.
  bool thumbnail(Canvas& c, int x, int y) const {
    if (!present) return false;
    static constexpr unsigned threshold[2][2] = {{0, 2}, {3, 1}};
    for (unsigned j = 0; j < H; j += 2) {
      for (unsigned i = 0; i < W; i += 2) {
        const unsigned mask = 128 >> (i % 8);
        unsigned dark = 0;
        for (unsigned row : {j, j + 1}) {
          auto bits = image.bits[row][i / 8];
          dark += bool(bits & mask) + bool(bits & (mask >> 1));
        }
        if (dark > threshold[(j / 2) % 2][(i / 2) % 2]) c.pixel(x + i / 2, y + j / 2);
      }
    }
    return true;
  }
  static void forget(const char* path) {
    folio::Fingerprint h;
    h.write((const uint8_t*)path, strlen(path));
    for (const auto* prefix : {"cover", "label"}) {
      for (int i = 0; i < 2; ++i) {
        char name[64];
        snprintf(name, sizeof(name), "/Folio/core/%s_book_%08lx.%d", prefix, (unsigned long)h.code, i);
#ifdef ARDUINO
        if (Storage.exists(name)) SdMan.remove(name);
#else
        std::error_code ec;
        std::filesystem::remove(Storage.mount + name, ec);
#endif
      }
    }
  }
};
}  // namespace core
