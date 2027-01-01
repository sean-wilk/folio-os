#pragma once
#include "BookSync.h"
#include "RelayMirror.h"
#include "RelayArchive.h"
#include "RelayCatalogue.h"
#include "ReadingExchange.h"
#include <atomic>
#include <optional>
#ifdef ARDUINO
#include <mbedtls/ssl.h>
#endif

namespace core {
// Small fixed-length subset of HTTP/1.1. Headers, payload lengths, idle time
// and elapsed time are bounded even when the configured server misbehaves.
struct RelayResponse {
  unsigned length = 0;
  bool started = false, reusable = true;
  bool deliveryOnly = false;
  BookPolicy policy{};
  bool legacyBooks = false;
  unsigned removed = 0;
  template <class Read>
  int headers(Read read) {
    char line[512];
    bool sized = false;
    int code = 0;
    unsigned total = 0;
    for (;;) {
      unsigned n = 0;
      do {
        if (++total > 4096 || n == sizeof(line) - 1 || !read(reinterpret_cast<uint8_t*>(line + n), 1) ||
            !line[n])
          return 0;
        started = true;
      } while (line[n++] != '\n');
      if (n < 2 || line[n - 2] != '\r') return 0;
      line[n - 2] = 0;
      if (!code) {
        if (n < 14 || strncmp(line, "HTTP/1.1 ", 9) || strspn(line + 9, "0123456789") != 3 ||
            (line[12] && line[12] != ' '))
          return 0;
        code = atoi(line + 9);
        if (code != 200 && code != 204 && code != 403) return code;
      } else if (!*line)
        return code == 403 ? code : code == 204 ? (length ? 0 : code) : (sized && length ? code : 0);
      else {
        const char* colon = strchr(line, ':');
        if (!colon || colon == line || strpbrk(line, "\r\n") || isspace((unsigned char)*line) ||
            isspace((unsigned char)colon[-1]))
          return 0;
        if (!strncasecmp(line, "Transfer-Encoding:", 18) || !strncasecmp(line, "Content-Encoding:", 17))
          return 0;
        if (!strncasecmp(line, "Connection:", 11)) {
          const char* policy = colon + 1 + strspn(colon + 1, " \t");
          if (strcasecmp(policy, "keep-alive")) reusable = false;
        }
        if (!strncasecmp(line, "X-Folio-Role:", 13)) {
          const char* role = colon + 1 + strspn(colon + 1, " \t");
          if (!strcasecmp(role, "delivery")) deliveryOnly = true;
        }
        if (!strncasecmp(line, "X-Folio-Removals:", 17)) {
          const char* v = colon + 1 + strspn(colon + 1, " \t");
          if (removed || !*v || strlen(v) > 3 || strspn(v, "0123456789") != strlen(v)) return 0;
          removed = unsigned(atoi(v));
          if (!removed || removed > 500) return 0;
        }
        if (!strncasecmp(line, "X-Folio-Book-Legacy:", 20)) {
          if (legacyBooks || strcmp(colon + 1 + strspn(colon + 1, " \t"), "1")) return 0;
          legacyBooks = true;
        }
        if (!strncasecmp(line, "X-Folio-Book-Sync:", 18) &&
            !policy.parse(colon + 1 + strspn(colon + 1, " \t"))) return 0;
        if (strncasecmp(line, "Content-Length:", 15)) continue;
        auto* value = colon + 1;
        value += strspn(value, " \t");
        if (sized || !*value || strlen(value) > 8 || strspn(value, "0123456789") != strlen(value)) return 0;
        sized = true;
        length = strtoul(value, nullptr, 10);
      }
    }
  }
};

// The Wi-Fi task performs all networking. Only poll() in the foreground
// owns the card. The atomic handoff permits one pending block or commit.
class RelayPull {
  static constexpr unsigned Commit = RelayItem::Block + 1, Saved = Commit + 1, Failed = Saved + 1;
  std::atomic<unsigned> pending{0};
  HalMemory::PsramBuffer block;
  HalFile file;
  bool opened = false;
  RelayItem item;
  RelayItem::BookPath published{};
  bool offered = false;
  char after[33]{};

