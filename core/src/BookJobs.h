#pragma once
#include "CardSnapshot.h"
#include "Records.h"
#include "Library.h"
#ifdef ARDUINO
#include <mbedtls/sha256.h>
#elif __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif

namespace core {
struct BookJob {
  static constexpr unsigned Max = 16 * 1024 * 1024;
  static constexpr const char* Face1 = "7fb917c89019896d0b52ee84b7cbb3304c18cb90b19a62f5e32712bd23e97669";
  static constexpr const char* Face2 = "48e6c5d5ad1d01599d374ecb817e15890d1feb3b8a3a88e527d44c90389e1f06";
  static const char* faceFile(int face) { return face == 1 ? "/Folio/Atkinson.ttf" : "/Folio/Crimson.ttf"; }
  static const char* faceName(int face) {
    return face == 1 ? "Atkinson Hyperlegible" : face == 2 ? "Crimson Text" : "Folio default";
  }
  char title[80]{}, url[1153]{}, digest[65]{}, key[65]{};
  uint32_t bytes = 0;
  uint8_t attempts = 0, face = 0;
  static bool hex(const char* s) { return strlen(s) == 64 && strspn(s, "0123456789abcdef") == 64; }
  static bool address(const char* s, bool local) {
    if (!s || strlen(s) > 1152 || strpbrk(s, "\\#@ \r\n\t")) return false;
    for (auto p = s; *p; p++)
      if ((unsigned char)*p < 33 || (unsigned char)*p > 126) return false;
    if (local) {
      unsigned a, b, c, d, port;
      int n = 0;
      if (sscanf(s, "http://%3u.%3u.%3u.%3u:%5u/%n", &a, &b, &c, &d, &port, &n) != 5 || !n || !hex(s + n))
        return false;
      return (a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168)) && b < 256 && c < 256 &&
             d < 256 && port >= 1024 && port <= 65535;
    }
    if (strncmp(s, "https://", 8)) return false;
    const char* host = s + 8;
    auto slash = strchr(host, '/');
    if (!slash || slash - host > 253 || slash - host < 4 || !isalpha(slash[-1])) return false;
    auto dot = strchr(host, '.');
    if (!dot || dot >= slash - 2 || dot == host) return false;
    for (auto p = host; p < slash; p++)
      if (!isalnum(*p) && *p != '-' && *p != '.') return false;
    return true;
  }
  bool valid(bool nearby = false) const {
    return title[79] == 0 && url[1152] == 0 && digest[64] == 0 && key[64] == 0 && title[0] && bytes &&
           bytes <= Max && hex(digest) && (!key[0] || hex(key)) &&
           (nearby ? (!face && !key[0] && !url[0]) : address(url, key[0])) &&
           strspn(title, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ._()-") ==
               strlen(title) &&
           title[0] != '.' && face < 3 &&
           (!face || (bytes <= 200000 && !strcmp(digest, face == 1 ? Face1 : Face2)));
  }
  bool parse(const uint8_t* data, unsigned len, bool* handoff = nullptr) {
    if (!len || len > 2048) return false;
    folio::Packet doc;
    if (!doc.parse((const char*)data, len)) return false;
    auto root = doc.root();
    if (handoff) *handoff = root["handoff"].as<bool>();
    auto get = [&](const char* k, auto& field) {
      auto v = root[k].as<JsonString>();
      if (!v || v.size() >= sizeof(field) || strlen(v.c_str()) != v.size()) return false;
      memcpy(field, v.c_str(), v.size() + 1);
      return true;
    };
    if (!root["bytes"].is<uint32_t>() || !root["face"].is<uint8_t>()) return false;
    bytes = root["bytes"].as<uint32_t>();
    face = root["face"].as<uint8_t>();
    attempts = 0;
    return get("title", title) && get("url", url) && get("sha", digest) && get("key", key) && valid();
  }
  void destination(char* name) const {
    if (face)
      snprintf(name, 144, "%s", faceFile(face));
    else
      snprintf(name, 144, "/Books/%s - %.12s.epub", title, digest);
  }
  static bool verified(const char* file, const char* digest, unsigned size) {
    HalFile f;
    if (!f.open(file, false) || f.isDirectory() || f.fileSize64() != size) return false;
    uint8_t sum[32], buf[1024];
#ifdef ARDUINO
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    bool ok = mbedtls_sha256_starts(&c, 0) == 0;
#elif __APPLE__
    CC_SHA256_CTX c;
    bool ok = CC_SHA256_Init(&c);
#else
    SHA256_CTX c;
    bool ok = SHA256_Init(&c);
#endif
    while (size && ok) {
      unsigned n = std::min<unsigned>(size, sizeof(buf));
      ok = f.read(buf, n) == int(n);
      size -= n;
#ifdef ARDUINO
      ok = ok && mbedtls_sha256_update(&c, buf, n) == 0;
#elif __APPLE__
      ok = ok && CC_SHA256_Update(&c, buf, n);
#else
      ok = ok && SHA256_Update(&c, buf, n);
#endif
    }
#ifdef ARDUINO
    ok = ok && mbedtls_sha256_finish(&c, sum) == 0;
    mbedtls_sha256_free(&c);
#elif __APPLE__
    ok = ok && CC_SHA256_Final(sum, &c);
#else
    ok = ok && SHA256_Final(sum, &c);
#endif
    if (!ok) return false;
    char value[65];
    for (int i = 0; i < 32; ++i) snprintf(value + 2 * i, 3, "%02x", sum[i]);
    return !strcmp(value, digest);
  }
  bool commit(const char* tmp, bool nearby = false) const {
    if (!valid(nearby) || !verified(tmp, digest, bytes)) return false;
    char name[144];
    destination(name);
    if (Storage.exists(name)) return verified(name, digest, bytes);
#if FOLIO_DAILY
    if (!face) Library::clearDelivery(name);
#endif
    if (!face) {
      if (!Storage.ensureDirectoryExists("/Books")) return false;
      BookFile f;
      if (!f.open(tmp)) return false;
      auto catalog = HalMemory::allocatePsram(512 * 1024), scratch = HalMemory::allocatePsram(768 * 1024);
      if (!catalog || !scratch) return false;
      fb::Arena a, b;
      a.init(catalog.get(), 512 * 1024);
      b.init(scratch.get(), 768 * 1024);
      fb::Book book;
      if (book.open(f, a, b) != Status::Ok || !book.spineCount()) return false;
    }
#ifdef ARDUINO
    return SdMan.replaceFile(tmp, name);
#else
    return !std::rename((Storage.mount + tmp).c_str(), (Storage.mount + name).c_str());
#endif
  }
};

class BookJobs {
  static constexpr int Capacity = 12;
  struct Info {
    char title[80]{}, digest[65]{};
    uint8_t tries = 0;
    bool local = false;
  };
  Info slots[Capacity]{};
  unsigned serial[Capacity]{}, generation = 0;
  int current = -1;
  static bool record(int i, folio::Record<BookJob>& r, BookJob& j) {
    char id[22];
    snprintf(id, sizeof(id), "download_%d", i);
    return r.load(id, 1, j) && j.valid();
  }
  bool store(int i, const BookJob& j) {
    folio::Record<BookJob> r;
    BookJob old;
    record(i, r, old);
    // Short-lived Wi-Fi credentials never go on the removable card.
    if (j.key[0]) {
      if (!local) local = HalMemory::allocatePsram(sizeof(BookJob) * Capacity);
      if (!local || !r.save(BookJob{})) return false;
      memcpy(local.get() + i * sizeof(BookJob), &j, sizeof(j));
    } else {
      if (!r.save(j)) return false;
      if (local) memset(local.get() + i * sizeof(BookJob), 0, sizeof(j));
    }
    serial[i] = ++generation;
    auto& s = slots[i];
    strcpy(s.title, j.title);
    strcpy(s.digest, j.digest);
    s.tries = j.attempts;
    s.local = j.key[0] != 0;
    return true;
  }
  HalMemory::PsramBuffer local;

