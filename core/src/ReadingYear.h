#pragma once
#include "CardSnapshot.h"
#include "Records.h"
#include "ReadingPeriod.h"

namespace core {
// A local high-water mark for each document. No titles, URLs or text are logged.
class ReadingYear {
  struct Entry {
    uint32_t identity, spine, end;
    uint8_t article, done;
    uint16_t pad;
  };
  struct Header {
    uint32_t version, words, articles, books, finishedArticles, finishedBooks, days, monthWords[12],
        dates[12], checksum;
  };
  // Keep the original header and document entries intact. Version 2 inserts a
  // fixed-size daily table between them, so turning pages never grows a log.
  struct DayTotals {
    uint32_t words;
    uint16_t articles, books, finishedArticles, finishedBooks;
  };
  struct Detail {
    uint32_t legacyDates[12];
    DayTotals day[366];
  };
  static constexpr unsigned MaxTitles = (1024 * 1024 - sizeof(Header)) / sizeof(Entry);
  static_assert(MaxTitles <= UINT16_MAX);
  Detail* detail = nullptr;
  HalMemory::PsramBuffer data;
  int year = 0;
  unsigned count = 0;
  Header* h = nullptr;
  Entry* rows = nullptr;
  char name[44]{}, temp[48]{};
  bool dirty = false;
  unsigned length() const { return sizeof(Header) + sizeof(Detail) + count * sizeof(Entry); }
  uint32_t check() const {
    folio::Fingerprint sum;
    sum.write(data.get(), offsetof(Header, checksum));
    if (h->version == 2) sum.write((const uint8_t*)detail, sizeof(Detail));
    sum.write((const uint8_t*)rows, count * sizeof(Entry));
    return sum.code;
  }
  bool allocate(unsigned n) {
    auto mem =
        HalMemory::allocatePsram(sizeof(Header) + sizeof(Detail) + sizeof(Entry) * ((n / 32 + 1) * 32));
    if (!mem) return false;
    if (data) memcpy(mem.get(), data.get(), length());
    data = std::move(mem);
    h = (Header*)data.get();
    detail = (Detail*)(h + 1);
    rows = (Entry*)(detail + 1);
    return true;
  }

