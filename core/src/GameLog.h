#pragma once
#include "Arcade.h"
#include "CardSnapshot.h"
#include "Controls.h"
#include "HalMemory.h"
#include <new>

namespace core {
// No raw serial stream, text, calendar time, device IDs or general input history.
// Keep the working copy in external RAM. Save on leaving the board or sleeping,
// never during a timed turn. The on-card format is local to this firmware.
class GameLog {
 public:
  static constexpr unsigned Limit = 512;
  struct Frame {
    uint32_t at, wait, draw, panel, overflow;
    uint8_t title, key, half, first;
    bool valid() const {
      return title < arcade::Count && key >= unsigned(Key::Open) && key <= unsigned(Key::Down) &&
             half <= 1 && first <= 1;
    }
  };

 private:
  static constexpr const char* Path = "/Folio/core/game-time.bin";
  static constexpr const char* Stage = "/Folio/core/game-time.tmp";
  struct Log {
    uint32_t magic = 0x47544d01, enabled = 0, count = 0, next = 0;
    Frame frames[Limit]{};
    uint32_t checksum = 0;
    uint32_t digest() const {
      folio::Fingerprint sum;
      sum.write(reinterpret_cast<const uint8_t*>(this), offsetof(Log, checksum));
      return sum.code;
    }
    bool valid() const {
      if (magic != 0x47544d01 || enabled > 1 || count > Limit || next >= Limit ||
          (count < Limit && next != count) || checksum != digest()) return false;
      for (unsigned i = 0; i < count; ++i) if (!frames[i].valid()) return false;
      return true;
    }
  };
  static_assert(sizeof(Frame) == 24 && sizeof(Log) == 20 + 24 * Limit);
  HalMemory::PsramBuffer memory;
  Log* data = nullptr;
  bool queried = false, dirty = false, broken = false, failed = false, first = true;
  uint32_t lastOverflow = 0;
  uint32_t exported = 0;
  char response[144]{};

  bool allocate() {
    if (data) return true;
    memory = HalMemory::allocatePsram(sizeof(Log));
    if (!memory) return false;
    data = new (memory.get()) Log{};
    return true;
  }
  bool restore() {
    if (!CardSnapshot::recover(Path)) return false;
    if (!Storage.exists(Path)) return true;
    HalFile file;
    return file.open(Path, false) && !file.isDirectory() && file.fileSize64() == sizeof(Log) &&
           allocate() && file.read(data, sizeof(Log)) == int(sizeof(Log)) &&
           file.close() && data->valid();
  }
  bool publish() {
    data->checksum = data->digest();
    CardSnapshot snapshot{Path, Stage, memory.get(), sizeof(Log)};
    return Storage.ensureDirectoryExists("/Folio") && Storage.ensureDirectoryExists("/Folio/core") &&
           CardSnapshot::recover(Path) && snapshot.publish();
  }
 public:
  void begin() {
    data = nullptr;
    memory.reset();
    queried = dirty = failed = false;
    first = true;
    broken = !restore();
    if (broken) {
      data = nullptr;
      memory.reset();
    }
  }
  bool enabled() const { return data && data->enabled; }
  bool damaged() const { return broken; }
  bool saveFailed() const { return failed; }
  unsigned count() const { return data ? data->count : 0; }
  const Frame* get(unsigned i) const {
    return i < count() ? &data->frames[(data->next + Limit - count() + i) % Limit] : nullptr;
  }
  bool flush() {
    if (!dirty) return true;
    failed = dirty = !publish();
    return !failed;
  }
  bool toggle() {
    if (broken || !allocate()) return false;
    data->enabled ^= 1;
    queried = false;
    dirty = true;
    if (flush()) return true;
    data->enabled ^= 1;
    return false;
  }
  bool clear() {
    // A successful publish retires both the staged file and the SDK backup.
    // Keep the current log in memory if writing the empty one fails.
    GameLog empty;
    if (!empty.allocate() || !empty.publish()) return false;
    memory = std::move(empty.memory);
    data = empty.data;
    queried = broken = failed = dirty = false;
    first = true;
    return true;
  }
  void afterFrame(int title, int current, Key key, uint32_t at, uint32_t wait, uint32_t draw,
                  uint32_t panel, bool half, uint32_t overflow) {
    if (!enabled()) return;
    if (title != current) {
      if (title >= 0) flush();
      lastOverflow = overflow;
      first = true;
      return;
    }
    if (title < 0 || title >= arcade::Count || key < Key::Open || key > Key::Down) return;
    data->frames[data->next] = {at, wait, draw, panel, overflow - lastOverflow,
                                uint8_t(title), uint8_t(key), uint8_t(half), uint8_t(first)};
    lastOverflow = overflow;
    data->next = (data->next + 1) % Limit;
    if (data->count < Limit) ++data->count;
    first = queried = false;
    dirty = true;
  }
  // USB asks for one bounded line at a time. A retry for the same sequence
  // is harmless. Never read a card path provided by a host or send raw bytes.
  const char* query(const char* request) {
    if (!enabled()) return "FOLIO GAME OFF";
    if (!*request) {
      queried = true;
      folio::Fingerprint sum;
      for (unsigned i = 0; i < count(); ++i)
        sum.write(reinterpret_cast<const uint8_t*>(get(i)), sizeof(Frame));
      exported = sum.code;
      snprintf(response, sizeof(response), "FOLIO GAME V1 %08x %u", unsigned(exported), count());
      return response;
    }
    unsigned revision, index;
    char extra;
    if (sscanf(request, " %8x %3u%c", &revision, &index, &extra) != 2 || index >= count())
      return "FOLIO GAME RANGE";
    if (!queried || revision != exported) return "FOLIO GAME CHANGED";
    // Require exactly the same format the host emits. Never accept extra
    // signs, separators or an alternate spelling of an index.
    char expected[20];
    snprintf(expected, sizeof(expected), " %08x %u", revision, index);
    if (strcmp(request, expected)) return "FOLIO GAME RANGE";
    const auto& f = *get(index);
    snprintf(response, sizeof(response), "FOLIO GAME ROW %08x %u %u %u %u %u %u %u %u %u %u",
             revision, index, unsigned(f.title), unsigned(f.key), unsigned(f.at), unsigned(f.wait),
             unsigned(f.draw), unsigned(f.panel), unsigned(f.half), unsigned(f.overflow), unsigned(f.first));
    return response;
  }
};
}  // namespace core
