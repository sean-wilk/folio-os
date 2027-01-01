#pragma once
#include "CardSnapshot.h"
#include "Chrome.h"
#include "SleepArt.h"
#include "ArticleArchive.h"
#include "ReadingState.h"
#include <memory>

namespace core {
// Long stories are independent of the rotating legacy clip and photo slots.
class Inbox {
 public:
  enum class List { All, Articles, Photos };
  using Item = StoryIndex::Item;

 private:
  static constexpr int Limit = StoryIndex::Legacy;
  StoryIndex catalogue;
  Item* items = nullptr;
  int* visible = nullptr;
  int shown = 0;
  bool removing = false;
  List list = List::All;
  bool direct = false, archivedNotice = false;
  // Cache metadata, never the article bodies. The foreground
  // receiver bumps the generation only after publishing a complete file.
  static inline unsigned generation = 0;
  static inline unsigned edits = 0;
  unsigned scanned = ~0u;
  struct Places {
    struct Place {
      uint32_t signature = 0;
      uint16_t page = 0;
    } slots[Limit];
    int last = -1;
  } places;
  folio::Record<Places> record;
  bool saveFailed = false;
  const Item& selected() const { return items[visible[row]]; }
  int count = 0, row = 0, archived = 0;
  bool damaged = false;
  std::unique_ptr<folio::Packet> current;
  // Only an open long story owns the joined text and its page index.
  HalMemory::PsramBuffer joined;
  HalMemory::PsramBuffer thumbnail;
  int cachedSlot = -1;
  uint32_t cachedSignature = 0;
  HalMemory::PsramBuffer index;
  static constexpr unsigned PageLimit = 4096;
  const char** starts() { return reinterpret_cast<const char**>(index.get()); }
  static constexpr unsigned MaxFile = 262144;
  static bool story(folio::Value v) { return folio::same(folio::str(v["format"]), "folio.clip/2"); }
  static bool load(const char* name, std::unique_ptr<folio::Packet>& doc, const uint32_t* expected = nullptr) {
    HalFile f;
    if (!Storage.openFileForRead("FOL", name, f) || f.isDirectory()) return false;
    auto n = f.fileSize64();
    if (!n || n > MaxFile) return false;
    auto bytes = HalMemory::allocatePsram(n);
    if (!bytes || f.read(bytes.get(), n) != int(n) || !f.close()) return false;
    if (expected) {
      folio::Fingerprint check;
      check.write(bytes.get(), n);
      if (check.code != *expected) return false;
    }
    doc = std::make_unique<folio::Packet>(n > 32768);
    return doc->parse((const char*)bytes.get(), n) && valid(doc->root()) && (n <= 32768 || story(doc->root()));
  }
  static bool join(folio::Value v, HalMemory::PsramBuffer& buffer) {
    size_t n = 0;
    for (auto part : v["parts"].as<folio::Array>()) n += part.as<JsonString>().size();
    if (!n || n > MaxFile) return false;
    buffer = HalMemory::allocatePsram(n + 1);
    if (!buffer) return false;
    char* into = reinterpret_cast<char*>(buffer.get());
    for (auto part : v["parts"].as<folio::Array>()) {
      const auto s = part.as<JsonString>();
      memcpy(into, s.c_str(), s.size());
      into += s.size();
    }
    *into = 0;
    return true;
  }
  void closeArticle() {
    current.reset();
    joined.reset();
    index.reset();
  }
  int page = 0, pages = 1, px = 24, step = 32;
  bool hasBookmark = false;
  uint32_t resumedOffset = 0;
  fb::FontChain* custom = nullptr;
  folio::Record<uint32_t> mark;
  static int lines(int offset, bool cover, int px, int step) {
    return 1 + (711 - (offset + (cover ? 356 : 196) + px - 10)) / step;
  }
  void layout(fb::FontChain& font, uint32_t anchor, bool known) {
    auto v = current->root();
    pages = 1;
    page = 0;
    const int offset = selected().attributed() ? 32 : 0;
    const char* p = starts()[0] =
        joined ? reinterpret_cast<const char*>(joined.get()) : folio::str(v["text"]);
    int remaining = lines(offset, !v["cover"].isNull(), px, step);
    while (*p) {
      if (!remaining) {
        if (pages == PageLimit) {
          closeArticle();
          damaged = true;
          return;
        }
        remaining = lines(offset, false, px, step);
        if (known && size_t(p - starts()[0]) <= anchor) page = pages;
        starts()[pages++] = p;
      }
      --remaining;
      int indent = p > starts()[0] && p[-1] == '\n' ? 20 : 0;
      p = Canvas::fit(custom ? *custom : font, p, px, 432 - indent, 0, true).next;
    }
    if (!known) page = std::min(savedPage(selected()), pages - 1);
  }

