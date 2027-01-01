#pragma once
#include "CardSnapshot.h"
#include "RelayCatalogue.h"
#include "RelayExport.h"

namespace core {
// Local receipt book for one library. Receipts only suppress uploads, never
// grant permission. Keep them across token rotation, never store titles or paths.
class RelayMirror {
  static constexpr unsigned Max = 2048;
  struct Journal {
    uint8_t checksum[32];
    uint32_t count, cursor;
    uint8_t receipts[Max][32];
    unsigned length() const { return 40u + 32u * count; }
    bool sign(uint8_t* to) const {
      RelayExport::Sha hash;
      return count <= Max && hash.begin() && hash.add(&count, length() - 32) && hash.end(to);
    }
  };
  HalMemory::PsramBuffer data;
  Journal* log = nullptr;
  char path[64]{}, stage[64]{};
  RelayExport file;
  enum class Op { Idle, Load, Open, Read, Skip, Commit, Error };
  std::atomic<Op> op{Op::Idle};
  unsigned index = 0, generation = 0;
  uint8_t receipt[32]{};
  bool add = false;
  bool load() {
    if (!Storage.ensureDirectoryExists("/Folio") || !CardSnapshot::recover(path)) return false;
    data = HalMemory::allocatePsram(sizeof(Journal));
    if (!data) return false;
    log = reinterpret_cast<Journal*>(data.get());
    log->count = log->cursor = 0;
    if (!Storage.exists(path)) return true;
    HalFile in;
    if (!in.open(path, false)) return false;
    auto n = in.fileSize64();
    uint8_t check[32];
    bool ok = n >= 40 && n <= sizeof(Journal) && in.read(data.get(), n) == int(n) && log->count <= Max &&
              log->length() == n && log->sign(check) && !memcmp(check, log->checksum, 32);
    return in.close() && ok;
  }
  bool address(const RelayConfig& cfg) {
    uint8_t scope[32];
    RelayExport::Sha hash;
    if (!hash.begin() || !hash.add(cfg.key, 32) || !hash.end(scope)) return false;
    char name[33];
    for (int i = 0; i < 16; i++) snprintf(name + i * 2, 3, "%02x", scope[i]);
    snprintf(path, sizeof(path), "/Folio/sync-%s.bin", name);
    snprintf(stage, sizeof(stage), "/Folio/sync-%s.part", name);
    return true;
  }
  bool mark(const RelayConfig& cfg, const uint8_t* digest) {
    RelayExport::Sha hash;
    return hash.begin() && hash.add(cfg.key, 32) && hash.add(digest, 32) && hash.end(receipt);
  }
  unsigned lookup() const {
    unsigned found = 0;
    while (found < log->count && memcmp(log->receipts[found], receipt, 32)) ++found;
    return found;
  }
  bool save(bool advance = true) {
    if (add) {
      if (log->count >= Max) return false;
      memcpy(log->receipts[log->count++], receipt, 32);
    }
    if (advance) log->cursor = (index + 1) % total;
    // Checkpoint every fourth unchanged book. A long shelf must make
    // progress even if one session cannot reach the first new book.
    if (!add && manual && index + 1 < total && current < total && current % 4 != 0) return true;
    return log->sign(log->checksum) && CardSnapshot{path, stage, data.get(), log->length()}.publish();
  }
  template <class Link>
  bool handoff(Link& link, Op request) {
    op = request;
    while (op == request)
      if (!link.wait()) return false;
    return op != Op::Error;
  }

 public:
  unsigned total = 0, uploaded = 0, skipped = 0, leftLocal = 0;
  std::atomic<unsigned> current{0};
  bool manual = false, started = false, complete = false, passEnded = false;
  bool needsCard() const { return op == Op::Error; }
  void release() {
    file.close();
    log = nullptr;
    data.reset();
  }
  void reset() {
    release();
    op = Op::Idle;
    current = total = uploaded = skipped = leftLocal = 0;
    manual = started = complete = passEnded = false;
  }
  // Call in the foreground after a confirmed single-file save, too. This
  // prevents a later switch to All from undoing a removal in Relay.
  bool remember(const RelayConfig& cfg, const char* hex) {
    if (!BookJob::hex(hex) || !address(cfg) || !load()) return false;
    uint8_t digest[32];
    for (unsigned i = 0; i < 32; ++i)
      digest[i] = (strchr(RelayConfig::Hex, hex[2 * i]) - RelayConfig::Hex) * 16 +
                  (strchr(RelayConfig::Hex, hex[2 * i + 1]) - RelayConfig::Hex);
    if (!mark(cfg, digest)) return false;
    add = lookup() == log->count;
    return !add || save(false);
  }
  void poll(const Library* books) {
    switch (op.load()) {
      case Op::Load:
        generation = books ? books->version() : 0;
        op = load() ? Op::Idle : Op::Error;
        break;
      case Op::Open:
        if (!books || books->version() != generation || int(total) != books->count() || index >= total ||
            books->incomplete())
          op = Op::Error;
        else
          op = file.prepareBook(books->path(index), books->name(index)) ? Op::Read : Op::Skip;
        break;
      case Op::Read:
        file.poll();
        break;
      case Op::Commit:
        file.close();
        op = save() ? Op::Idle : Op::Error;
        break;
      default:
        break;
    }
  }
  // Requires the complete authenticated catalogue and a fresh All grant.
  // The Wi-Fi task only touches the journal between foreground handoffs.
  template <class Response, class Link>
  int run(Link& link, const RelayConfig& cfg, RelayCatalogue& list, unsigned revision, uint32_t now) {
    started = true;
    if (!total || !revision || !now || !address(cfg) || !handoff(link, Op::Load)) return 0;
    // Continue from the last completed book after interruption. A foreground
    // pass wraps once. Background work is capped to protect battery life.
    const unsigned start = log->cursor % total;
    const unsigned count = manual ? total : std::min(total, 1u);
    const auto previous = log->count;
    for (unsigned at = 0; at < count; at++) {
      index = (start + at) % total;
      current = at + 1;
      add = false;
      if (!handoff(link, Op::Open)) return 0;
      if (op == Op::Skip)
        ++skipped;
      else {
        uint8_t first[32];
        if (!file.hashBook(link, first) || !mark(cfg, first)) return 0;
        char hex[65];
        for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", first[i]);
        const unsigned found = lookup();
        bool present = false;
        for (int i = 0; i < list.count; i++)
          if (!strcmp(list.at(i).digest, hex)) {
            present = true;
            break;
          }
        add = found == log->count;
        if (!present && !add && found < previous) ++leftLocal;
        if (add && log->count == Max) return 0;
        if (add && !present) {
          if (!file.send(link, cfg, now, revision, first)) return 0;
          Response reply;
          int code = reply.headers([&](uint8_t* p, unsigned n) { return link.read(p, n); });
          if (code != 201) return (code >= 400 ? code : 0);
          ++uploaded;
        }
      }
      if (!handoff(link, Op::Commit)) return 0;
      complete = at + 1 == total;
      passEnded = complete || !log->cursor;
      if (!manual && uploaded) break;
    }
    return 204;
  }
};
}  // namespace core
