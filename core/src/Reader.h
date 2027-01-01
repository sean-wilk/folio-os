#pragma once
#include <FreeInkBook.h>
#include <cache/PageCache.h>
#include <render/PageRenderer.h>
#include <algorithm>
#include <cstring>
#include "HalMemory.h"

namespace core {
namespace fb = freeink::book;
using Status = fb::BookStatus;

class Chapter final : public fb::CacheStorage {
  static constexpr size_t Capacity = 1536 * 1024;
  HalMemory::PsramBuffer bytes;
  uint32_t length = 0;
  bool valid = false;

 public:
  bool exists(const char*) override { return valid; }
  bool remove(const char*) override {
    valid = false;
    length = 0;
    return true;
  }
  int64_t fileSize(const char*) override { return valid ? int64_t(length) : -1; }
  int32_t readAt(const char*, uint32_t off, void* dst, uint32_t n) override {
    if (!valid || off > length || n > length - off) return -1;
    memcpy(dst, bytes.get() + off, n);
    return n;
  }
  bool beginWrite(const char*) override {
    if (!bytes) bytes = HalMemory::allocatePsram(Capacity);
    length = 0;
    valid = false;
    return bool(bytes);
  }
  bool write(const void* data, uint32_t n) override {
    if (!bytes || n > Capacity - length) return false;
    memcpy(bytes.get() + length, data, n);
    length += n;
    return true;
  }
  bool endWrite() override {
    valid = length != 0;
    return valid;
  }
  uint32_t used() const { return length; }
};

struct Location {
  uint32_t spine = 0;
  uint32_t page = 0;
  uint32_t size = 25;
  bool operator==(const Location& other) const {
    return spine == other.spine && page == other.page && size == other.size;
  }
};

// The controller owns the file lifetime. Only the current chapter is cached, in PSRAM.
class Reader {
  static constexpr size_t BookBytes = 512 * 1024, WorkBytes = 768 * 1024, IndexBytes = 64 * 1024;
  HalMemory::PsramBuffer catalog, work, index;
  fb::Arena bookArena, scratch, offsets;
  fb::Book book;
  fb::BookSource& source;
  fb::LayoutParams layout;
  Chapter cache;
  fb::PageCacheReader pages;
  const bool plain;
  Location cursor;
  bool loaded = false;

  Status paginate(uint32_t spine, uint32_t size) {
    loaded = false;
    scratch.reset();
    offsets.reset();
    layout.baseSizePx = size;
    const auto generation = fb::layoutGenerationHash(layout, 1);
    fb::PageCacheWriter writer;
    if (!writer.begin(cache, "live", generation, scratch)) return Status::OutOfMemory;
    uint32_t chars = 0;
    Status status = Status::NotFound;
    if (plain) {
      status = fb::ChapterLayout::layoutPlainText(source, layout, scratch, writer, nullptr, &chars);
    } else {
      auto* item = book.spineItem(spine);
      auto* entry = item && item->href ? book.zip().find(item->href) : nullptr;
      if (!entry) return Status::NotFound;
      status = fb::ChapterLayout::layout(source, book.zip(), *entry, entry->name, layout, scratch, writer,
                                         nullptr, &chars);
    }
    if (writer.failed()) return Status::OutOfMemory;
    if (status != Status::Ok) return status;
    writer.setTotalChars(chars);
    if (!writer.pageCount()) return Status::NotFound;
    if (!writer.finish()) return Status::IoError;
    status = pages.open(cache, "live", generation, offsets);
    if (status != Status::Ok || !pages.pageCount()) return status == Status::Ok ? Status::NotFound : status;
    loaded = true;
    cursor = {spine, 0, size};
    return Status::Ok;
  }

 public:
  Reader(fb::BookSource& s, fb::FontChain& fonts, bool txt) : source(s), plain(txt) {
    layout.pageWidth = 480;
    layout.pageHeight = 800;
    layout.marginLeft = layout.marginRight = 26;
    layout.marginBottom = 54;
    layout.marginTop = 26;
    layout.lineSpacingPct = 118;
    layout.font = &fonts;
  }
  Status open(Location restore = {}) {
    catalog = HalMemory::allocatePsram(BookBytes);
    work = HalMemory::allocatePsram(WorkBytes);
    index = HalMemory::allocatePsram(IndexBytes);
    if (!catalog || !work || !index) return Status::OutOfMemory;
    bookArena.init(catalog.get(), BookBytes);
    scratch.init(work.get(), WorkBytes);
    offsets.init(index.get(), IndexBytes);
    if (!plain) {
      auto status = book.open(source, bookArena, scratch);
      if (status != Status::Ok) return status;
    }
    if (restore.spine >= chapters() || restore.size < 18 || restore.size > 36) restore = {};
    auto status = paginate(restore.spine, restore.size);
    if (status == Status::Ok) cursor.page = std::min(restore.page, pages.pageCount() - 1);
    return status;
  }
#if FOLIO_DAILY
  struct Heading {
    const fb::TocEntry* entry;
    uint32_t spine;
  };

