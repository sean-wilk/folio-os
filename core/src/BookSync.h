#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

namespace core {
// Owner sets the ceiling. A reader can narrow that permission and later
// resume it. Never infer an upload grant from a missing server header.
enum class BookMode : uint8_t { Unknown, Off, Titles, Selected, All };
inline const char* modeWire(BookMode mode) {
  switch (mode) {
    case BookMode::All:
      return "all";
    case BookMode::Selected:
      return "selected";
    case BookMode::Titles:
      return "titles";
    case BookMode::Off:
      return "off";
    default:
      return "";
  }
}
inline const char* modeLabel(BookMode mode) {
  switch (mode) {
    case BookMode::All:
      return "All books";
    case BookMode::Selected:
      return "Selected books";
    case BookMode::Titles:
      return "Titles only";
    case BookMode::Off:
      return "Off";
    default:
      return "Check now";
  }
}
struct BookPolicy {
  uint32_t revision = 0;
  BookMode mode = BookMode::Unknown, ceiling = BookMode::Unknown;
  bool valid() const {
    return mode >= BookMode::Off && mode <= ceiling && ceiling <= BookMode::All && revision <= 2147483647u &&
           (revision || mode != BookMode::All);
  }
  static BookMode decode(const char* p, size_t n) {
    for (auto choice : {BookMode::Off, BookMode::Titles, BookMode::Selected, BookMode::All}) {
      auto s = modeWire(choice);
      if (strlen(s) == n && !memcmp(s, p, n)) return choice;
    }
    return BookMode::Unknown;
  }
  bool parse(const char* s) {
    const char* comma = strchr(s, ',');
    if (!comma || valid()) return false;
    auto* number = comma + 1;
    const auto n = strspn(number, "0123456789");
    if (!n || n > 10 || number[n] != ',' || (n > 1 && number[0] == '0')) return false;
    auto rev = strtoul(number, nullptr, 10);
    if (rev > 2147483647u) return false;
    auto* end = number + n + 1;
    BookPolicy candidate{uint32_t(rev), decode(s, comma - s), decode(end, strlen(end))};
    if (!candidate.valid()) return false;
    *this = candidate;
    return true;
  }
};
struct BookSettings {
  BookPolicy remote{};
  // Neither the SD card nor an old server may grant permission to send files.
  BookMode consent = BookMode::Off, pending = BookMode::Unknown;
  bool approved() const { return remote.valid() && remote.mode <= consent && pending == BookMode::Unknown; }
  bool needsReview() const {
    return remote.revision && remote.mode > consent && pending == BookMode::Unknown;
  }
  BookMode effective() const {
    if (pending != BookMode::Unknown) return pending;
    return approved() ? remote.mode : BookMode::Off;
  }
  const char* label() const {
    return needsReview() ? "Review" : pending != BookMode::Unknown ? "Pending" : modeLabel(effective());
  }
  bool accepts(const BookPolicy& p) const {
    return p.valid() && p.revision >= remote.revision &&
           (!p.revision || p.revision != remote.revision ||
            (p.mode == remote.mode && p.ceiling == remote.ceiling));
  }
  void observe(BookPolicy p, bool saved) {
    if (!accepts(p)) return;
    const bool conflict = pending != BookMode::Unknown && !saved && p.revision > remote.revision;
    remote = p;
    if (saved || conflict) pending = BookMode::Unknown;
    if (p.revision && pending == BookMode::Unknown && p.mode < consent) consent = p.mode;
  }
};
}  // namespace core
