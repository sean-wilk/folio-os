#pragma once
#include "BookShelf.h"

namespace core {
// Only manual, previously approved phone sessions reach this handler.
// K !B1 + SHA-256 (hex) + byte length and offset (network order) + title + data.
// A header-only probe resumes from the durable card length. One partial at a time.
class NearbyBook {
  static constexpr const char* Stage = "/Folio/nearby.part";
  static constexpr const char* Tag = "/Folio/nearby.id";
  char reply[20]{};
  static uint32_t number(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
  }
  const char* next(unsigned offset) {
    snprintf(reply, sizeof(reply), "b1:%u", offset);
    return reply;
  }
  static bool start(const BookJob& book) {
    HalFile f;
    return Storage.ensureDirectoryExists("/Folio") && f.open(Stage, true) && f.close() &&
           f.open(Tag, true) && f.write(book.digest, 64) == 64 && f.close();
  }

 public:
  const char* receive(const uint8_t* p, unsigned n, const Library& books) {
    if (!p || n < 77 || memcmp(p, "!B1", 3) || !p[75] || p[75] > 78 || n < 76u + p[75])
      return "invalid";
    BookJob book{};
    memcpy(book.digest, p + 3, 64);
    book.bytes = number(p + 67);
    memcpy(book.title, p + 76, p[75]);
    unsigned offset = number(p + 71), count = n - 76u - p[75];
    if (!book.valid(true) || strlen(book.title) != p[75] || offset > book.bytes || count > 16384 ||
        count > book.bytes - offset || (!count && offset))
      return "invalid";
    HalFile f;
    char tag[64];
    bool match = f.open(Tag, false) && !f.isDirectory() && f.fileSize64() == 64 &&
                 f.read(tag, 64) == 64 && !memcmp(tag, book.digest, 64) && f.close() &&
                 f.open(Stage, false) && !f.isDirectory() && f.fileSize64() <= book.bytes;
    unsigned stored = match ? unsigned(f.fileSize64()) : 0;
    if (!f.close()) return "card";
    if (!count) {
      int slot = BookShelf::find(books, book.digest);
      if (slot >= 0 && BookJob::verified(books.path(slot), book.digest, book.bytes)) return "book";
      char dest[144];
      book.destination(dest);
      if (Storage.exists(dest)) return BookJob::verified(dest, book.digest, book.bytes) ? "book" : "changed";
      if (!match && !start(book)) return "card";
    } else {
      if (!match || stored != offset) return "retry";
      if (!f.resume(Stage, stored) || f.write(p + n - count, count) != count || !f.close()) return "card";
      stored += count;
    }
    if (stored < book.bytes) return next(stored);
    // The same digest, EPUB parsing, destination and no-overwrite checks as Wi-Fi.
    if (!book.commit(Stage, true)) {
      if (!BookJob::verified(Stage, book.digest, book.bytes)) start(book);
      return "card";
    }
    return "book";
  }
};
}  // namespace core
