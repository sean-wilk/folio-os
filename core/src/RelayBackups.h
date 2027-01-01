#pragma once
#include "RelayExport.h"
#include "SyncPanel.h"
#include <optional>

namespace core {
// Only confirmed books enter this reader-local queue. The card cannot supply
// consent. Persist a single small Preferences record without paths or keys.
class RelayBackups {
  using Status = SyncPanel::BackupStatus;
  static constexpr const char* Slot = "relay-books";
  enum Reason : unsigned { Ready, Missing, Denied, Quota, Conflict, Error };
  struct Entry {
    unsigned bytes = 0, hint = 0;
    uint8_t path[32]{}, content[32]{};
  };
  struct Record {
    uint8_t binding[32]{};
    unsigned count = 0, reason = Ready;
    Entry items[Status::Max]{};
  } data;
  Entry pending;
  unsigned offset = 0;
  BookFile file;
  HalMemory::PsramBuffer block;
  std::optional<RelayExport::Sha> hash;
  static unsigned hint(const char* path) {
    folio::Fingerprint fp;
    fp.write((const uint8_t*)path, strlen(path));
    return fp.code;
  }
  static bool identify(const char* path, uint8_t* digest) {
    RelayExport::Sha sha;
    return sha.begin() && sha.add(path, strlen(path)) && sha.end(digest);
  }
  static int find(const Entry& entry, const Library* books) {
    // Consult the existing index only. Never walk folders or open candidate
    // files to find a match. A short hash is only a lookup optimisation.
    if (books)
      for (int i = 0; i < books->count(); ++i) {
        uint8_t id[32];
        const auto* path = books->path(i);
        if (hint(path) == entry.hint && identify(path, id) && !memcmp(id, entry.path, sizeof(id))) return i;
      }
    return -1;
  }
  static bool matches(const Record& record, const RelayConfig& cfg) {
    uint8_t binding[32];
    return RelayExport::binding(cfg, binding) && !memcmp(binding, record.binding, sizeof(binding));
  }
  static const char* reason(unsigned value) {
    switch (value) {
      case Ready: return nullptr;
      case Missing: return "First book changed or missing. Review it again.";
      case Denied: return "Check Relay permissions. Review the queue again.";
      case Quota: return "Relay is full. Free space and review again.";
      case Conflict: return "Check for an existing copy in your library.";
      default: return "Check the first book and queue it again.";
    }
  }
  void display(SyncPanel& ui) const {
    auto& status = ui.backups;
    status = {};
    status.count = data.count;
    status.paused = reason(data.reason);
    for (unsigned i = 0; i < data.count; ++i) {
      int slot = find(data.items[i], ui.books);
      status.bytes += Status::cost(data.items[i].bytes);
      snprintf(status.titles[i], sizeof(status.titles[i]), "%s",
               slot < 0 ? "Missing from this card" : ui.books->name(slot));
    }
  }
  template <class Store>
  bool save(Store& prefs, SyncPanel& ui, const Record& next) {
    if (!next.count) return clear(prefs, ui);
    Record check;
    const auto* raw = (const uint8_t*)&next;
    if (prefs.putBytes(Slot, raw, sizeof(next)) != sizeof(next) ||
        prefs.getBytes(Slot, (uint8_t*)&check, sizeof(check)) != sizeof(check) ||
        memcmp(raw, &check, sizeof(next))) {
      data.reason = Error;
      display(ui);
      return false;
    }
    data = next;
    display(ui);
    return true;
  }

