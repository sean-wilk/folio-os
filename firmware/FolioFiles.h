#pragma once
#include <ArduinoJson.h>
#include <HalMemory.h>
#include <HalStorage.h>

#include <cstdio>
#include <optional>
#include <type_traits>

#include "Folio.h"

namespace folio {
using Value = JsonVariantConst;
using Array = JsonArrayConst;
inline const char* str(Value v) { return v | ""; }
inline bool same(const char* a, const char* b) { return strcmp(a, b) == 0; }
inline bool number(Value v, int low = -99999, int high = 99999) {
  return v.is<int>() && v.as<int>() >= low && v.as<int>() <= high;
}
inline bool line(Value v, size_t maxUnits, bool optional = false, bool paragraphs = false) {
  if (v.isNull()) return optional;
  if (!v.is<const char*>()) return false;
  const auto s = v.as<JsonString>();
  if ((!optional && !s.size()) || s.size() > 3 * maxUnits) return false;
  size_t units = 0;
  for (size_t i = 0; i < s.size();) {
    uint32_t cp = static_cast<uint8_t>(s.c_str()[i++]);
    if (cp >= 128) {
      if (cp < 194 || cp > 244) return false;
      const unsigned more = cp < 224 ? 1 : cp < 240 ? 2 : 3;
      cp &= (1u << (6 - more)) - 1;
      for (unsigned j = 0; j < more; ++j) {
        if (i >= s.size()) return false;
        const auto ch = static_cast<uint8_t>(s.c_str()[i++]);
        if ((ch & 192) != 128) return false;
        cp = (cp << 6) | (ch & 63);
      }
      if ((more == 2 && cp < 2048) || (more == 3 && cp < 65536) || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
        return false;
    }
    if ((cp < 32 && !(paragraphs && cp == '\n')) || cp == 127 || (cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069)) return false;
    units += cp >= 65536 ? 2 : 1;
  }
  return units <= maxUnits;
}
inline bool identifier(Value v) {
  if (!line(v, 18)) return false;
  const char* p = str(v);
  if (*p < 'a' || *p > 'z') return false;
  return strspn(p, "abcdefghijklmnopqrstuvwxyz0123456789_") == strlen(p);
}
inline int lookup(const char* key, const char* const* entries, int n) {
  for (int i = 0; i < n; ++i)
    if (same(entries[i], key)) return i;
  return -1;
}
inline bool calendarDate(Value v) {
  if (!line(v, 10)) return false;
  const char* s = str(v);
  if (strlen(s) != 10 || s[4] != '-' || s[7] != '-') return false;
  for (int i = 0; i < 10; ++i)
    if (i != 4 && i != 7 && (s[i] < '0' || s[i] > '9')) return false;
  int y = atoi(s), m = atoi(s + 5), d = atoi(s + 8);
  static constexpr int days[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return m >= 1 && m <= 12 && d >= 1 && d <= days[m] + (m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
}
inline bool rows(Value list, size_t max) {
  if (!list.is<Array>() || list.size() > max) return false;
  for (Value row : list.as<Array>()) {
    if (!line(row["name"], 90) || !line(row["time"], 48, true) || !line(row["detail"], 200, true)) return false;
  }
  return true;
}
inline bool dayValid(Value d) {
  static constexpr const char* sources[] = {"agent", "manual", "service"};
  if (!same(str(d["format"]), "folio.day/1") || !calendarDate(d["date"]) || lookup(str(d["source"]), sources, 3) < 0 ||
      !(d["partial"].isNull() || d["partial"].is<bool>()) || !line(d["priority"], 110, true) ||
      !line(d["weather"], 70, true))
    return false;
  for (auto k : {"calls", "events", "emails", "agents"})
    if (!d[k].isNull() && !rows(d[k], same(k, "calls") || same(k, "events") ? 6 : 3)) return false;
  if (!d["groups"].isNull()) {
    Value groups = d["groups"];
    if (!groups.is<Array>() || groups.size() > 32) return false;
    size_t count = 0;
    for (Value group : groups.as<Array>()) {
      if (group.size() != 2 || !line(group["title"], 42) || !rows(group["rows"], 192) ||
          !group["rows"].size())
        return false;
      count += group["rows"].size();
      if (count > 192) return false;
      for (Value row : group["rows"].as<Array>()) {
        for (auto field : row.as<JsonObjectConst>()) {
          const char* k = field.key().c_str();
          if (strcmp(k, "name") && strcmp(k, "time") && strcmp(k, "detail")) return false;
        }
      }
    }
  }
  if (!d["omitted"].isNull() && !number(d["omitted"], 1, 99999)) return false;
  Value page = d["page"];
  return page.isNull() || (line(page["title"], 10) && rows(page["rows"], 5) && page["rows"].size());
}
inline bool readLayout(Value l, Layout& out) {
  static constexpr const char* themes[] = {"rotate", "ridge", "coast", "rail"};
  static constexpr const char* rates[] = {"twice", "daily", "fixed"};
  if (!same(str(l["format"]), "folio.loadout/1") || !line(l["name"], 26) || !line(l["pageTitle"], 10, true) ||
      !l["apps"].is<Array>() || l["apps"].size() > CELLS || !number(l["size"], 0, 3))
    return false;
  Layout fresh;
  snprintf(fresh.title, sizeof(fresh.title), "%s", str(l["name"]));
  snprintf(fresh.pageTitle, sizeof(fresh.pageTitle), "%s", str(l["pageTitle"]));
  fresh.theme = lookup(str(l["theme"]), themes, 4);
  fresh.cadence = lookup(str(l["cadence"]), rates, 3);
  if (!same(str(l["first"]), "apps") && !same(str(l["first"]), "reading")) return false;
  fresh.first = same(str(l["first"]), "reading");
  fresh.count = 0;
  for (Value a : l["apps"].as<Array>()) {
    int index = lookup(str(a), KEYS, KEYS_COUNT);
    if (index < 0) return false;
    fresh.order[fresh.count++] = static_cast<Action>(index);
  }
  if (!fresh.valid()) return false;
  out = fresh;
  return true;
}

// One parse per lifetime. A rejected document cannot grow the internal heap.
class Arena final : public ArduinoJson::Allocator {
  const size_t limit;
  HalMemory::PsramBuffer block;
  size_t used = 0;

 public:
  explicit Arena(bool article = false) : limit((article ? 1536 : 256) * 1024) {}
  void* allocate(size_t n) override {
    constexpr size_t align = alignof(std::max_align_t);
    if (!block) block = HalMemory::allocatePsram(limit);
    if (!block || n > limit) return nullptr;
    size_t start = (used + sizeof(size_t) + align - 1) & ~(align - 1);
    if (start + n > limit) return nullptr;
    auto* p = block.get() + start;
    memcpy(p - sizeof(n), &n, sizeof(n));
    used = start + n;
    return p;
  }
  void deallocate(void*) override {}
  void* reallocate(void* old, size_t n) override {
    if (!old) return allocate(n);
    size_t prior;
    memcpy(&prior, static_cast<uint8_t*>(old) - sizeof(prior), sizeof(prior));
    if (n <= prior) return old;
    auto* next = allocate(n);
    if (next) memcpy(next, old, prior);
    return next;
  }
};
struct Cursor {
  const char* data;
  size_t left;
  int read() {
    if (!left) return -1;
    --left;
    return static_cast<uint8_t>(*data++);
  }
};
class Packet {
  Arena arena;
  JsonDocument doc{&arena};

 public:
  Packet() = default;
  explicit Packet(bool article) : arena(article) {}
  Value root() const { return doc.as<Value>(); }
  bool parse(const char* data, size_t n) {
    if (!n || memchr(data, 0, n)) return false;
    Cursor in{data, n};
    if (deserializeJson(doc, in, DeserializationOption::NestingLimit(10)) || doc.overflowed()) return false;
    while (in.left)
      if (!strchr(" \t\r\n", in.read())) return false;
    return true;
  }
  bool embedded(const char* data) { return parse(data, strlen(data)); }
  bool file(const char* path, size_t cap) {
    HalFile f;
    if (!Storage.openFileForRead("FOL", path, f) || f.isDirectory()) return false;
    const uint64_t n = f.fileSize64();
    if (!n || n > cap) return false;
    auto buf = HalMemory::allocatePsram(static_cast<size_t>(n));
    return buf && f.read(buf.get(), n) == static_cast<int>(n) && parse(reinterpret_cast<const char*>(buf.get()), n);
  }
};

// The two alternating records are private to this firmware version. Ignore incomplete writes.
struct Fingerprint {
  uint32_t code = 2166136261u;
  size_t write(uint8_t c) {
    code = (code ^ c) * 16777619u;
    return 1;
  }
  size_t write(const uint8_t* data, size_t n) {
    for (size_t i = 0; i < n; ++i) write(data[i]);
    return n;
  }
};
template <class T>
class Record {
  static_assert(std::is_trivially_copyable_v<T>);
  struct Entry {
    uint32_t version = 0x464f0201, tag = 0, sequence = 0;
    T value{};
    uint32_t checksum = 0;
    uint32_t digest() const {
      Fingerprint sum;
      sum.write(reinterpret_cast<const uint8_t*>(this), offsetof(Entry, checksum));
      return sum.code;
    }
  };
  char prefix[56]{};
  uint32_t sequence = 0, tag = 0;
  enum class Status { Empty, Good, IoError };
  bool blocked = false;
  static Status read(const char* path, Entry& e) {
    if (!Storage.exists(path)) return Status::Empty;
    HalFile f;
    if (!Storage.openFileForRead("FOL", path, f) || f.isDirectory()) return Status::IoError;
    if (f.fileSize64() != sizeof(e)) return Status::Empty;
    if (f.read(&e, sizeof(e)) != sizeof(e)) return Status::IoError;
    return e.version == 0x464f0201 && e.checksum == e.digest() ? Status::Good : Status::Empty;
  }

 public:
  bool failed() const { return blocked; }
  bool load(const char* id, uint32_t signature, T& value) {
    blocked = false;
    sequence = 0;
    tag = signature;
    snprintf(prefix, sizeof(prefix), "/Folio/state/%s", id);
    char path[64];
    bool found = false;
    for (int i = 0; i < 2; ++i) {
      snprintf(path, sizeof(path), "%s.%d", prefix, i);
      Entry e;
      const auto status = read(path, e);
      if (status == Status::IoError) {
        blocked = true;
        return false;
      }
      if (status == Status::Good && e.sequence > sequence) {
        sequence = e.sequence;
        found = e.tag == tag;
        if (found) value = e.value;
      }
    }
    return found;
  }
  bool save(const T& value) {
    if (blocked || !prefix[0] || !Storage.ensureDirectoryExists("/Folio") ||
        !Storage.ensureDirectoryExists("/Folio/state"))
      return false;
    Entry e;
    e.tag = tag;
    e.sequence = sequence + 1;
    e.value = value;
    e.checksum = e.digest();
    char path[64];
    snprintf(path, sizeof(path), "%s.%u", prefix, e.sequence % 2);
    Entry verify;
    const auto before = read(path, verify);
    if (before == Status::IoError || (before == Status::Good && verify.sequence > sequence)) {
      blocked = true;
      return false;
    }
    HalFile f;
    if (!Storage.openFileForWrite("FOL", path, f) || f.write(static_cast<const void*>(&e), sizeof(e)) != sizeof(e) ||
        !f.close())
      return false;
    if (read(path, verify) != Status::Good || verify.checksum != e.checksum) {
      blocked = true;
      return false;
    }
    sequence = e.sequence;
    return true;
  }
};
}  // namespace folio
