#pragma once
#include "BookFile.h"
#if FOLIO_DAILY
#include "BookCover.h"
#include "CardSnapshot.h"
#include "BookOrder.h"
#include "BookView.h"
#include "ReadingState.h"
#endif
#include "Records.h"
#include <optional>
#include <strings.h>

namespace core {
class Library {
#if FOLIO_DAILY
  unsigned changes = 0;
  Location resumedPage;
  uint32_t resumedOffset = 0;
  mutable BookCover cover;
  BookOrder order;
  BookView view;
#endif
  HalMemory::PsramBuffer entries;
  int capacity = 0;
  struct Entry {
    char path[192];
#if FOLIO_DAILY
    uint32_t opened;
#endif
    char label[80];
    const char* name() const { return label[0] ? label : strrchr(path, '/') + 1; }
    void init(const char* p) {
      strcpy(path, p);
#if FOLIO_DAILY
      opened = 0;
#endif
      label[0] = 0;
      // Keep the hash in the saved path for collisions and out of the reading UI.
      const char* title = strrchr(path, '/') + 1;
      size_t len = strlen(title);
      if (strncmp(path, "/Books/", 7) || len <= 20 || len - 20 >= sizeof(label)) return;
      const char* suffix = title + len - 20;
      if (!strncmp(suffix, " - ", 3) && strspn(suffix + 3, "0123456789abcdef") == 12 &&
          !strcmp(suffix + 15, ".epub")) {
        memcpy(label, title, len - 20);
        label[len - 20] = 0;
      }
    }
  };
  Entry* books = nullptr;
  struct Cursor {
    uint32_t spine, offset;
  };
  folio::Record<Cursor> anchor;
  fb::FontChain* custom = nullptr;
  int leading = 118;
  uint32_t signatureId = 0;

  int total = 0, selected = 0;
  std::optional<Reader> reader;
  BookFile file;
  folio::Record<Location> record;
  const char* notice = nullptr;
  bool limited = false;
  void fail(const char* msg) {
    notice = msg;
    reader.reset();
    file.close();
  }