  bool confirm = false;
  const char* outcome = nullptr;
  static void path(char* out, int slot) { StoryIndex::path(out, slot); }
  static bool valid(folio::Value v) {
    if (story(v) && !v["cover"].isNull()) {
      auto cover = v["cover"].as<JsonString>();
      if (!cover || cover.size() != 8640 || strspn(cover.c_str(), Picture::digits) != 8640) return false;
    }
    size_t fields = 4;
    if (story(v)) {
      if (!v["cover"].isNull()) ++fields;
      for (auto key : {"source", "author"}) {
        if (v[key].isNull()) continue;
        if (!folio::line(v[key], 48)) return false;
        ++fields;
      }
    }
    if (v.size() != fields || !folio::line(v["title"], 48) || !v["at"].is<int64_t>() ||
        v["at"].as<int64_t>() <= 0)
      return false;
    if (story(v)) {
      auto parts = v["parts"].as<folio::Array>();
      if (parts.isNull() || parts.size() < 1 || parts.size() > 96) return false;
      size_t units = 0, breaks = 0;
      for (auto part : parts) {
        if (!folio::line(part, 2048, false, true)) return false;
        auto s = part.as<JsonString>();
        for (size_t i = 0; i < s.size(); i++) {
          uint8_t c = s.c_str()[i];
          if (c == '\n' && ++breaks > 32000) return false;
          if ((c & 0xc0) != 0x80) units += c >= 0xf0 ? 2 : 1;
        }
      }
      return units <= 192000;
    }
    if (!folio::same(folio::str(v["format"]), "folio.clip/1")) return false;
    if (!v["text"].isNull()) return folio::line(v["text"], 24000);
    return Picture::valid(v["pixels"].as<JsonString>());
  }
  void scan(folio::Value candidate = {}) {
    scanned = generation;
    archived = count = row = 0;
    damaged = false;
    if (!catalogue.load(candidate.isNull())) {
      damaged = true;
      return;
    }
    items = catalogue.rows;
    visible = catalogue.visible;
    count = catalogue.count;
    for (int i = 0; i < Limit; i++) {
      char name[32];
      path(name, i);
      if (!CardSnapshot::recover(name)) {
        damaged = true;
        continue;
      }
      if (!Storage.exists(name)) continue;
      std::unique_ptr<folio::Packet> packet;
      if (!load(name, packet)) {
        damaged = true;
        continue;
      }
      auto v = packet->root();
      if (!candidate.isNull() && candidate["title"] == v["title"] && candidate["format"] == v["format"] &&
          candidate["text"] == v["text"] && candidate["pixels"] == v["pixels"] &&
          candidate["parts"] == v["parts"])
        duplicate = true;
      auto& item = items[count++];
      item.slot = i;
      item.at = v["at"].as<int64_t>();
      item.picture = !v["pixels"].isNull();
      snprintf(item.title, sizeof(item.title), "%s", folio::str(v["title"]));
      if (!item.picture && candidate.isNull()) {
        HalMemory::PsramBuffer full;
        if (story(v) && !join(v, full)) {
          --count;
          damaged = true;
          continue;
        }
        const char* text = full ? reinterpret_cast<const char*>(full.get()) : folio::str(v["text"]);
        int words = 0;
        for (const char* p = text; *p; ++p)
          if (*p != ' ' && (p == text || p[-1] == ' ')) ++words;
        item.minutes = std::max(1, (words + 199) / 200);
        folio::Fingerprint sum;
        sum.write(reinterpret_cast<const uint8_t*>(text), strlen(text));
        sum.write(reinterpret_cast<const uint8_t*>(item.title), strlen(item.title));
        item.signature = sum.code;
      }
    }
    if (candidate.isNull()) {
      if (!ArticleArchive::separate(items, count, archived)) damaged = true;
      for (int i = 0; i < count; ++i) items[i].splitCredit();
    }
    auto newest = [](const Item& a, const Item& b) { return a.at != b.at ? a.at > b.at : a.slot > b.slot; };
    std::sort(items, items + count, newest);
    std::sort(items + count, items + count + archived, newest);
  }
  bool duplicate = false;
  void read(fb::FontChain& font) {
    char name[32];
    path(name, selected().slot);
    std::unique_ptr<folio::Packet> doc;
    if (!load(name, doc)) {
      damaged = true;
      return;
    }
    outcome = nullptr;
    removing = confirm = false;
    current = std::move(doc);
    page = 0;
    pages = 1;
    auto v = current->root();
    if (!v["pixels"].isNull()) return;
    index = HalMemory::allocatePsram(PageLimit * sizeof(const char*));
    if (!index || (story(v) && !join(v, joined))) {
      closeArticle();
      damaged = true;
      return;
    }
    uint32_t anchor = 0;
    char id[35];
    snprintf(id, sizeof(id), "story_%08lx", (unsigned long)selected().signature);
    bool known = mark.load(id, selected().signature, anchor);
    layout(font, anchor, known);
    hasBookmark = known;
    resumedOffset = anchor;
  }

