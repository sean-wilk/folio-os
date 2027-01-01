#pragma once
#include "Relay.h"
#include <atomic>
#ifdef ARDUINO
#include <esp_random.h>
#else
#include <openssl/rand.h>
#endif

namespace core {
// Networking never touches the card. The UI thread services one bounded
// read at a time while the Wi-Fi task hashes, seals and writes each record.
class RelayExport {
 public:
  struct Sha {
#ifdef ARDUINO
    mbedtls_sha256_context ctx;
    Sha() { mbedtls_sha256_init(&ctx); }
    ~Sha() { mbedtls_sha256_free(&ctx); }
    bool begin() { return !mbedtls_sha256_starts(&ctx, 0); }
    bool add(const void* p, unsigned n) { return !mbedtls_sha256_update(&ctx, (const uint8_t*)p, n); }
    bool end(uint8_t* out) { return !mbedtls_sha256_finish(&ctx, out); }
#else
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    ~Sha() { EVP_MD_CTX_free(ctx); }
    bool begin() { return ctx && EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) == 1; }
    bool add(const void* p, unsigned n) { return EVP_DigestUpdate(ctx, p, n) == 1; }
    bool end(uint8_t* out) { return EVP_DigestFinal_ex(ctx, out, nullptr) == 1; }
#endif
  };
 private:
  static bool randomBytes(uint8_t* buf, unsigned n) {
#ifdef ARDUINO
    // Called only during an active Wi-Fi connection.
    esp_fill_random(buf, n);
    return true;
#else
    return RAND_bytes(buf, n) == 1;
#endif
  }