 public:
#if FOLIO_DAILY
  unsigned version() const { return changes; }
  // Reuse the reader's records. A truncated/mismatched pair must never
  // become a plausible page-one update on a different Classic.
  struct BookMarkers {
    folio::Record<Location> location;
    folio::Record<Cursor> position;
    Location prior;
    Cursor saved{};
    bool load(const char* id, uint32_t sig, ReadingPlace& place) {
      char tag[36];
      snprintf(tag, sizeof(tag), "at_%s", id);
      bool have = location.load(id, sig, prior);
      bool here = position.load(tag, sig, saved);
      if (location.failed() || position.failed() || have != here) return false;
      if (!have) {
        place = {};
        return true;
      }
      if (prior.spine != saved.spine || prior.spine >= 65535 || prior.page >= 65535) return false;
      place = {uint16_t(prior.spine + 1), uint16_t(prior.page + 1), saved.offset};
      return true;
    }
    bool apply(ReadingPlace place) {
      if (!place.section || !place.page) return false;
      const Location next{unsigned(place.section - 1), unsigned(place.page - 1), prior.size};
      if (!location.save(next)) return false;
      if (position.save({next.spine, place.anchor})) return true;
      location.save(prior);
      return false;
    }
  };
  bool listView() const { return view.listView(); }
  bool toggleView() { return view.toggleView(); }
  void beginOrder(int last) {
    view.begin();
    order.begin(books, total, last);
    openShelf();
  }
  int chapterMenu() {
    reader->indexHeadings();
    return reader->currentSection();
  }
  bool jump(int i) { return reader && reader->jump(i); }
  void openShelf() {
    order.resetView();
    order.rebuild(books, total, selected, true);
  }
  void browse() { order.rebuild(books, total, selected); }
  bool incomplete() const { return limited; }
  uint32_t openedRank(int slot) const { return books[slot].opened; }
  bool loadNextCover() { return !reader && view.prepare(); }
  void browseKey(Key k, fb::FontChain& fonts) {
    if (k == Key::Open) {
      if (order.count) key(k, fonts);
    } else {
      notice = nullptr;
      order.navigate(books, total, selected, k);
    }
  }
  bool drawCover(Canvas& c, int i, int x, int y) const {
    return i >= 0 && i < total && cover.draw(c, books[i].path, x, y);
  }
#endif
  const Reader* current() const { return reader ? &*reader : nullptr; }
  uint32_t id() const { return signatureId; }
  void style(fb::FontChain* font, int spacing) {
    custom = font;
    leading = spacing;
  }
  bool reflow(fb::FontChain& fallback, int size) {
    if (!reader) return false;
    auto before = reader->position();
    const bool ok = reader->format(custom ? *custom : fallback, size, leading) == Status::Ok;
    if (!ok && reader->format(fallback, before.size, 118) != Status::Ok) {
      fail("Could not reflow this book.");
      return false;
    }
#if FOLIO_DAILY
    // An imported position can sit halfway through a page. Changing fonts
    // must not turn the old page boundary into a new position on other devices.
    if (before == resumedPage) {
      reader->seekChar(resumedOffset);
      resumedPage = reader->position();
    }
#endif
    return ok;
  }
#if FOLIO_DAILY
  static void clearDelivery(const char* path) {
    const size_t n = strlen(path);
    if (n < 28 || strncmp(path, "/Books/", 7)) return;
    const char* end = path + n - 20;
    if (strncmp(end, " - ", 3) || strspn(end + 3, "0123456789abcdef") != 12 || strcmp(end + 15, ".epub")) return;
    char name[64];
    snprintf(name, sizeof(name), "/Folio/managed-%.12s.bin", end + 3);
    if (Storage.exists(name)) CardSnapshot{nullptr, name, nullptr, 0}.removeStage();
  }
#endif
  bool erase(int i) {
    if (reader || i < 0 || i >= total) return false;
#if FOLIO_DAILY
    clearDelivery(books[i].path);
#endif
#ifdef ARDUINO
    if (!SdMan.remove(books[i].path)) return false;
#else
    std::error_code ec;
    if (!std::filesystem::remove(Storage.mount + books[i].path, ec)) return false;
#endif
#if FOLIO_DAILY
    ++changes;
    BookCover::forget(books[i].path);
    cover.reset();
    view.clear();
    order.forget(books, total, i);
#endif
    for (int n = i + 1; n < total; n++) books[n - 1] = books[n];
    --total;
    selected = std::clamp(selected, 0, std::max(total - 1, 0));
#if FOLIO_DAILY
    browse();
#endif
    return true;
  }
  int count() const { return total; }
  const char* error() const { return notice; }
  const char* name(int i) const { return books[i].name(); }
  const char* path(int i) const { return books[i].path; }
  int selection() const { return selected; }
  void select(int i) {
    if (i >= 0 && i < total) selected = i;
  }
  void add(const char* path) {
    const char* name = strrchr(path, '/');
    if (!name || name[1] == '.') return;
    const char* ext = strrchr(name, '.');
    if (!ext || (strcasecmp(ext, ".epub") && strcasecmp(ext, ".txt"))) return;
    for (int i = 0; i < total; i++)
      if (!strcasecmp(books[i].path, path)) return;
    if (total == capacity) {
      auto newData = HalMemory::allocatePsram(sizeof(Entry) * (capacity + 32));
      if (!newData) {
        limited = true;
        return;
      }
      if (total) memcpy(newData.get(), books, sizeof(Entry) * total);
      entries = std::move(newData);
      books = reinterpret_cast<Entry*>(entries.get());
      capacity += 32;
    }
    if (strlen(path) >= sizeof(books[0].path)) {
      limited = true;
      return;
    }
#if FOLIO_DAILY
    ++changes;
#endif
    books[total++].init(path);
  }
  void sort() {
    if (total < 2) return;
    std::sort(books, books + total,
              [](const Entry& a, const Entry& b) { return strcasecmp(a.name(), b.name()) < 0; });
  }
  void close() {
#if FOLIO_DAILY
    if (reader) ++changes;
#endif
    if (reader) {
      auto at = reader->position();
      auto offset = reader->anchor();
#if FOLIO_DAILY
      if (resumedPage == at) offset = resumedOffset;
#endif
      if (!record.save(at) || !anchor.save({at.spine, offset})) notice = "Could not save your place";
    }
    reader.reset();
    file.close();
  }
  void key(Key k, fb::FontChain& fonts) {
    notice = nullptr;
    if (reader) {
      if (k == Key::Back) {
        close();
        return;
      }
      if ((k == Key::Open ? reader->resize() : reader->turn(direction(k))) != Status::Ok)
        fail("Page unavailable. Try a smaller book.");
    } else if (total && k == Key::Open) {
      const auto path = books[selected].path;
      char id[30];
      uint32_t signature;
      if (!file.open(path) || !file.identity(path, id, signature)) {
        fail("Cannot read this file");
        return;
      }
      Location loc;
      if (!record.load(id, signature, loc)) loc = {};
      signatureId = signature;
      folio::Fingerprint hash;
      hash.write((const uint8_t*)path, strlen(path));
      signatureId ^= hash.code;
      Cursor here{};
      char tag[36];
      snprintf(tag, sizeof(tag), "at_%s", id);
      bool hasAnchor = anchor.load(tag, signature, here) && here.spine == loc.spine;
      reader.emplace(file, custom ? *custom : fonts, !strcasecmp(strrchr(path, '.'), ".txt"));
      reader->spacing(leading);
      if (reader->open(loc) != Status::Ok)
        fail("File unsupported or chapter too large");
      else {
        if (hasAnchor) reader->seekChar(here.offset);
#if FOLIO_DAILY
        resumedPage = reader->position();
        resumedOffset = hasAnchor ? here.offset : reader->anchor();
        if (!order.opened(books, total, selected)) notice = "Could not save recent books";
        reader->prepareCover(cover, path, file);
#endif
      }
    } else if (k != Key::Back)
      selected = move(selected, total, k);
  }
  void paint(Canvas& c, const DeviceInfo& info) {
    char line[96];
    if (reader) {
      if (reader->draw(c.frame, custom ? *custom : c.fonts) == Status::Ok) {
        auto loc = reader->position();
        snprintf(line, sizeof(line), "Ch %u/%u   ·   %u/%u", unsigned(loc.spine + 1),
                 unsigned(reader->chapters()), unsigned(loc.page + 1), unsigned(reader->count()));
        c.hints(c.modern && strcasecmp(strrchr(books[selected].path, '.'), ".txt") ? "Menu" : "Aa", "Close",
                "", "", line);
        return;
      }
      fail("Unable to render this page");
      c.clear();
    }
    info.status(c);
    pageTitle(c, c.modern ? "Books" : "My library");
    if (!total) {
      c.text(24, 224, 29, "Add an EPUB or TXT file", 432, 1, true);
      c.text(24, 288, 24, "Use Content > Books on Android or put an EPUB or TXT in /Books on the card.", 432,
             5);
    }
#if FOLIO_DAILY
    if (total) {
      c.text(24, 187, 24, order.label(), 264, 1, true);
      c.text(280, 186, 20, "Side keys · Filter", 180, 1, false, true);
      if (!order.count) {
        c.text(24, 325, 26, "No matching books", 432, 1, true, true);
        c.text(24, 377, 20, "Use a side key to change the filter.", 432, 2, false, true);
      } else {
        view.paint(c, order, books, limited);
      }
      if (notice)
        c.footer(notice);
      else
        c.hints(order.count ? "Open" : nullptr, "Back", order.count ? "Prev" : nullptr,
                order.count ? "Next" : nullptr);
      return;
    }
#endif
    int first = selected / 7 * 7;
    for (int i = first; i < std::min(total, first + 7); ++i)
      c.item(164 + (i - first) * 74, books[i].name(), selected == i);
    if (total) {
      snprintf(line, sizeof(line), "%d of %d%s", selected + 1, total,
               limited ? "   ·   Some files omitted" : "");
      c.text(24, 723, 20, line);
    }
    if (notice)
      c.footer(notice);
    else
      c.hints(total ? "Read" : nullptr, FOLIO_DAILY ? (c.modern ? "Read" : "Reading") : nullptr,
              total ? "Prev" : nullptr, total ? "Next" : nullptr);
  }
};
}  // namespace core