 public:
  BookJob active;
  unsigned progress = 0;
  bool requested = false, scan = false;
  char message[88] = "Share an EPUB or a font from Android.";
  void begin() {
    for (int i = 0; i < Capacity; i++) {
      BookJob j;
      folio::Record<BookJob> r;
      if (record(i, r, j)) {
        serial[i] = ++generation;
        strcpy(slots[i].title, j.title);
        strcpy(slots[i].digest, j.digest);
        slots[i].tries = j.attempts;
      }
    }
  }
  int count() const {
    int n = 0;
    for (auto& s : slots) n += s.title[0] != 0;
    return n;
  }
  bool busy() const { return current >= 0; }
  int slot(int row) const {
    for (int i = 0; i < Capacity; i++)
      if (slots[i].title[0] && row-- == 0) return i;
    return -1;
  }
  const char* title(int row) const {
    int n = slot(row);
    return n < 0 ? "" : slots[n].title;
  }
  const char* status(int row) const {
    int n = slot(row);
    return n < 0                 ? ""
           : n == current        ? "Downloading"
           : slots[n].tries >= 3 ? "Retry needed"
           : slots[n].local      ? "Keep phone nearby"
           : slots[n].tries      ? "Will retry"
                                 : "Waiting for Wi-Fi";
  }
  unsigned ticket(int row) const {
    int i = slot(row);
    return i >= 0 ? serial[i] : 0;
  }
  bool clear(int row) {
    int i = slot(row);
    return i >= 0 && i != current && store(i, BookJob{});
  }
  void retry() {
    for (int i = 0; i < Capacity; i++) slots[i].tries = 0;
    requested = true;
  }
  const char* accept(const uint8_t* data, unsigned n, unsigned* preferred = nullptr) {
    BookJob j;
    bool foreground = false;
    if (preferred) *preferred = 0;
    if (!j.parse(data, n, &foreground)) return "invalid";
    int next = -1;
    for (int i = 0; i < Capacity; i++) {
      if (!slots[i].title[0]) {
        if (next < 0) next = i;
        continue;
      }
      BookJob old;
      folio::Record<BookJob> r;
      if (slots[i].local)
        memcpy(&old, local.get() + i * sizeof(BookJob), sizeof(old));
      else if (!record(i, r, old))
        continue;
      if (!strcmp(j.digest, old.digest)) {
        if (i == current) return "queued";
        next = i;
        break;
      }
    }
    if (next < 0) return "full";
    if (!store(next, j)) return "card";
    if (foreground && preferred) *preferred = serial[next];
    snprintf(message, sizeof(message), "Queued for Wi-Fi. See Read > Reading tools.");
    requested = true;
    return "queued";
  }
  int waiting(const char* digest) const {
    for (int i = 0; i < Capacity; ++i)
      if (slots[i].title[0] && !strcmp(digest, slots[i].digest)) return i;
    return -1;
  }
  bool cancel(const char* digest) {
    const int i = waiting(digest);
    return i < 0 || (i != current && store(i, BookJob{}));
  }
  // A phone receipt must never refer to a neighbouring job, even when the
  // original slot was cancelled and reused during the radio switch.
  bool take(unsigned preferred = 0) {
    if (busy()) return false;
    for (int pass = 0; pass < 2; pass++)
      for (int i = 0; i < Capacity; i++) {
        if ((preferred && serial[i] != preferred) || !slots[i].title[0] || slots[i].tries >= 3 ||
            slots[i].local != (pass == 0))
          continue;
        folio::Record<BookJob> r;
        if (slots[i].local)
          memcpy(&active, local.get() + i * sizeof(BookJob), sizeof(active));
        else if (!record(i, r, active))
          continue;
        active.attempts = slots[i].tries;
        current = i;
        progress = 0;
        return true;
      }
    return false;
  }
  void finish(bool ok, const char* reason) {
    if (!busy()) return;
    if (!ok) ++active.attempts;
    if (!store(current, ok ? BookJob{} : active)) reason = "Check card. Could not update queue.";
    snprintf(message, sizeof(message), "%s", reason);
    if (ok && !active.face) scan = true;
    current = -1;
    active = {};
    requested = ok && count();
  }
};
}  // namespace core