 public:
  static bool encrypt(const uint8_t* key, const uint8_t* aad, const uint8_t* data, unsigned n, uint8_t* out,
                      unsigned associated = 44) {
    if (!randomBytes(out, 12)) return false;
    auto* cipher = out + 12;
    auto* tag = cipher + n;
#ifdef ARDUINO
    mbedtls_gcm_context c;
    mbedtls_gcm_init(&c);
    bool ok = !mbedtls_gcm_setkey(&c, MBEDTLS_CIPHER_ID_AES, key, 256) &&
              !mbedtls_gcm_crypt_and_tag(&c, MBEDTLS_GCM_ENCRYPT, n, out, 12, aad, associated, data, cipher,
                                         16, tag);
    mbedtls_gcm_free(&c);
#else
    auto* c = EVP_CIPHER_CTX_new();
    int len = 0;
    bool ok = c && EVP_EncryptInit_ex(c, EVP_aes_256_gcm(), nullptr, key, out) == 1 &&
              EVP_EncryptUpdate(c, nullptr, &len, aad, associated) == 1 &&
              EVP_EncryptUpdate(c, cipher, &len, data, n) == 1 && len == int(n) &&
              EVP_EncryptFinal_ex(c, tag, &len) == 1 && len == 0 &&
              EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, 16, tag) == 1;
    EVP_CIPHER_CTX_free(c);
#endif
    return ok;
  }

 private:
  static constexpr unsigned Block = RelayItem::Block, MaxList = 65536 - 32;
  HalMemory::PsramBuffer plain;
  BookFile book;
  unsigned length = 0, offset = 0;
  std::atomic<int> request{0};
  char title[49]{};
  uint8_t approved[32]{};
  bool queued = false;
  template <class Link>
  bool readBlock(Link& link, unsigned pos, unsigned n) {
    offset = pos;
    request = int(n);
    while (request > 0)
      if (!link.wait()) return false;
    return request == 0;
  }
  template <class Link>
  bool start(Link& link, const RelayConfig& cfg, const char* path, unsigned n, unsigned rev) {
    char hdr[850], grant[64]{};
    if (rev) snprintf(grant, sizeof(grant), "X-Folio-Book-Applied: %u\r\n", rev);
    const int size =
        snprintf(hdr, sizeof(hdr),
                 "PUT %s HTTP/1.1\r\nHost: %s\r\nAuthorization: Bearer "
                 "%s\r\nAccept-Encoding: identity\r\n"
                 "Content-Type: application/octet-stream\r\nContent-Length: "
                 "%u\r\nConnection: close\r\n%s%s\r\n",
                 path, cfg.origin + 8, cfg.token, n, grant,
                 backup ? "X-Folio-Kind: epub\r\nX-Folio-Stored: 1\r\nX-Folio-Queue: 0\r\n" : "");
    return size > 0 && unsigned(size) < sizeof(hdr) && link.send(cfg.origin + 8, hdr, size, false);
  }
  // Preserve complete UTF-8 characters and never include a directory.
  static void label(char* dst, unsigned cap, const char* name) {
    unsigned n = 0;
    for (const auto* p = (const uint8_t*)name; *p;) {
      unsigned bytes = *p < 128                 ? 1
                       : *p >= 194 && *p <= 223 ? 2
                       : *p >= 224 && *p <= 239 ? 3
                       : *p >= 240 && *p <= 244 ? 4
                                                : 0;
      if (!bytes) {
        ++p;
        continue;
      }
      bool ok = true;
      for (unsigned i = 1; i < bytes; i++)
        if ((p[i] & 192) != 128) {
          ok = false;
          break;
        }
      if (!ok) {
        ++p;
        continue;
      }
      if (n + bytes >= cap) break;
      if ((*p >= 32 && *p != 127 && *p != '"' && *p != '\\') && !(*p == 194 && p[1] < 160) &&
          !(*p == 224 && p[1] < 160) && !(*p == 237 && p[1] >= 160) && !(*p == 240 && p[1] < 144) &&
          !(*p == 244 && p[1] >= 144) &&
          !(*p == 226 &&
            ((p[1] == 128 && p[2] >= 168 && p[2] <= 174) || (p[1] == 129 && p[2] >= 166 && p[2] <= 169)))) {
        memcpy(dst + n, p, bytes);
        n += bytes;
      }
      p += bytes;
    }
    dst[n] = 0;
    if (n > 5 && !strcasecmp(dst + n - 5, ".epub")) dst[n - 5] = 0;
    if (!dst[strspn(dst, " ")]) strcpy(dst, "Book");
  }

 public:
  bool active = false, backup = false;
  char digest[65]{};
  bool changed = false;
  bool incomplete = false;
  static constexpr const char* IncompleteList = "Title list incomplete. No titles sent.";
  // Deduplication is local. Only an acknowledged snapshot on the exact
  // same reader link can suppress publication on a later warm wake.
  struct Revision {
    uint8_t bytes[32]{};
    bool valid = false;
    bool matches(const Revision& other) const {
      return valid && other.valid && !memcmp(bytes, other.bytes, sizeof(bytes));
    }
  } revision;
  static bool binding(const RelayConfig& cfg, uint8_t* out) {
    Sha hash;
    return hash.begin() && hash.add(cfg.origin, strlen(cfg.origin)) && hash.add(cfg.token, 64) &&
           hash.add(cfg.key, 32) && hash.end(out);
  }
  void close() {
    book.close();
    plain.reset();
    active = backup = queued = changed = incomplete = false;
    revision = {};
    digest[0] = 0;
    length = 0;
    request = 0;
  }
  void poll() {
    int n = request.load();
    if (n > 0) request = book.readAt(offset, plain.get(), n) == n ? 0 : -1;
  }
  bool prepareBook(const char* path, const char* name, const uint8_t* expected = nullptr) {
    close();
    auto ext = strrchr(path, '.');
    if (!ext || strcasecmp(ext, ".epub") || !book.open(path) || book.size() > BookJob::Max) {
      close();
      return false;
    }
    plain = HalMemory::allocatePsram(Block);
    if (!plain || book.size() < 4 || book.readAt(0, plain.get(), 4) != 4 ||
        memcmp(plain.get(), "PK\003\004", 4)) {
      close();
      return false;
    }
    label(title, sizeof(title), name);
    length = book.size();
    if (expected) {
      memcpy(approved, expected, sizeof(approved));
      queued = true;
    }
    active = backup = true;
    return true;
  }
  bool prepareList(const Library& lib, const RelayConfig& cfg) {
    close();
    // FCS1 is a whole-list replacement. A truncated list must never
    // supersede a complete one, even on an explicit refresh.
    if (lib.incomplete() || lib.count() > 500) {
      incomplete = true;
      return false;
    }
    plain = HalMemory::allocatePsram(MaxList);
    if (!plain) return false;
    auto* text = (char*)plain.get();
    strcpy(text, "FCS1|0\n");
    length = 7;
    for (int i = 0; i < lib.count(); i++) {
      char name[192];
      label(name, sizeof(name), lib.name(i));
      // Keep legacy fields parseable, but places now require their own grant.
      const int n =
          snprintf(text + length, MaxList - length, "%u|0|0|%s\n", unsigned(lib.openedRank(i)), name);
      if (n < 0 || unsigned(n) >= MaxList - length) {
        close();
        incomplete = true;
        return false;
      }
      length += n;
    }
    Sha hash;
    uint8_t stamp[32];
    if (!binding(cfg, stamp) || !hash.begin() || !hash.add(stamp, sizeof(stamp)) ||
        !hash.add(plain.get(), length) || !hash.end(revision.bytes)) {
      close();
      return false;
    }
    revision.valid = true;
    active = true;
    return true;
  }
  template <class Link>
  bool hashBook(Link& link, uint8_t* first) {
    if (!backup || !active) return false;
    Sha hash;
    if (!hash.begin()) return false;
    for (unsigned at = 0; at < length; at += Block) {
      unsigned n = std::min(Block, length - at);
      if (!readBlock(link, at, n) || !hash.add(plain.get(), n)) return false;
    }
    return hash.end(first);
  }
  template <class Link>
  bool send(Link& link, const RelayConfig& cfg, uint32_t now, unsigned rev = 0, const uint8_t* verified = nullptr) {
    if (!active) return false;
    auto wire = HalMemory::allocatePsram(backup ? Block + 28 : length + 32);
    if (!wire) return false;
    auto* out = wire.get();
    if (!backup) {
      uint8_t aad[44] = "folio.classic.shelf/1";
      memcpy(out, "FCS1", 4);
      return encrypt(cfg.key, aad, plain.get(), length, out + 4) &&
             start(link, cfg, "/v1/reader/card", length + 32, rev) && link.write(out, length + 32);
    }
    Sha hash;
    uint8_t first[32], check[32];
    if (!now) return false;
    if (verified) memcpy(first, verified, 32);
    else if (!hashBook(link, first)) return false;
    // Recheck the whole selected file before starting a queued PUT. An SD
    // card may have been edited or replaced between the review and this wake.
    if (queued && memcmp(first, approved, sizeof(approved))) {
      changed = true;
      return false;
    }
    char id[33], path[68];
    for (unsigned i = 0; i < 32; i++) snprintf(digest + 2 * i, 3, "%02x", first[i]);
    // A stable, library-scoped ID prevents duplicate backups on a retry.
    if (!hash.begin() || !hash.add("folio.reader.backup/1", 21) || !hash.add(cfg.key, 32) ||
        !hash.add(first, 32) || !hash.end(check))
      return false;
    for (unsigned i = 0; i < 16; i++) snprintf(id + 2 * i, 3, "%02x", check[i]);
    snprintf(path, sizeof(path), "/v1/reader/backup/%s", id);
    uint8_t aad[44]{};
    memcpy(aad, id, 32);
    memcpy(aad + 32, "FOL1", 4);
    for (unsigned i = 0; i < 4; ++i) aad[39 - i] = length >> (8 * i);
    int used = snprintf((char*)plain.get(), 1024,
                        "{\"kind\":\"epub\",\"title\":\"%s\",\"author\":\"\","
                        "\"bytes\":%u,\"sha256\":\"%s\",\"at\":%u000}",
                        title, length, digest, unsigned(now));
    if (used <= 0 || used >= 1024) return false;
    memset(plain.get() + used, ' ', 1024 - used);
    if (!encrypt(cfg.key, aad, plain.get(), 1024, out) ||
        !start(link, cfg, path, 1060 + length + 28 * ((length + Block - 1) / Block), rev) ||
        !link.write(aad + 32, 8) || !link.write(out, 1052) || !hash.begin())
      return false;
    for (unsigned at = 0, i = 1; at < length; at += Block, ++i) {
      unsigned n = std::min(Block, length - at);
      aad[42] = i >> 8;
      aad[43] = i;
      if (!readBlock(link, at, n) || !hash.add(plain.get(), n) ||
          (at + n == length && (!hash.end(check) || memcmp(first, check, 32))) ||
          !encrypt(cfg.key, aad, plain.get(), n, out) || !link.write(out, n + 28))
        return false;
    }
    return true;
  }
};
}  // namespace core
