#pragma once
#include "CardSnapshot.h"
#include "RelayExport.h"

namespace core {
// A removal can only retire a file created by this link. The server supplies
// no path. Bind a local receipt to the exact edition, link and delivery ID.
// Never erase bytes. Recovered files can be renamed to .epub off the device.
class RelayArchive {
  static constexpr unsigned Size = 128;
  struct Receipt { char id[32]; uint8_t scope[32]; };
  std::atomic<bool> checking{false};
  unsigned count = 0, at = 0, offset = 0;
  HalMemory::PsramBuffer records;
  BookFile file;
  std::unique_ptr<RelayExport::Sha> hash;
  char expected[65]{}, source[192]{}, destination[96]{}, marker[96]{};
  static bool bind(const RelayConfig& cfg, const char* id, const char* sha, const char* path,
                   Receipt& receipt, char* name) {
    RelayExport::Sha sum;
    memcpy(receipt.id, id, 32);
    if (!sum.begin() || !sum.add(cfg.key, 32) || !sum.add(cfg.token, strlen(cfg.token)) ||
        !sum.add(id, 32) || !sum.add(sha, 64) || !sum.add(path, strlen(path)) ||
        !sum.end(receipt.scope)) return false;
    snprintf(name, 96, "/Folio/managed-%.12s.bin", sha);
    return true;
  }
  void next() {
    file.close();
    hash.reset();
    offset = 0;
    if (++at == count || moved) checking = false;
  }
 public:
  bool moved = false, issue = false;
  void clear() {
    checking = moved = issue = false;
    records.reset();
    hash.reset();
    file.close();
    count = at = offset = 0;
  }
  static bool record(const RelayConfig& cfg, const char* id, const char* sha, const char* path,
                     bool created) {
    Receipt receipt{};
    char name[96];
    if (!path || strncmp(path, "/Books/", 7) || strchr(path + 7, '/') || !BookJob::hex(sha) ||
        strlen(id) != 32 || strspn(id, RelayConfig::Hex) != 32 || !bind(cfg, id, sha, path, receipt, name))
      return false;
    if (!created) {
      // A repeated send can rebind a managed download to its new opaque
      // item. Never adopt a pre-existing or sideloaded book by digest.
      HalFile file;
      Receipt old{}, check{};
      if (!file.open(name, false) || file.fileSize64() != sizeof(old) ||
          file.read(reinterpret_cast<uint8_t*>(&old), sizeof(old)) != int(sizeof(old)) ||
          !file.close() || !bind(cfg, old.id, sha, path, check, name) ||
          memcmp(check.scope, old.scope, 32) || !memcmp(old.id, id, 32)) return true;
    }
    return CardSnapshot{name, "/Folio/managed.part", reinterpret_cast<uint8_t*>(&receipt), sizeof(receipt)}.publish();
  }
  template<class Link>
  bool receive(Link& link, unsigned bytes) {
    if (!bytes || bytes > 500 * Size || bytes % Size) return false;
    records = HalMemory::allocatePsram(bytes);
    if (!records || !link.read(records.get(), bytes)) return false;
    count = bytes / Size;
    checking = true;
    while (checking) if (!link.wait()) return false;
    return true;
  }
  // The Wi-Fi worker has handed off a bounded batch. Only the foreground
  // touches the SD card. Read at most one block per poll.
  void poll(const RelayConfig& cfg, const Library* books, uint8_t* block) {
    if (!checking) return;
    if (!books || books->current() || !block) { issue = true; checking = false; return; }
    if (!hash) {
      const auto* p = records.get() + at * Size;
      char id[33]{};
      memcpy(id, p, 32);
      uint8_t aad[36];
      memcpy(aad, "FRM1", 4);
      memcpy(aad + 4, p, 32);
      if (strspn(id, RelayConfig::Hex) != 32 || memcmp(p + 32, "FRM1", 4) ||
          !RelayItem::decrypt(cfg.key, aad, p + 36, 64, reinterpret_cast<uint8_t*>(expected), sizeof(aad)) ||
          !BookJob::hex(expected)) { issue = true; return next(); }
      int i = BookShelf::find(*books, expected);
      if (i < 0 || strlen(books->path(i)) >= sizeof(source)) return next();
      strcpy(source, books->path(i));
      Receipt receipt{};
      if (!bind(cfg, id, expected, source, receipt, marker) ||
          !CardSnapshot{marker, nullptr, reinterpret_cast<uint8_t*>(&receipt), sizeof(receipt)}.matches(marker))
        return next();
      snprintf(destination, sizeof(destination), "/Folio/Removed/%s.epub.offline", id);
      hash.reset(new (std::nothrow) RelayExport::Sha);
      if (!hash || !hash->begin() || !file.open(source) || !file.size() || file.size() > BookJob::Max ||
          Storage.exists(destination)) { issue = true; return next(); }
    }
    unsigned n = std::min<unsigned>(RelayItem::Block, unsigned(file.size()) - offset);
    if (file.readAt(offset, block, n) != int(n) || !hash->add(block, n)) { issue = true; return next(); }
    offset += n;
    if (offset < file.size()) return;
    file.close();
    uint8_t digest[32];
    if (!hash->end(digest)) { issue = true; return next(); }
    char hex[65];
    for (unsigned i = 0; i < 32; ++i) snprintf(hex + 2 * i, 3, "%02x", digest[i]);
    if (strcmp(expected, hex) || !Storage.ensureDirectoryExists("/Folio/Removed") || Storage.exists(destination)) {
      issue = true;
      return next();
    }
#ifdef ARDUINO
    moved = SdMan.replaceFile(source, destination);
#else
    moved = !std::rename((Storage.mount + source).c_str(), (Storage.mount + destination).c_str());
#endif
    if (moved) CardSnapshot{nullptr, marker, nullptr, 0}.removeStage();
    else issue = true;
    next();
  }
};
} // namespace core