 public:
  void style(fb::FontChain* f, int size, int leading) {
    custom = f;
    px = size;
    step = (px * leading + 50) / 100 + 4;
  }
  bool proseOpen() const { return current && !selected().picture && !removing; }
  uint32_t id() const { return selected().signature; }
  const char* content() { return starts()[0]; }
  uint32_t anchor() { return starts()[page] - starts()[0]; }
  uint32_t nextAnchor() { return page + 1 < pages ? starts()[page + 1] - starts()[0] : strlen(starts()[0]); }
  bool lastPage() const { return page + 1 == pages; }
  void reflow(fb::FontChain& font) {
    if (proseOpen()) layout(font, anchor(), true);
  }
  int listed() const { return shown; }
  bool complete() const { return !damaged && !record.failed(); }
  static unsigned version() { return generation + edits; }
  // Inspect an indexed article only. Never send filenames, artwork, author,
  // source, or the raw body. Hash the same joined UTF-8 that layout receives.
  bool inspect(int i, HalMemory::PsramBuffer& text, unsigned& bytes) const {
    const auto& item = listedItem(i);
    char name[32];
    path(name, item.slot);
    std::unique_ptr<folio::Packet> doc;
    if (item.picture || !load(name, doc, item.slot >= Limit ? &item.signature : nullptr)) return false;
    auto v = doc->root();
    if (!v["pixels"].isNull() || v["at"].as<int64_t>() != item.at ||
        strcmp(folio::str(v["title"]), item.title))
      return false;
    if (story(v)) {
      if (!join(v, text)) return false;
      bytes = strlen((const char*)text.get());
    } else {
      auto s = v["text"].as<JsonString>();
      bytes = s.size();
      text = HalMemory::allocatePsram(bytes + 1);
      if (!text) return false;
      memcpy(text.get(), s.c_str(), bytes + 1);
    }
    if (item.slot < Limit) {
      folio::Fingerprint check;
      check.write(text.get(), bytes);
      check.write((const uint8_t*)item.title, strlen(item.title));
      if (check.code != item.signature) return false;
    }
    return bytes > 0;
  }
  bool place(int i, ReadingPlace& out, const ReadingPlace* set = nullptr) {
    auto& item = items[visible[i]];
    folio::Record<uint32_t> saved;
    char key[35];
    snprintf(key, sizeof(key), "story_%08lx", (unsigned long)item.signature);
    uint32_t offset = 0;
    const bool known = saved.load(key, item.signature, offset);
    const auto p = savedPage(item);
    if (saved.failed() || (!known && p) || p >= 65535) return false;
    out = known ? ReadingPlace{1, uint16_t(p + 1), offset} : ReadingPlace{};
    if (!set) return true;
    if (set->section != 1 || !saved.save(set->anchor)) return false;
    // A web bookmark has no page hint. The next open lays it out by byte.
    item.page = set->page ? set->page - 1 : 0;
    if (item.slot >= Limit) return StoryIndex{}.update(item, false);
    places.slots[item.slot] = {item.signature, item.page};
    return record.save(places);
  }
  void placesChanged() {
    ++generation;
    begin();
  }
  const Item& listedItem(int i) const { return items[visible[i]]; }
  bool articleList() const { return !current && list == List::Articles; }
  int archivedCount() const { return archived; }
  const Item& archivedItem(int i) const { return items[count + i]; }
  bool archiveCandidate(int i, int64_t utc) const {
    const auto& item = listedItem(i);
    return item.slot != places.last && ArticleArchive::older(item, utc);
  }
  bool updateArchive(int64_t utc, int expected) {
    if (!articleList() || !complete() || scanned != generation || (expected == 0 && !archived) ||
        !ArticleArchive::write(items, count, archived, utc, places.last, expected)) return false;
    ++generation;
    open(List::Articles);
    return complete();
  }
  bool erase(int i) {
    if (i < 0 || i >= shown || current || listedItem(i).picture) return false;
    auto item = listedItem(i);
    char name[32];
    path(name, item.slot);
    std::unique_ptr<folio::Packet> existing;
    if (!load(name, existing) || existing->root()["at"].as<int64_t>() != item.at ||
        strcmp(folio::str(existing->root()["title"]), item.title))
      return false;
    if (item.slot >= Limit && !StoryIndex{}.update(item, true)) return false;
    CardSnapshot{name, name, nullptr, 0}.removeStage();
    if (places.last == item.slot) bookOpened();
    ++generation;
    return !Storage.exists(name);
  }
  void begin() {
    if (!record.load("articles", 1, places)) places = {};
  }
  void refresh() {
    if (generation != scanned) scan();
  }
  // Reuse the actual article image on Read. Only decode the current
  // lead once, never during partial highlight updates.
  bool drawCover(Canvas& c, const Item& item) {
    if (item.slot < Limit) return false;
    if (cachedSlot != item.slot || cachedSignature != item.signature) {
      cachedSlot = item.slot;
      cachedSignature = item.signature;
      thumbnail.reset();
      char name[32];
      path(name, item.slot);
      std::unique_ptr<folio::Packet> doc;
      if (!load(name, doc)) return false;
      const auto cover = doc->root()["cover"].as<JsonString>();
      if (!cover) return false;
      thumbnail = HalMemory::allocatePsram(8640);
      if (thumbnail) memcpy(thumbnail.get(), cover.c_str(), 8640);
    }
    if (!thumbnail) return false;
    for (int y = 0; y < 126; ++y)
      for (int x = 0; x < 112; ++x) {
        const unsigned i = (y + 9) * 360 + x + 124;
        int bits = strchr(Picture::digits, thumbnail[i / 6]) - Picture::digits;
        if (bits & (32 >> (i % 6))) c.pixel(46 + x, 202 + y);
      }
    return true;
  }
  int size(bool photos) const {
    if (!count) return 0;
    return std::count_if(items, items + count, [photos](const Item& i) { return i.picture == photos; });
  }
  int savedPage(const Item& i) const {
    if (i.slot >= Limit) return i.page;
    const auto& entry = places.slots[i.slot];
    return !i.picture && entry.signature == i.signature ? entry.page : 0;
  }
  const Item* article(bool recent, const Item* skip = nullptr) const {
    for (int i = 0; i < count; ++i) {
      auto& item = items[i];
      if (item.picture || &item == skip) continue;
      if (!recent || (places.last == item.slot &&
                      (item.slot >= Limit || places.slots[item.slot].signature == item.signature)))
        return &item;
    }
    return nullptr;
  }
  void remember() {
    if (!current || selected().picture) return;
    ++edits;
    auto& item = items[visible[row]];
    // Preserve a precise web bookmark while the reader is still on its page.
    auto here = anchor();
    bool onBookmark = hasBookmark && resumedOffset >= here &&
                      (lastPage() ? resumedOffset <= nextAnchor() : resumedOffset < nextAnchor());
    bool anchored = mark.save(onBookmark ? resumedOffset : here);
    places.last = item.slot;
    if (item.slot >= Limit) {
      item.page = page;
      if (!StoryIndex{}.update(item, false)) {
        saveFailed = true;
        return;
      }
    } else
      places.slots[item.slot] = {item.signature, uint16_t(page)};
    saveFailed = !record.save(places) || !anchored;
  }
  void bookOpened() {
    if (places.last == -1) return;
    places.last = -1;
    saveFailed = !record.save(places);
  }
  bool reading() const { return current != nullptr; }
  int position() const { return page; }
  static const char* save(folio::Value v, const uint8_t* bytes, unsigned n, bool automatic = false,
                          bool* archivedCopy = nullptr) {
    if (automatic && !story(v) && (n > 4096 || v["text"].isNull())) return "invalid";
    if (n > (story(v) ? MaxFile : 32768)) return "invalid";
    if (!valid(v)) return "invalid";
    if (story(v)) {
      Item item{};
      item.at = v["at"].as<int64_t>();
      snprintf(item.source, sizeof(item.source), "%s", folio::str(v["source"]));
      snprintf(item.author, sizeof(item.author), "%s", folio::str(v["author"]));
      snprintf(item.title, sizeof(item.title), "%s", folio::str(v["title"]));
      folio::Fingerprint hash;
      hash.write(bytes, n);
      item.signature = hash.code;
      unsigned words = 0;
      bool space = true;
      for (auto part : v["parts"].as<folio::Array>()) {
        for (auto* p = part.as<JsonString>().c_str(); *p; p++) {
          if (space && *p != ' ' && *p != '\n') ++words;
          space = *p == ' ' || *p == '\n';
        }
      }
      item.minutes = std::max(1, int((words + 199) / 200));
      auto result = StoryIndex{}.add(item, bytes, n);
      if (!strcmp(result, "shared")) {
        ++generation;
        if (archivedCopy) {
          // A retry and an intentional resend arrive as the same delivery.
          // Acknowledge the durable copy without reversing a local archive.
          int size = 1, hidden = 0;
          *archivedCopy = ArticleArchive::separate(&item, size, hidden) && hidden;
        }
      }
      return result;
    }
    auto storage = std::make_unique<Inbox>();
    Inbox& box = *storage;
    box.scan(v);
    if (box.duplicate) return "shared";
    if (box.damaged) return "card";
    if (automatic && box.count == Limit) return "full";
    int slot = box.count == Limit ? box.items[Limit - 1].slot : 0;
    if (box.count < Limit) {
      bool used[Limit]{};
      for (int i = 0; i < box.count; i++) used[box.items[i].slot] = true;
      for (slot = 0; slot < Limit && used[slot]; ++slot) {
      }
    }
    char name[32], stage[40];
    path(name, slot);
    snprintf(stage, sizeof(stage), "%s.tmp", name);
    if (!CardSnapshot{name, stage, bytes, n}.publish()) return "card";
    ++generation;
    return "shared";
  }
  void open(List filter = List::All, bool archivedDelivery = false) {
    archivedNotice = archivedDelivery;
    closeArticle();
    list = filter;
    direct = false;
    if (list == List::All)
      scan();
    else
      refresh();
    shown = row = 0;
    for (int i = 0; i < count; ++i)
      if (list == List::All || items[i].picture == (list == List::Photos)) visible[shown++] = i;
  }
  void resume(int slot, fb::FontChain& fonts) {
    open(List::Articles);
    for (int i = 0; i < shown; ++i)
      if (items[visible[i]].slot == slot) {
        row = i;
        read(fonts);
        direct = reading();
        break;
      }
  }
  bool key(Key key, fb::FontChain& fonts, SleepArt& sleep) {
    if (removing) {
      if (key == Key::Back)
        removing = false;
      else if (key == Key::Open) {
        removing = false;
        const Item item = selected();
        char name[32];
        path(name, item.slot);
        // Re-check slot identity if another transfer finished during reading.
        if (item.slot < Limit) {
          std::unique_ptr<folio::Packet> existing;
          if (!load(name, existing) || existing->root()["at"].as<int64_t>() != item.at ||
              strcmp(folio::str(existing->root()["title"]), item.title)) {
            outcome = "This article changed. Reopen it first.";
            return true;
          }
        } else if (!StoryIndex{}.update(item, true)) {
          outcome = "Could not update the card.";
          return true;
        }
        CardSnapshot{name, name, nullptr, 0}.removeStage();
        bool failed = Storage.exists(name);
        if (places.last == item.slot) bookOpened();
        ++generation;
        bool exit = direct;
        open(list);
        damaged |= failed;
        return !exit || failed;
      }
      return true;
    }
    if (key == Key::Open && current && current->root()["pixels"].isNull()) {
      removing = true;
      return true;
    }
    if (confirm) {
      if (key == Key::Open) {
        outcome = sleep.setCover(current->root()["pixels"].as<JsonString>()) ? "Sleep picture saved."
                                                                             : "Save failed. Check the card.";
        confirm = false;
      } else if (key == Key::Back)
        confirm = false;
      return true;
    }
    if (key == Key::Open && current && !current->root()["pixels"].isNull()) {
      confirm = true;
      return true;
    }
    if (key == Key::Back) {
      if (!current) return false;
      remember();
      closeArticle();
      if (direct && !saveFailed) return false;
    } else if (current) {
      if (key != Key::Open) page = std::clamp(page + direction(key), 0, pages - 1);
    } else if (shown) {
      if (key == Key::Open)
        read(fonts);
      else
        row = move(row, shown, key);
    }
    return true;
  }
  void paint(Canvas& c) {
    const char* heading = list == List::All ? "Inbox" : list == List::Photos ? "Photos" : "Articles";
    if (!current) {
      pageTitle(c, heading);
      if (shown > 5) {
        char number[24];
        snprintf(number, sizeof(number), "%d / %d", row / 5 + 1, (shown + 4) / 5);
        c.text(356, 111, 20, number, 100, 1, true, true);
      }
      if (!shown) {
        c.text(24, 230, 28, list == List::Articles ? (archived ? "Articles archived" : "Save a story for later")
                                                         : "Share from your phone", 432,
               2, true);
        c.text(24, 320, 24,
               list == List::All
                   ? "Share text or an image from your phone."
                   : list == List::Articles && archived
                       ? "Use the side keys to restore archived articles."
                       : "Share a link to Folio on Android, or add it to your web library and send to Classic.",
               432, 7);
      }
      int first = row / 5 * 5;
      for (int i = first; i < std::min(shown, first + 5); ++i) {
        auto& item = items[visible[i]];
        int top = 175 + (i - first) * 101;
        char meta[52];
        if (list == List::Articles) {
          if (int saved = savedPage(item))
            snprintf(meta, sizeof(meta), "Page %d    ·    %d min read", saved + 1, item.minutes);
          else
            snprintf(meta, sizeof(meta), "%d min read", item.minutes);
        } else
          snprintf(meta, sizeof(meta), "%s", item.picture ? "IMAGE" : "ARTICLE");
        if (item.attributed()) {
          char credit[308];
          item.credit(credit);
          c.text(40, top + 31, 18, credit, 398);
        } else
          c.text(40, top + 31, 18, meta);
        c.text(40, top + 68, 24, item.title, 398, 1, true);
        if (row == i) {
          if (c.modern)
            c.outline(24, top, 432, 95);
          else
            c.rounded(24, top, 432, 95);
        }
      }
      c.text(24, 714, 18,
             damaged      ? "Could not read an item. Check the card."
             : saveFailed ? "Could not save your place. Check the card."
             : archivedNotice && archived ? "Already archived. Side keys to restore."
             : list == List::Articles ? "Side keys  ·  Manage articles"
                          : "Open an item to view it.");
      c.hints(shown ? "Open" : nullptr, list == List::All ? "Reading" : "Read", shown > 1 ? "Prev" : nullptr,
              shown > 1 ? "Next" : nullptr);
      return;
    }
    if (removing) {
      pageTitle(c, "Delete article?");
      c.text(24, 220, 28, selected().title, 432, 3, true);
      c.text(
          24, 380, 24,
          "Remove this article and its reading position from the Classic. Your phone copy stays in Library.",
          432, 6);
      c.hints("Delete", "Cancel", nullptr, nullptr);
      return;
    }
    if (confirm) {
      pageTitle(c, "Sleep picture");
      c.text(24, 222, 27, "Show this image while asleep?", 432, 3, true);
      c.text(24, 343, 24,
             "Anyone can see it. A separate copy stays on the card until you "
             "replace it. Change the sleep "
             "screen in Settings or About.",
             432, 9);
      c.hints("Use", "Cancel", nullptr, nullptr);
      return;
    }
    auto v = current->root();
    const auto& item = selected();
    const int offset = item.attributed() ? 32 : 0;
    auto& headingFont = c.prose ? *c.prose : c.fonts;
    const char* title = folio::str(v["title"]);
    bool wraps = offset && *Canvas::fit(headingFont, title, 28, 432, fb::StyleBold, false).next;
    c.text(24, wraps ? 94 : 112, 28, title, 432, 2, true, false, true);
    if (offset) {
      char credit[308];
      item.credit(credit);
      if (*item.author && *item.source && *Canvas::fit(c.fonts, credit, 18, 432, 0, false).next) {
        char by[150];
        snprintf(by, sizeof(by), "By %s", item.author);
        c.text(24, 156, 18, by);
        c.text(24, 180, 17, item.source, 432, 1, true);
      } else
        c.text(24, wraps ? 168 : 157, 18, credit);
    }
    c.rule(offset ? 190 : 166);
    if (v["pixels"].isNull()) {
      const char* p = starts()[page];
      auto& font = custom ? *custom : c.prose ? *c.prose : c.fonts;
      bool cover = page == 0 && !v["cover"].isNull();
      if (cover) Picture::draw(c, folio::str(v["cover"]), 60, offset ? 208 : 180, 1, 144);
      int y = offset + (cover ? 356 : 196) + px - 10;
      for (int l = 0; l < lines(offset, cover, px, step) && *p; l++, y += step) {
        int indent = p > starts()[0] && p[-1] == '\n' ? 20 : 0;
        auto line = Canvas::fit(font, p, px, 432 - indent, 0, true);
        c.run(font, 24 + indent, y, px, p, line.next);
        p = line.next;
      }
    } else {
      Picture::draw(c, folio::str(v["pixels"]), 60, 210);
      if (outcome) c.text(24, 726, 19, outcome, 432, 1, true, true);
      c.hints("Cover", heading, nullptr, nullptr);
      return;
    }
    char progress[20];
    snprintf(progress, sizeof(progress), "%d / %d", page + 1, pages);
    c.hints(c.modern ? "Aa / More" : "Delete", direct ? "Read" : heading, page ? "Prev" : nullptr,
            page + 1 < pages ? "Next" : nullptr);
    if (outcome)
      c.text(24, 728, 17, outcome, 432, 1, true, true);
    else if (pages > 1)
      c.text(24, 728, 17, progress, 432, 1, false, true);
  }
};
}  // namespace core