 public:
  void cancel(SyncPanel& ui) {
    file.close();
    block.reset();
    hash.reset();
    ui.backups.checking = false;
  }
  template <class Store>
  bool clear(Store& prefs, SyncPanel& ui) {
    cancel(ui);
    if (prefs.isKey(Slot) && (!prefs.remove(Slot) || prefs.isKey(Slot))) {
      data.reason = Error;
      display(ui);
      return false;
    }
    data = {};
    display(ui);
    return true;
  }
  template <class Store>
  void load(Store& prefs, SyncPanel& ui, const RelayConfig& cfg) {
    cancel(ui);
    data = {};
    Record current;
    if (prefs.isKey(Slot) && prefs.getBytesLength(Slot) == sizeof(current) &&
        prefs.getBytes(Slot, (uint8_t*)&current, sizeof(current)) == sizeof(current) &&
        current.count && current.count <= Status::Max && current.reason <= Error) {
      // An old link must not silently regain consent if loaded again later.
      if (!matches(current, cfg)) {
        clear(prefs, ui);
        return;
      }
      data = current;
      for (unsigned i = 0; i < current.count; ++i)
        if (!current.items[i].bytes || current.items[i].bytes > BookJob::Max) data = {};
    }
    display(ui);
  }
  // Only the main loop stages a selection, one block per iteration. No
  // consent is written if the owner cancels or sleeps before the final block.
  const char* stage(SyncPanel& ui, const RelayConfig& cfg) {
    cancel(ui);
    if (data.count >= Status::Max) return "Backup queue full. Review Share books.";
    if (data.reason) return "Review paused backups first.";
    if (data.count && !matches(data, cfg)) return "Library changed. Clear your queue.";
    const char* path = ui.backupPath;
    const char* ext = strrchr(path, '.');
    pending = {};
    pending.hint = hint(path);
    pending.bytes = ui.backupBytes;
    if (!pending.bytes || pending.bytes > BookJob::Max || !ext || strcasecmp(ext, ".epub") ||
        !identify(path, pending.path) || find(pending, ui.books) < 0 ||
        !RelayExport::binding(cfg, data.binding))
      return "Choose an indexed EPUB up to 16 MiB.";
    block = HalMemory::allocatePsram(RelayItem::Block);
    offset = 0;
    if (!block || !file.open(path) || file.size() != pending.bytes || !hash.emplace().begin()) {
      cancel(ui);
      return "Could not open this book. Review it again.";
    }
    ui.backups.checking = true;
    return "Checking this book. Back cancels.";
  }
  template <class Store>
  const char* tick(Store& prefs, SyncPanel& ui, const RelayConfig& cfg) {
    const unsigned n = std::min(pending.bytes - offset, RelayItem::Block);
    bool ok = hash && n && file.readAt(offset, block.get(), n) == int(n) &&
              (offset || (n >= 4 && !memcmp(block.get(), "PK\003\004", 4))) && hash->add(block.get(), n);
    if (ok && (offset += n) < pending.bytes) return nullptr;
    ok = ok && hash->end(pending.content) && matches(data, cfg);
    cancel(ui);
    if (!ok) return "Could not check this book. Review it again.";
    for (unsigned i = 0; i < data.count; ++i)
      if (!memcmp(data.items[i].content, pending.content, 32)) return "Already in the backup queue.";
    Record next = data;
    next.items[next.count++] = pending;
    return save(prefs, ui, next) ? "Queued for Wi-Fi. Deliveries come first." : "Could not verify the queue.";
  }
  template <class Store>
  bool drop(Store& prefs, SyncPanel& ui) {
    if (!data.count) return false;
    Record next = data;
    next.reason = Ready;
    for (unsigned i = 1; i < next.count; ++i) next.items[i - 1] = next.items[i];
    next.items[--next.count] = {};
    return save(prefs, ui, next);
  }
  template <class Store>
  bool prepare(Store& prefs, SyncPanel& ui, const RelayConfig& cfg, RelayExport& outgoing) {
    if (!data.count || data.reason || !matches(data, cfg) || ui.backups.checking) return false;
    const auto& first = data.items[0];
    int slot = find(first, ui.books);
    if (slot >= 0 && outgoing.prepareBook(ui.books->path(slot), ui.books->name(slot), first.content))
      return true;
    Record next = data;
    next.reason = Missing;
    save(prefs, ui, next);
    return false;
  }
  template <class Store>
  const char* finish(Store& prefs, SyncPanel& ui, int code, bool changed) {
    if (code == 201) return drop(prefs, ui) ? "Backed up. Open Share books for the queue."
                                          : "Book kept. Check the backup queue.";
    if (!changed && (code == 0 || code == 429 || code >= 500)) return "Backup waiting. Retry on Wi-Fi.";
    Record next = data;
    next.reason = changed ? Missing : code == 413 ? Quota : code == 409 ? Conflict
                  : code == 401 || code == 402 || code == 403 ? Denied : Error;
    return save(prefs, ui, next) ? reason(next.reason) : "Could not verify the queue.";
  }
};
}  // namespace core