 private:
  HalMemory::PsramBuffer headings;
  int headingCount = 0;
  bool indexed = false;
  uint32_t targetPage(Heading h) const {
    const char* anchor = h.entry ? h.entry->fragment : nullptr;
    uint32_t here = 0;
    if (anchor && *anchor && pages.charForAnchor(fb::ZipCatalog::hashPath(anchor), &here))
      return std::min(count() - 1, pages.pageForChar(here));
    return 0;
  }

 public:
  bool epub() const { return !plain; }
  void indexHeadings() {
    if (indexed || plain) return;
    indexed = true;
    if (!book.tocCount()) return;
    headings = HalMemory::allocatePsram(book.tocCount() * sizeof(Heading));
    if (!headings) return;
    for (size_t j = 0; j < book.tocCount(); j++) {
      const auto* toc = book.tocEntry(j);
      if (!toc || !toc->href || !*toc->href) continue;
      for (uint32_t i = 0; i < chapters(); i++) {
        auto* chapter = book.spineItem(i);
        if (chapter && chapter->href && !strcmp(toc->href, chapter->href)) {
          reinterpret_cast<Heading*>(headings.get())[headingCount++] = {toc, i};
          break;
        }
      }
    }
  }
  int sections() const { return headingCount ? headingCount : int(chapters()); }
  Heading heading(int i) const {
    if (i < 0 || i >= sections()) return {nullptr, chapters()};
    return headingCount ? reinterpret_cast<const Heading*>(headings.get())[i] : Heading{nullptr, uint32_t(i)};
  }
  int currentSection() const {
    int current = 0;
    for (int i = 0; i < sections(); ++i) {
      auto h = heading(i);
      if (h.spine < cursor.spine || (h.spine == cursor.spine && targetPage(h) <= cursor.page)) current = i;
    }
    return current;
  }
  bool jump(int i) {
    if (plain || i < 0 || i >= sections() || !loaded) return false;
    auto h = heading(i);
    Location prior = cursor;
    if (h.spine != cursor.spine && paginate(h.spine, cursor.size) != Status::Ok) {
      if (paginate(prior.spine, prior.size) == Status::Ok) cursor = prior;
      return false;
    }
    cursor.page = targetPage(h);
    return true;
  }
  template <class Art, class File>
  void prepareCover(Art& art, const char* path, File& file) {
    if (!plain) art.load(path, &file, &book, &scratch);
  }
#endif
  uint32_t chapters() const { return plain ? 1 : book.spineCount(); }
  uint32_t count() const { return loaded ? pages.pageCount() : 0; }
  const Location& position() const { return cursor; }
  const char* author() const { return plain ? "" : book.metadata().author; }
  const char* title() const { return plain ? "" : book.metadata().title; }
  size_t peakWork() const { return scratch.highWater(); }
  size_t cacheBytes() const { return cache.used(); }
  Status turn(int dir) {
    if (!loaded || (dir != -1 && dir != 1)) return Status::NotFound;
    if (dir > 0 && cursor.page + 1 < count()) {
      ++cursor.page;
      return Status::Ok;
    }
    if (dir < 0 && cursor.page) {
      --cursor.page;
      return Status::Ok;
    }
    if ((dir < 0 && !cursor.spine) || (dir > 0 && cursor.spine + 1 >= chapters())) return Status::Ok;
    auto status = paginate(cursor.spine + dir, cursor.size);
    if (status == Status::Ok && dir < 0) cursor.page = count() - 1;
    return status;
  }
  uint32_t anchor() const { return loaded ? pages.charStart(cursor.page) : 0; }
  uint32_t nextAnchor() const {
    return !loaded ? 0 : cursor.page + 1 < count() ? pages.charStart(cursor.page + 1) : pages.totalChars();
  }
  void seekChar(uint32_t here) {
    if (loaded) cursor.page = std::min(count() - 1, pages.pageForChar(here));
  }
  void spacing(int pct) { layout.lineSpacingPct = pct; }
  Status format(fb::FontChain& font, int size, int pct) {
    auto here = anchor();
    layout.font = &font;
    spacing(pct);
    auto status = paginate(cursor.spine, size);
    if (status == Status::Ok) seekChar(here);
    return status;
  }
  Status resize() {
    if (!loaded) return Status::NotFound;
    const auto anchor = pages.charStart(cursor.page);
    auto status = paginate(cursor.spine, cursor.size < 25 ? 25 : cursor.size < 30 ? 30 : 20);
    if (status == Status::Ok) cursor.page = std::min(count() - 1, pages.pageForChar(anchor));
    return status;
  }
  Status draw(fb::FrameTarget frame, fb::FontChain& fonts) {
    if (!loaded) return Status::NotFound;
    fb::Page page{};
    scratch.reset();
    auto status = pages.readPage(cursor.page, scratch, &page);
    if (status != Status::Ok) return status;
    return fb::PageRenderer::render(page, fonts, source, book.zip(), scratch, frame);
  }
};
}  // namespace core