 public:
  bool error = false;
  bool flush() {
    if (!dirty) return true;
    h->checksum = check();
    if (!Storage.ensureDirectoryExists("/Folio") || !CardSnapshot{name, temp, data.get(), length()}.publish())
      return !(error = true);
    dirty = error = false;
    return true;
  }
  bool load(int y) {
    if (y < 2020 || y > 2199) return false;
    if (y == year) return h != nullptr;
    if (!flush()) return false;
    year = y;
    count = 0;
    data.reset();
    h = nullptr;
    rows = nullptr;
    detail = nullptr;
    error = true;
    snprintf(name, sizeof(name), "/Folio/reading-%d.bin", y);
    snprintf(temp, sizeof(temp), "%s.tmp", name);
    if (!CardSnapshot::recover(name)) return false;
    HalFile f;
    Header header{};
    header.version = 2;
    if (Storage.exists(name)) {
      if (!f.open(name, false) || f.read((uint8_t*)&header, sizeof(header)) != int(sizeof(header)) ||
          (header.version != 1 && header.version != 2))
        return false;
      const uint64_t base = sizeof(Header) + (header.version == 2 ? sizeof(Detail) : 0);
      const auto bytes = f.fileSize64();
      if (bytes < base || (bytes - base) % sizeof(Entry) || (bytes - base) / sizeof(Entry) > MaxTitles)
        return false;
      count = (bytes - base) / sizeof(Entry);
      if (!allocate(count)) return false;
      *h = header;
      const unsigned entries = count * sizeof(Entry);
      if ((header.version == 2 && f.read((uint8_t*)detail, sizeof(Detail)) != int(sizeof(Detail))) ||
          (entries && f.read((uint8_t*)rows, entries) != int(entries)) || check() != h->checksum) {
        h = nullptr;
        return false;
      }
      if (header.version == 1) {
        // Preserve exact month totals and active dates. Per-day words and
        // completion dates cannot be inferred from the previous format.
        memset(detail, 0, sizeof(Detail));
        memcpy(detail->legacyDates, header.dates, sizeof(header.dates));
        h->version = 2;
      }
    } else {
      if (!allocate(0)) return false;
      *h = header;
      memset(detail, 0, sizeof(Detail));
    }
    error = false;
    return true;
  }
  void record(const DeviceInfo& now, bool article, uint32_t id, uint32_t spine, uint32_t from, uint32_t to,
              bool last, const char* articleText = nullptr) {
    if (!ReadingPeriod::valid(now) || to <= from || !load(now.year)) return;
    const int dayIndex = ReadingPeriod::index(now);
    unsigned i = 0;
    for (; i < count; ++i)
      if (rows[i].identity == id && rows[i].article == article) break;
    if (i == count) {
      if (count >= MaxTitles || (!(count % 32) && count && !allocate(count))) {
        error = true;
        return;
      }
      rows[count++] = {id, 0, 0, uint8_t(article), 0, 0};
      ++(article ? h->articles : h->books);
      auto& day = detail->day[dayIndex];
      ++(article ? day.articles : day.books);
    }
    auto& r = rows[i];
    if (spine < r.spine || (spine == r.spine && to <= r.end)) return;
    if (spine == r.spine) from = std::max(from, r.end);
    r.spine = spine;
    r.end = to;
    unsigned add = 0;
    if (articleText) {
      for (uint32_t p = from; p < to; ++p)
        if (!isspace((unsigned char)articleText[p]) && (!p || isspace((unsigned char)articleText[p - 1])))
          ++add;
    } else
      add = (to + 3) / 6 - (from + 3) / 6;
    auto& day = detail->day[dayIndex];
    day.words += add;
    h->words += add;
    h->monthWords[now.month - 1] += add;
    if (last && !r.done) {
      r.done = 1;
      ++(article ? h->finishedArticles : h->finishedBooks);
      ++(article ? day.finishedArticles : day.finishedBooks);
    }
    auto& dates = h->dates[now.month - 1];
    const uint32_t bit = 1u << (now.day - 1);
    if (!(dates & bit)) {
      dates |= bit;
      ++h->days;
    }
    dirty = true;
  }
  unsigned words() const { return h ? h->words : 0; }
  bool clear(int y) {
    if (y < 2020 || y > 2199 || (!flush() && year != y)) return false;
    char path[48];
    snprintf(path, sizeof(path), "/Folio/reading-%d.bin", y);
    if (!CardSnapshot::recover(path)) return false;
    CardSnapshot{path, path, nullptr, 0}.removeStage();
    if (Storage.exists(path)) return false;
    dirty = false;
    year = 0;
    return load(y);
  }
  struct Summary {
    uint32_t words = 0, books = 0, articles = 0, finishedBooks = 0, finishedArticles = 0, days = 0;
    uint32_t bars[31]{};
    int columns = 0;
    bool partial = false;
  };
  bool summarise(const ReadingPeriod& period, Summary& result) {
    result = {};
    auto d = period.focus;
    if (!ReadingPeriod::valid(d)) return false;
    if (period.range == ReadingPeriod::Year) {
      if (!load(d.year)) return false;
      result.words = h->words;
      result.books = h->books;
      result.articles = h->articles;
      result.finishedBooks = h->finishedBooks;
      result.finishedArticles = h->finishedArticles;
      result.days = h->days;
      result.columns = 12;
      memcpy(result.bars, h->monthWords, sizeof(h->monthWords));
      return true;
    }
    bool month = period.range == ReadingPeriod::Month;
    if (month)
      d.day = 1;
    else
      d = period.monday();
    result.columns = month ? ReadingPeriod::monthDays(d.year, d.month) : 7;
    for (int i = 0; i < result.columns; i++, d = ReadingPeriod::offset(d, 1)) {
      if (!ReadingPeriod::valid(d)) continue;
      if (!load(d.year)) return false;
      const auto mask = 1u << (d.day - 1);
      if (detail->legacyDates[d.month - 1] & mask) result.partial = true;
      if (h->dates[d.month - 1] & mask) ++result.days;
      const auto& day = detail->day[ReadingPeriod::index(d)];
      result.bars[i] = day.words;
      result.words += day.words;
      result.articles += day.articles;
      result.books += day.books;
      result.finishedBooks += day.finishedBooks;
      result.finishedArticles += day.finishedArticles;
    }
    if (month) result.words = h->monthWords[period.focus.month - 1];
    return true;
  }