 public:
  // The foreground reads only this stage until the Wi-Fi task has finished.
  RelayExport outgoing;
  RelayMirror mirror;
  RelayArchive archive;
  BookSettings booksMode{};
  BookPolicy observed{};
  bool applied = false, legacyTitles = true, changedElsewhere = false;
  int readingCode = -1;
  char report[100]{};
  std::unique_ptr<ReadingExchange> reading;
  RelayCatalogue list;
  bool browsing = false;
  char requested[33]{};
  template <class Read>
  bool catalogue(Read read, unsigned n) {
    constexpr unsigned entry = 32 + 1060;
    uint8_t prefix[4];
    if (n < 4 || (n - 4) % entry || (n - 4) / entry > 500 || !read(prefix, 4) || memcmp(prefix, "FCL1", 4))
      return false;
    const int amount = (n - 4) / entry;
    list.reset();
    if (!amount) return true;
    list.data = HalMemory::allocatePsram(amount * sizeof(RelayCatalogue::Row));
    if (!list.data) return false;
    for (int i = 0; i < amount; i++) {
      uint8_t aad[44]{}, record[1052], plain[1024];
      RelayItem row;
      if (!read(aad, 40) || !read(record, 1052) || memcmp(aad + 32, "FOL1", 4)) return false;
      memcpy(row.id, aad, 32);
      row.bytes = uint32_t(aad[36]) << 24 | uint32_t(aad[37]) << 16 | uint32_t(aad[38]) << 8 | aad[39];
      if (strspn(row.id, RelayConfig::Hex) != 32 || !row.bytes || row.bytes > BookJob::Max ||
          !RelayItem::decrypt(config.key, aad, record, 1024, plain) || !row.manifest(plain) || row.article)
        return false;
      auto& dest = list.at(i);
      strcpy(dest.id, row.id);
      strcpy(dest.title, row.title);
      strcpy(dest.author, row.author);
      strcpy(dest.digest, row.digest);
    }
    list.count = amount;
    return true;
  }
  bool explicitShare = false, sentList = false;
  enum class Step { Wifi, Time, Connect, Queue, File, Save, Receipt, Share, Reading, Mirror, Settings };
  std::atomic<Step> step{Step::Wifi};
  static const char* progress(Step at) {
    switch (at) {
      case Step::Mirror: return "Comparing books with Relay…";
      case Step::Settings: return "Saving book sync…";
      case Step::Reading:
        return "Comparing reading on this card…";
      case Step::Share: return "Encrypting and sending to Relay…";
      case Step::Wifi: return "Joining saved Wi-Fi…";
      case Step::Time: return "Checking the clock…";
      case Step::Connect: return "Connecting to Relay…";
      case Step::Queue: return "Checking the delivery queue…";
      case Step::File: return "Downloading and checking the file…";
      case Step::Save: return "Saving to your card…";
      case Step::Receipt: return "Saved. Confirming delivery…";
    }
    return "";
  }
  static constexpr unsigned joinLimit(bool requested, bool phone) {
    return !requested && phone ? 5000u : 12000u;
  }
  unsigned joinBudget = 12000;
  RelayConfig config;
  bool running = false, attempted = false, manual = false, canSkip = false;
  bool deliveryOnly = false, archivedArticle = false;
  bool due(bool automatic, int battery, bool network) const {
    return !running && (manual || (!attempted && automatic)) && battery > 20 && battery <= 100 &&
           (network || config.wifi.valid());
  }
  void forgetCursor() {
    deliveryOnly = false;
    attempted = manual = offered = canSkip = false;
    item = {};
    after[0] = 0;
  }
  bool begin(bool skip = false) {
    if (running || (skip && !canSkip)) return false;
    sentList = explicitShare = false;
    mirror.reset();
    archive.clear();
    booksMode = {};
    observed = {};
    readingCode = -1;
    *published = 0;
    archivedArticle = false;
    applied = changedElsewhere = false;
    legacyTitles = true;
    reading.reset();
    list.reset();
    browsing = false;
    requested[0] = 0;
    strcpy(after, skip ? item.delivery : "");
    offered = canSkip = false;
    step = Step::Wifi;
    attempted = true;
    manual = false;
    pending = 0;
    item = {};
    block = HalMemory::allocatePsram(RelayItem::Block);
    running = bool(block);
    return running;
  }
  void close() {
    file.close();
    if (opened) CardSnapshot{nullptr, RelayItem::Stage, nullptr, 0}.removeStage();
    opened = false;
  }
  void poll(const Library* books) {
    archive.poll(config, books, block.get());
    mirror.poll(books);
    if (reading) reading->poll();
    if (outgoing.active) outgoing.poll();
    const auto n = pending.load();
    if (n == Commit) {
      bool created = false;
      const bool committed = opened && file.close() && item.publish(config, books, &published, &created, &archivedArticle);
      if (committed && !item.article && !deliveryOnly)
        archive.issue = !RelayArchive::record(config, item.id, item.digest, published, created);
      pending = committed ? Saved : Failed;
    } else if (n && n <= RelayItem::Block) {
      if (!opened) opened = file.open(RelayItem::Stage, true);
      pending = opened && file.write(block.get(), n) == n ? 0 : Failed;
    }
  }
  bool saved() const { return pending == Saved; }
  bool book() const { return !item.article; }
  const char* finish(int code, ReadingState* ui = nullptr) {
    const bool backup = outgoing.backup;
    const bool incomplete = outgoing.incomplete;
    bool noted = true;
    if (!deliveryOnly && (observed.revision || booksMode.remote.revision)) {
      if (saved() && book()) noted = mirror.remember(config, item.digest);
      else if (backup && code == 201) noted = mirror.remember(config, outgoing.digest);
    }
    outgoing.close();
    mirror.release();
    close();
    running = false;
    block.reset();
    canSkip = offered && !saved() && code != 401 && code != 402 && code != 403 && code != 409;
    if (reading) {
      const char* message = nullptr;
      if (reading->requested && ui) message = reading->finish(*ui, readingCode < 0 ? code : readingCode);
      deliveryOnly |= reading->deliveryOnly;
      if (message && ui) ui->result = message;
      reading.reset();
      if (message && !archive.moved && !archive.issue && !saved() && step == Step::Reading && code != 401 && code != 402 &&
          !changedElsewhere && !(observed.revision && observed.mode > booksMode.consent)) return message;
    }
    if (archive.moved) return "Removed from Books. Copy in /Folio/Removed.";
    if (archive.issue && code == 204) return saved() ? "Saved. Could not mark this copy for removal." :
                                                      "Check card. A removed book may still be here.";
    if (!noted) return "Book saved. Check card space for sync history.";
    if (deliveryOnly && !saved() && code == 204 && !*after)
      return "No deliveries. This link receives files only.";
    if ((browsing || requested[0]) && code == 403) return "Allow browsing on Classic in your web library.";
    if (browsing && step == Step::Queue && code == 200)
      return list.count ? "Choose a book in Relay." : "No kept EPUBs in Relay.";
    if (browsing && step == Step::Queue && code == 0) return "Could not verify the Relay book list.";
    if (requested[0] && code == 404) return "Book unavailable. Browse Relay again.";
    if ((explicitShare || backup) && step == Step::Share) {
      if (code == 204 && !backup) return "Titles shared. Refresh the library on phone or web.";
      if (code == 201 && backup) return "Book kept in Relay. Your card copy stays here.";
      if (code == 409 && backup) return "Backup ID exists. Check the copy in Relay.";
      if (code == 403) return "Allow sharing in Relay on the web first.";
      if (code == 413) return "No room in Relay. Free space and retry.";
      if (code != 401 && code != 402) return "Could not share. Check Relay and try again.";
    }
    if (changedElsewhere || code == 412) return "Book sync changed. Check now to refresh.";
    if (step == Step::Settings && code != 401 && code != 402)
      return "Setting pending. Check Devices and try again.";
    if (code == -2) return "Relay cannot skip this item. Check your queue.";
    if (code == 409 && step == Step::Mirror) return "Library changed. Check now to compare again.";
    if (code == 409)
      return saved() ? "Saved on card. Relay queue changed. Sync again." : "Relay queue changed. Sync again.";
    if (saved() && code == 204 && book() && readingCode >= 0) {
      if (ui && ui->conflict.kind) return "Book saved. Review places in Reading sync.";
      if (readingCode != 204) return "Book saved. Check Reading sync for your place.";
      return "Book saved. Reading place checked.";
    }
    if (saved())
      return code != 204 ? "Saved. Relay receipt pending until next sync."
             : archivedArticle ? "Already archived. Articles > side key > Restore."
             : book()    ? "Relay saved a book. Open Read > Books."
                         : "Relay saved an article. Open Read > Articles.";
    if (code == 401 || code == 403) return "Relay access denied. Check the reader key.";
    if (code == 402) return "Delivery suspended. Check your Relay plan in Folio.";
    if (observed.revision && observed.mode > booksMode.consent)
      return "Review Book sync to allow this change.";
    if (code == 413 && step == Step::Share) return "No room in Relay. Free space and retry.";
    if (step == Step::Mirror && code != 204) {
      if (mirror.needsCard()) return "Check card and sync history. Try Selected books.";
      if (code == 413) return "Relay is full. Free space and check again.";
      if (code == 429) return "Sync paused. Wait before checking again.";
      return "Books paused. Check now to resume.";
    }
    if (mirror.started) {
      if (mirror.skipped || mirror.leftLocal)
        snprintf(report, sizeof(report), "%u added · %u skipped · %u kept local", mirror.uploaded, mirror.skipped, mirror.leftLocal);
      else if (mirror.complete)
        snprintf(report, sizeof(report), "%u checked · %u added to Relay", mirror.total, mirror.uploaded);
      else snprintf(report, sizeof(report), "%u added. Check now to finish syncing.", mirror.uploaded);
      return report;
    }
    if (incomplete && code == 204) return RelayExport::IncompleteList;
    if (sentList) return "Relay up to date. Titles shared.";
    if (step == Step::Share && code == 204) return "No deliveries. Title sharing needs attention.";
    if (code == 204) return *after ? "No other items. First is still waiting." : "Relay is up to date.";
    if (code >= 500) return "Relay is unavailable. Try again later.";
    if (code == 429) return "Too many checks. Wait before retrying.";
    if (pending == Failed) return "Could not save. Check card space and file format.";
    switch (step.load()) {
      case Step::Wifi: return "Could not join Wi-Fi. Check Menu > Wi-Fi.";
      case Step::Time: return "Clock unavailable. Set the time in Folio.";
      case Step::Connect: return "Wi-Fi joined. Could not connect securely to Relay.";
      case Step::Queue: return "No usable queue reply. Check the Relay server.";
      case Step::File: return "Could not download or verify the file. Retry or try next.";
      default: return "Save incomplete. Check the card and retry.";
    }
  }
  template <class Connection>
  int fetch(Connection& link, uint32_t now = 0) {
    auto read = [&](uint8_t* data, unsigned n) { return link.read(data, n); };
    auto share = [&](unsigned rev = 0) -> int {
      step = Step::Share;
      if (!outgoing.send(link, config, now, rev)) return 0;
      RelayResponse result;
      const int code = result.headers(read);
      sentList = code == 204 && !outgoing.backup;
      return code;
    };
    if (explicitShare) return share();
    char delivery[128]{};
    // One origin, sequential requests. Both callers consume the exact
    // authenticated body before another request can use the socket.
    bool reuse = false;
    auto request = [&](const char* path, bool ack, RelayResponse& response) {
      char header[640];
      int n = snprintf(header, sizeof(header),
                       "%s %s HTTP/1.1\r\nHost: %s\r\nAuthorization: Bearer "
                       "%s\r\nAccept-Encoding: identity\r\n"
                       "Connection: %s\r\n%s%s\r\n",
                       ack ? "POST" : "GET", path, config.origin + 8, config.token,
                       ack ? "close" : "keep-alive", delivery, ack ? "Content-Length: 0\r\n" : "");
      if (n < 1 || unsigned(n) >= sizeof(header)) return 0;
      for (;;) {
        const bool shared = reuse;
        reuse = false;
        if (link.send(config.origin + 8, header, n, shared)) {
          if (step == Step::Connect) step = Step::Queue;
          const int code = response.headers(read);
          if (response.started) {
            reuse = code == 200 && response.reusable;
            return code;
          }
        }
        // A proxy can silently retire an idle connection. Only the file
        // GET can restart once, before any response bytes. Never replay ACK.
        if (!shared || ack) return 0;
      }
    };
    RelayResponse next, payload, receipt;
    if (*after) snprintf(delivery, sizeof(delivery), "X-Folio-After: %s\r\n", after);
    step = Step::Connect;
    if (reading && reading->manual) {
      step = Step::Reading;
      return reading->sync<RelayResponse>(link, config, false);
    }
    if (browsing) {
      int code = request("/v1/reader/books", false, next);
      if (code != 200) return code == 204 ? 0 : code;
      return catalogue(read, next.length) ? 200 : 0;
    }
    const bool normal = !*after && !requested[0] && !deliveryOnly;
    auto& local = booksMode;
    if (normal && local.pending != BookMode::Unknown) {
      step = Step::Settings;
      snprintf(delivery, sizeof(delivery), "X-Folio-Book-Mode: %s\r\nX-Folio-Revision: %u\r\n",
               modeWire(local.pending), unsigned(local.remote.revision));
      RelayResponse update;
      const int code = request("/v1/reader/book-sync", true, update);
      if (code == 409) changedElsewhere = true;
      else if (code != 204 || update.deliveryOnly || !local.accepts(update.policy) ||
               update.policy.mode != local.pending || !update.policy.revision)
        return code == 204 ? 0 : code;
      else {
        observed = update.policy;
        applied = true;
        local.observe(observed, true);
      }
      step = Step::Queue;
      delivery[0] = 0;
    }
    if (normal && local.approved() && local.remote.revision)
      snprintf(delivery, sizeof(delivery), "X-Folio-Book-Applied: %u\r\n", unsigned(local.remote.revision));
    char chosen[64];
    if (requested[0]) snprintf(chosen, sizeof(chosen), "/v1/reader/request/%s", requested);
    int result = requested[0] ? request(chosen, true, next) : request("/v1/reader/next", false, next);
    deliveryOnly |= next.deliveryOnly;
    if (result == 204 && deliveryOnly) return result;
    if (next.legacyBooks && !local.remote.revision && next.policy.mode != BookMode::All) next.policy = {};
    if (normal && !deliveryOnly && (result == 200 || result == 204) && local.accepts(next.policy))
      observed = next.policy;
    // Never let a pending edit or a stale grant send data. Incoming deliveries
    // have priority over reading updates, queued books and the automatic scan.
    if (result == 204 && normal) {
      if (local.remote.revision && (!local.accepts(next.policy) || next.legacyBooks)) {
        changedElsewhere = true;
        return 409;
      }
      const bool fresh = local.accepts(next.policy) && next.policy.revision && !changedElsewhere &&
                         next.policy.mode <= local.consent;
      const bool legacy = !local.remote.revision && !next.policy.revision && !changedElsewhere;
      const bool titles = fresh ? next.policy.mode >= BookMode::Titles : legacy && legacyTitles;
      const bool selected = fresh ? next.policy.mode >= BookMode::Selected : legacy;
      bool keep = next.reusable;
      delivery[0] = 0;
      if (outgoing.active && outgoing.backup && selected) return share();
      if (outgoing.active && !outgoing.backup && titles) {
        const int code = share(fresh ? next.policy.revision : 0);
        if (fresh && code != 204) return code;
        keep = false;
      }
      if (reading) {
        step = Step::Reading;
        readingCode = reading->sync<RelayResponse>(link, config, keep);
        if (readingCode != 204 && (!fresh || next.policy.mode != BookMode::All || !mirror.total ||
            reading->deliveryOnly || (readingCode != 403 && readingCode != 409))) return readingCode;
        keep = false;
      }
      if (fresh && selected && next.removed && !deliveryOnly) {
        RelayResponse changes;
        reuse = keep;
        const int status = request("/v1/reader/removals", false, changes);
        if (status != 200 || changes.length != next.removed * 128 || !archive.receive(link, changes.length)) {
          archive.issue = true;
          return 0;
        }
        if (archive.moved) return 204;  // Re-index before another backup scan.
        keep = false;
      }
      if (fresh && next.policy.mode == BookMode::All && mirror.total) {
        step = Step::Mirror;
        RelayResponse shelf;
        reuse = keep;
        int code = request("/v1/reader/books", false, shelf);
        if (code != 200) return code == 204 ? 0 : code;
        if (shelf.deliveryOnly || !catalogue(read, shelf.length)) return 0;
        return mirror.run<RelayResponse>(link, config, list, next.policy.revision, now);
      }
      if (changedElsewhere) return 409;
    }
    if (result != 200) return result;
    char json[128];
    if (next.length > sizeof(json) || !read(reinterpret_cast<uint8_t*>(json), next.length) ||
        !item.identify(json, next.length) || (requested[0] && strcmp(requested, item.id)))
      return 0;
    // An older server may ignore the hint. Do not download the same failed
    // item again in response to an explicit request for something else.
    if (!strcmp(after, item.delivery)) return -2;
    offered = true;
    // Keep the exact queue entry from /next for both requests. A late receipt
    // must never clear a later send of this same library item.
    snprintf(delivery, sizeof(delivery), "X-Folio-Delivery: %s\r\n", item.delivery);
    char path[72];
    snprintf(path, sizeof(path), "/v1/reader/items/%s", item.id);
    step = Step::File;
    result = request(path, false, payload);
    if (result != 200) return result == 204 ? 0 : result;
    auto handoff = [&](const uint8_t* p, unsigned n) {
      if (p) memcpy(block.get(), p, n);
      pending = n;
      while (pending == n)
        if (!link.wait()) return false;
      return pending == (p ? 0 : Saved);
    };
    if (!item.receive(config, payload.length, read, handoff)) return 0;
    step = Step::Save;
    if (!handoff(nullptr, Commit)) return 0;
    step = Step::Receipt;
    strcat(path, "/ack");
    const int acknowledged = request(path, true, receipt);
    // The durable delivery and its ACK stand even if the optional bookmark
    // comparison fails. The newly saved path may not be indexed until finish().
    if (acknowledged == 204 && !deliveryOnly && !receipt.deliveryOnly && book() &&
        reading && reading->incoming(published, item.digest, item.bytes)) {
      step = Step::Reading;
      readingCode = reading->sync<RelayResponse>(link, config, false);
    }
    return acknowledged;
  }
};

#ifdef ARDUINO
template <class TLS>
class RelayTLS {
  std::optional<TLS> tls;
  int lastConnectError = 0;
  std::atomic<bool>& cancel;
  const uint32_t since = millis();
  const uint32_t lifetime;
  bool active() const { return !cancel && millis() - since < lifetime; }

