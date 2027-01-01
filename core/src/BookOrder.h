#pragma once
#include "CardSnapshot.h"
#include "Controls.h"
#include "Records.h"

namespace core {
// Reading and deletion always use the library's real slot. Filters are only
// a projection, so changing sort order cannot redirect a highlighted book.
class BookOrder {
  enum View { All, Recent, Epub, Text, Views };
  View filter = Recent;
  struct Hit {
    uint32_t key, rank;
  };
  static constexpr const char* File = "/Folio/core/opened.bin";
  static constexpr const char* Stage = "/Folio/core/opened.tmp";
  HalMemory::PsramBuffer slots;
  int* projected = nullptr;
  int position = 0;
  uint32_t clock = 0;
  static uint32_t key(const char* path) {
    folio::Fingerprint f;
    f.write((const uint8_t*)path, strlen(path));
    return f.code;
  }
  static uint32_t checksum(Hit* data, unsigned count) {
    folio::Fingerprint f;
    f.write((const uint8_t*)data, count * sizeof(Hit));
    return f.code;
  }
  template <class Entry>
  bool save(const Entry* books, int n) const {
    if (!Storage.ensureDirectoryExists("/Folio") || !Storage.ensureDirectoryExists("/Folio/core"))
      return false;
    auto bytes = HalMemory::allocatePsram((n + 1) * sizeof(Hit));
    if (!bytes) return false;
    auto* rows = reinterpret_cast<Hit*>(bytes.get());
    unsigned count = 0;
    for (int i = 0; i < n; i++)
      if (books[i].opened) rows[++count] = {key(books[i].path), books[i].opened};
    std::sort(rows + 1, rows + count + 1, [](Hit a, Hit b) { return a.key < b.key; });
    rows[0] = {checksum(rows + 1, count), count};
    return CardSnapshot{File, Stage, bytes.get(), unsigned((count + 1) * sizeof(Hit))}.publish();
  }

 public:
  int count = 0;
  int cursor() const { return position; }
  void resetView() { filter = Recent; }
  int index(int i) const { return projected ? projected[i] : i; }
  const char* label() const {
    static const char* names[] = {"All books   A–Z", "Recently opened", "EPUB only", "Text only"};
    return names[filter];
  }
  template <class Entry>
  void begin(Entry* books, int n, int recent) {
    // 0.7.1 remembered only the last book. Preserve it on migration.
    if (recent >= 0 && recent < n) books[recent].opened = ++clock;
    HalFile f;
    if (!CardSnapshot::recover(File) || !f.open(File, false) || f.isDirectory()) return;
    auto length = f.fileSize64();
    if (length < sizeof(Hit) || length > 1024 * 1024 || length % sizeof(Hit)) return;
    auto bytes = HalMemory::allocatePsram(length);
    if (!bytes || f.read(bytes.get(), length) != int(length)) return;
    auto* rows = reinterpret_cast<Hit*>(bytes.get());
    const auto count = length / sizeof(Hit) - 1;
    if (rows[0].rank != count || rows[0].key != checksum(rows + 1, count)) return;
    auto* end = rows + 1 + count;
    for (auto* row = rows + 1; row != end; ++row)
      if ((row != rows + 1 && row[-1].key > row->key) || !row->rank || row->rank == UINT32_MAX) return;
    for (int i = 0; i < n; i++) {
      auto k = key(books[i].path);
      auto* it = std::lower_bound(rows + 1, end, k, [](Hit a, uint32_t b) { return a.key < b; });
      if (it != end && it->key == k) clock = std::max(clock, books[i].opened = it->rank);
    }
  }
  template <class Entry>
  bool opened(Entry* books, int n, int slot) {
    if (clock && books[slot].opened == clock) return true;
    books[slot].opened = ++clock;
    return save(books, n);
  }
  template <class Entry>
  void forget(Entry* books, int n, int slot) {
    if (books[slot].opened) {
      books[slot].opened = 0;
      save(books, n);
    }
  }
  template <class Entry>
  void rebuild(const Entry* books, int n, int& selected, bool first = false) {
    count = position = 0;
    slots.reset();
    projected = nullptr;
    if (filter != All && n) {
      slots = HalMemory::allocatePsram(sizeof(int) * n);
      projected = reinterpret_cast<int*>(slots.get());
      if (!projected) filter = All;
    }
    if (filter == All) {
      count = n;
      if (first) selected = 0;
      position = selected;
      return;
    }
    for (int i = 0; i < n; ++i) {
      const bool text = !strcasecmp(strrchr(books[i].path, '.'), ".txt");
      if (filter == Recent || (filter == Text && text) || (filter == Epub && !text)) projected[count++] = i;
    }
    if (filter == Recent && count > 1)
      std::sort(projected, projected + count, [&](int a, int b) {
        return books[a].opened != books[b].opened ? books[a].opened > books[b].opened : a < b;
      });
    if (!first)
      for (int i = 0; i < count; ++i)
        if (projected[i] == selected) position = i;
    if (count) selected = projected[position];
  }
  template <class Entry>
  void navigate(const Entry* books, int n, int& selected, Key k) {
    if (k == Key::Up || k == Key::Down) {
      filter = View(move(int(filter), int(Views), k));
      rebuild(books, n, selected, true);
    } else if (count) {
      position = move(position, count, k);
      selected = index(position);
    }
  }
};
}  // namespace core
