#pragma once
#include "CardSnapshot.h"
#include <climits>
#include <new>

namespace core {
// An SD catalogue separate from the eight legacy share slots. Only metadata
// is resident. The title and saved position never require parsing old bodies.
// There is no user-facing item quota. A failed allocation leaves the old
// catalogue and its files in place.
class StoryIndex {
 public:
  static constexpr int Legacy = 8;
  struct Item {
    int64_t at;
    int32_t slot;
    uint32_t signature;
    int32_t minutes;
    uint16_t page;
    uint8_t picture;
    char title[145], author[145], source[145];
    static bool publisher(const char* host) {
      if (!strchr(host, '.') || strlen(host) > 48) return false;
      const char* letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
      for (;;) {
        auto length = strspn(host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-");
        if (!length || *host == '-' || host[length - 1] == '-') return false;
        if (!host[length]) {
          if (length < 2 || length != strspn(host, letters)) return false;
          for (auto suffix : {"local", "localhost", "internal", "invalid", "home", "lan", "test", "onion", "arpa"})
            if (!strcasecmp(host, suffix)) return false;
          return true;
        }
        if (host[length] != '.') return false;
        host += length + 1;
      }
    }
    // Older clients combine the credit in one byline. Only split a plain hostname,
    // preserving the saved article bytes and the reading position key.
    void splitCredit() {
      if (*source || !*author) return;
      const char* sep = strstr(author, " · ");
      const char* host = sep ? sep + strlen(" · ") : author;
      if (!publisher(host)) return;
      strcpy(source, host);
      author[sep ? sep - author : 0] = 0;
    }
    bool attributed() const { return *author || *source; }
    void credit(char (&out)[308]) const {
      snprintf(out, sizeof(out), "%s%s%s%s", *author ? "By " : "", author,
               *author && *source ? "   ·   " : "", source);
    }
  };

 private:
  struct Header {
    uint32_t format, check;
  };
  static constexpr uint32_t Format = 0x46534132;
  static constexpr const char* File = "/Folio/articles.idx";
  HalMemory::PsramBuffer data;
  unsigned length() const { return sizeof(Header) + sizeof(Item) * count; }
  uint32_t checksum() const {
    folio::Fingerprint sum;
    sum.write(reinterpret_cast<const uint8_t*>(rows), sizeof(Item) * count);
    return sum.code;
  }

 public:
  int count = 0;
  Item* rows = nullptr;
  int* visible = nullptr;
  bool load(bool includeStories = true) {
    HalFile f;
    uint64_t size = 0;
    count = 0;
    rows = nullptr;
    visible = nullptr;
    data.reset();
    if (includeStories) {
      if (!CardSnapshot::recover(File)) return false;
      if (Storage.exists(File)) {
        if (!f.open(File, false) || f.isDirectory()) return false;
        size = f.fileSize64();
        if (size < sizeof(Header) || size > INT_MAX || (size - sizeof(Header)) % sizeof(Item)) return false;
        count = (size - sizeof(Header)) / sizeof(Item);
      }
    }
    const unsigned capacity = count + Legacy;
    data = HalMemory::allocatePsram(sizeof(Header) + capacity * (sizeof(Item) + sizeof(int)));
    if (!data) return false;
    new (data.get()) Header{Format, 0};
    rows = reinterpret_cast<Item*>(data.get() + sizeof(Header));
    for (unsigned i = 0; i < capacity; i++) new (rows + i) Item{};
    visible = reinterpret_cast<int*>(rows + capacity);
    if (!size) return true;
    if (f.read(data.get(), size) != int(size) || !f.close()) return false;
    const auto& h = *reinterpret_cast<Header*>(data.get());
    if (h.format != Format || h.check != checksum()) return false;
    for (int i = 0; i < count; i++) {
      auto& r = rows[i];
      if (r.picture || r.slot < Legacy || r.at <= 0 || r.title[144] || r.author[144] || r.source[144] ||
          !r.title[0] || r.minutes < 1)
        return false;
    }
    return true;
  }
  static void path(char* out, int slot) {
    snprintf(out, 32, slot < Legacy ? "/Folio/inbox-%d.json" : "/Folio/a-%d.json", slot);
  }
  bool publish() {
    reinterpret_cast<Header*>(data.get())->check = checksum();
    return CardSnapshot{File, "/Folio/articles.idx.tmp", data.get(), length()}.publish();
  }
  bool update(const Item& item, bool remove) {
    if (!load()) return false;
    for (int i = 0; i < count; i++) {
      if (rows[i].slot != item.slot || rows[i].signature != item.signature) continue;
      if (remove)
        rows[i] = rows[--count];
      else
        rows[i].page = item.page;
      return publish();
    }
    return false;
  }
  const char* add(Item& item, const uint8_t* bytes, unsigned n) {
    if (!load()) return "card";
    int slot = Legacy;
    char name[32], stage[40];
    for (int i = 0; i < count; i++) {
      const auto& r = rows[i];
      if (r.signature == item.signature && !strcmp(r.title, item.title)) {
        path(name, r.slot);
        if (!CardSnapshot::recover(name)) return "card";
        if (CardSnapshot{name, nullptr, bytes, n}.matches(name)) {
          item.slot = r.slot;
          return "shared";
        }
      }
      if (r.slot == INT_MAX) return "card";
      slot = std::max<int>(slot, r.slot + 1);
    }
    path(name, slot);
    if (!CardSnapshot::recover(name)) return "card";
    snprintf(stage, sizeof(stage), "%s.tmp", name);
    CardSnapshot story{name, stage, bytes, n};
    // A power loss after the body but before the index can leave an orphan.
    if (!story.matches(name) && !story.publish()) return "card";
    item.slot = slot;
    rows[count++] = item;
    return publish() ? "shared" : "card";
  }
};
}  // namespace core