 public:
  explicit RelayTLS(std::atomic<bool>& stop, uint32_t limit = 180000) : cancel(stop), lifetime(limit) {}
  bool wait() {
    delay(2);
    return active();
  }
  bool memoryFailure() const { return lastConnectError == MBEDTLS_ERR_SSL_ALLOC_FAILED; }
  bool send(const char* host, const char* header, unsigned n, bool reuse) {
    lastConnectError = 0;
    if (!active()) return false;
    if (reuse && tls && tls->connected() && tls->available() == 0)
      return tls->write(reinterpret_cast<const uint8_t*>(header), n) == n;
    tls.emplace();
    tls->setCACertBundle(_binary_x509_crt_bundle_start,
                         _binary_x509_crt_bundle_end - _binary_x509_crt_bundle_start);
    tls->setHandshakeTimeout(15);
    // DatedClient checks the CA chain, hostname and certificate dates on
    // this exact connection. Never follow a redirect or retry in plaintext.
    if (!active()) return false;
    if (!tls->connect(host, 443, 9000)) {
      char summary[32]{};
      lastConnectError = tls->lastError(summary, sizeof(summary));
      if (Serial)
        Serial.printf("relay connect error=%d free=%u largest=%u\n", lastConnectError,
                      unsigned(ESP.getFreeHeap()), unsigned(ESP.getMaxAllocHeap()));
      return false;
    }
    return active() && tls->write(reinterpret_cast<const uint8_t*>(header), n) == n;
  }
  bool write(const uint8_t* data, unsigned n) {
    while (n && active()) {
      auto sent = tls->write(data, std::min(n, 4096u));
      if (!sent || sent > n) return false;
      data += sent;
      n -= sent;
    }
    return !n;
  }
  bool read(uint8_t* data, unsigned n) {
    auto last = millis();
    while (n && active() && millis() - last < 14000) {
      int available = tls->available();
      if (available <= 0) {
        if (!tls->connected() || !wait()) break;
        continue;
      }
      int got = tls->read(data, std::min<unsigned>(n, available));
      if (got < 1) return false;
      data += got;
      n -= got;
      last = millis();
    }
    return !n;
  }
};
#endif
}  // namespace core