  void paint(Canvas& c, const ReadingPeriod& period, bool paused) {
    using P = ReadingPeriod;
    const auto range = period.range;
    pageTitle(c, "Reading history");
    for (int i = 0; i < 3; ++i) {
      const int x = 24 + i * 144;
      c.text(x, 190, 24, P::tabs[i], 144, 1, i == range, true);
      if (i == range) c.box(x, 202, 144, 5);
    }
    c.rule(206);
    c.hints("Options", "Back", P::tabs[(range + 2) % 3], P::tabs[(range + 1) % 3]);
    Summary totals;
    if (!summarise(period, totals)) {
      c.text(24, 290, 23,
             !P::valid(period.focus) ? "Set the clock to start tracking."
                                     : "Could not read history. Check the card.",
             432, 3);
      return;
    }
    char s[96];
    period.label(s, sizeof(s));
    c.text(24, 249, 22, s, paused ? 335 : 432, 1, true);
    if (paused) c.text(364, 249, 18, "PAUSED", 92, 1, true, true);
    char digits[16];
    snprintf(digits, sizeof(digits), "%lu", (unsigned long)totals.words);
    int k = 0;
    for (int i = 0, n = strlen(digits); i < n; i++) {
      if (i && (n - i) % 3 == 0) s[k++] = ',';
      s[k++] = digits[i];
    }
    s[k] = 0;
    c.text(24, 321, k > 10 ? 44 : 57, s, 432, 1, true);
    c.text(24, 356, 21,
           totals.partial && range == P::Week ? "estimated words since update" : "estimated words read");

    const char* days[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    uint32_t peak = 1;
    for (auto words : totals.bars) peak = std::max(peak, words);
    const int width = 432 / totals.columns;
    const int start = (480 - width * totals.columns) / 2;
    for (int i = 0; i < totals.columns; ++i) {
      int center = start + width * i + width / 2;
      int half = width / 3;
      int height = totals.bars[i] ? std::max(4, int(92ull * totals.bars[i] / peak)) : 1;
      c.box(center - half, 473 - height, half * 2, height);
      if (range == P::Year)
        snprintf(s, sizeof(s), "%.1s", P::months[i]);
      else if (range == P::Week)
        snprintf(s, sizeof(s), "%s", days[i]);
      else if (i == 0 || (i + 1) % 7 == 0)
        snprintf(s, sizeof(s), "%d", i + 1);
      else
        continue;
      c.text(center - 26, 500, 17, s, 52, 1, false, true);
    }
    snprintf(s, sizeof(s), "%u reading day%s", unsigned(totals.days), totals.days == 1 ? "" : "s");
    c.text(24, 551, 24, s);
    snprintf(s, sizeof(s), "%u book%s started   ·   %u finished", unsigned(totals.books),
             totals.books == 1 ? "" : "s", unsigned(totals.finishedBooks));
    c.text(24, 597, 23, s);
    snprintf(s, sizeof(s), "%u article%s started   ·   %u finished", unsigned(totals.articles),
             totals.articles == 1 ? "" : "s", unsigned(totals.finishedArticles));
    c.text(24, 643, 23, s);
    c.rule(668);
    c.text(24, 698, 18, "Use the side keys for earlier or later dates.", 432);
    if (totals.partial) c.text(24, 727, 17, "Daily bars and title counts start at the update.", 432);
  }
};
}  // namespace core
