#pragma once
#include "StoryIndex.h"
#include "WallClock.h"

namespace core {
// Keep the original catalogue, clips and bookmarks intact, including across a
// rollback. A missing or damaged sidecar must never hide a story.
class ArticleArchive {
  using Item = StoryIndex::Item;
  static constexpr const char* Path = "/Folio/article-archive.idx";
  struct Key {
    int64_t at;
    int32_t slot;
    uint32_t signature;
    bool operator<(const Key& other) const { return slot < other.slot; }
  };
  struct Header {
    uint32_t format;
    uint32_t check;
  };
  static constexpr uint32_t Format = 0x46415231;
  static uint32_t checksum(const Key* entries, unsigned n) {
    folio::Fingerprint sum;
    sum.write(reinterpret_cast<const uint8_t*>(entries), sizeof(Key) * n);
    return sum.code;
  }
  static Key key(const Item& item) { return {item.at, item.slot, item.signature}; }

 public:
  // The source sets at when saving, in Unix milliseconds. It can predate
  // delivery. Skip legacy rotating slots and implausible clocks entirely.
  static bool older(const Item& item, int64_t utc) {
    return item.slot >= StoryIndex::Legacy && !item.picture && WallClock::stamp(utc) &&
           WallClock::stamp(item.at / 1000) && item.at < (utc - 7 * 86400) * 1000;
  }
  // Move archived entries to the end only after checking the entire index.
  static bool separate(Item* items, int& count, int& archived) {
    archived = 0;
    if (!CardSnapshot::recover(Path)) return false;
    if (!Storage.exists(Path)) return true;
    HalFile file;
    if (!file.open(Path, false) || file.isDirectory()) return false;
    auto size = file.fileSize64();
    if (size < sizeof(Header) || size > INT_MAX || (size - sizeof(Header)) % sizeof(Key)) return false;
    auto data = HalMemory::allocatePsram(size);
    if (!data || file.read(data.get(), size) != int(size) || !file.close()) return false;
    const auto* h = reinterpret_cast<const Header*>(data.get());
    const auto* entries = reinterpret_cast<const Key*>(data.get() + sizeof(Header));
    unsigned total = (size - sizeof(Header)) / sizeof(Key);
    if (h->format != Format || h->check != checksum(entries, total)) return false;
    for (unsigned i = 0; i < total; ++i)
      if (entries[i].slot < StoryIndex::Legacy || (i && entries[i].slot <= entries[i - 1].slot)) return false;
    auto end = std::partition(items, items + count, [&](const Item& item) {
      auto* found = std::lower_bound(entries, entries + total, key(item));
      return found == entries + total || found->slot != item.slot || found->at != item.at ||
             found->signature != item.signature;
    });
    archived = items + count - end;
    count -= archived;
    return true;
  }
  static bool write(const Item* items, int count, int archived, int64_t utc, int keepSlot, int expected) {
    if (expected < 0 || expected > count) return false;
    // Restore writes an empty snapshot. Keep the last good snapshot until
    // the replacement has been checked and published.
    unsigned n = expected ? archived + expected : 0;
    unsigned size = sizeof(Header) + sizeof(Key) * n;
    auto data = HalMemory::allocatePsram(size);
    if (!data) return false;
    auto* entries = reinterpret_cast<Key*>(data.get() + sizeof(Header));
    if (expected) {
      unsigned used = 0;
      for (int i = 0; i < count + archived; ++i) {
        auto& item = items[i];
        if (i < count && (item.slot == keepSlot || !older(item, utc))) continue;
        if (used >= n) return false;
        entries[used++] = key(item);
      }
      if (used != n) return false;
      std::sort(entries, entries + n);
      for (unsigned i = 1; i < n; ++i)
        if (entries[i].slot == entries[i - 1].slot) return false;
    }
    new (data.get()) Header{Format, checksum(entries, n)};
    return CardSnapshot{Path, "/Folio/article-archive.idx.tmp", data.get(), size}.publish();
  }
};
}  // namespace core
