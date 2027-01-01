#pragma once
#include "BookShelf.h"
#include "Inbox.h"
#include "RelayLink.h"
#ifdef ARDUINO
#include <mbedtls/gcm.h>
#else
#include <openssl/evp.h>
#endif

namespace core {
struct RelayItem {
  static constexpr unsigned Block = 16384, Manifest = 1024, Overhead = 28;
  static constexpr const char* Stage = "/Folio/relay.part";
  char id[33]{}, delivery[33]{}, title[145]{}, author[145]{}, source[49]{}, digest[65]{};
  int64_t at = 0;
  bool article = false;
  unsigned bytes = 0;

  bool identify(const char* data, unsigned n) {
    folio::Packet doc;
    return n <= 128 && doc.parse(data, n) && doc.root().size() == 2 &&
           RelayConfig::copy(doc.root()["id"], id) && strspn(id, RelayConfig::Hex) == 32 &&
           RelayConfig::copy(doc.root()["delivery"], delivery) && strspn(delivery, RelayConfig::Hex) == 32;
  }
  bool manifest(const uint8_t* data) {
    folio::Packet doc;
    if (!doc.parse(reinterpret_cast<const char*>(data), Manifest)) return false;
    auto v = doc.root();
    char kind[8]{};
    if ((v.size() != 6 && v.size() != 7) || !RelayConfig::copy(v["kind"], kind) || !v["bytes"].is<uint32_t>() ||
        v["bytes"].as<uint32_t>() != bytes || !v["at"].is<int64_t>() || (at = v["at"].as<int64_t>()) <= 0 ||
        !folio::line(v["title"], 48) || !folio::line(v["author"], 48, true) ||
        !RelayConfig::copy(v["title"], title) || !RelayConfig::copy(v["author"], author) ||
        !RelayConfig::copy(v["sha256"], digest) || !BookJob::hex(digest))
      return false;
    article = !strcmp(kind, "article");
    *source = 0;
    // Optional display credit in 1.6. A publisher is never a fetch address.
    if (v.size() == 7 &&
        (!article || !RelayConfig::copy(v["source"], source) || !StoryIndex::Item::publisher(source)))
      return false;
    return article ? bytes <= 200000 : !strcmp(kind, "epub");
  }
  // Record authentication binds the opaque ID, the length and the block's position.
  // The host harness uses OpenSSL against the same wire bytes as mbedTLS on Classic.
  static bool decrypt(const uint8_t* key, const uint8_t* aad, const uint8_t* record, unsigned n, uint8_t* out,
                      unsigned associated = 44) {
    const auto* cipher = record + 12;
    const auto* tag = cipher + n;
#ifdef ARDUINO
    mbedtls_gcm_context c;
    mbedtls_gcm_init(&c);
    bool ok = !mbedtls_gcm_setkey(&c, MBEDTLS_CIPHER_ID_AES, key, 256) &&
              !mbedtls_gcm_auth_decrypt(&c, n, record, 12, aad, associated, tag, 16, cipher, out);
    mbedtls_gcm_free(&c);
#else
    auto* c = EVP_CIPHER_CTX_new();
    int len = 0;
    bool ok = c && EVP_DecryptInit_ex(c, EVP_aes_256_gcm(), nullptr, key, record) == 1 &&
              EVP_DecryptUpdate(c, nullptr, &len, aad, associated) == 1 &&
              EVP_DecryptUpdate(c, out, &len, cipher, n) == 1 && len == int(n) &&
              EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, 16, const_cast<uint8_t*>(tag)) == 1 &&
              EVP_DecryptFinal_ex(c, out + n, &len) == 1 && len == 0;
    EVP_CIPHER_CTX_free(c);
#endif
    return ok;
  }
  // read() must fill the exact span. A write acknowledges one authenticated block.
  template <class Read, class Write>
  bool receive(const RelayConfig& config, unsigned length, Read read, Write write) {
    uint8_t aad[44]{};
    memcpy(aad, id, 32);
    if (!read(aad + 32, 8) || memcmp(aad + 32, "FOL1", 4)) return false;
    bytes = uint32_t(aad[36]) << 24 | uint32_t(aad[37]) << 16 | uint32_t(aad[38]) << 8 | aad[39];
    if (!bytes || bytes > BookJob::Max ||
        length != 8 + Manifest + bytes + Overhead * (1 + (bytes + Block - 1) / Block))
      return false;
    auto record = HalMemory::allocatePsram(Block + Overhead);
    auto plain = HalMemory::allocatePsram(Block + 16);
    if (!record || !plain) return false;
    unsigned left = bytes;
    for (unsigned i = 0; left; ++i) {
      aad[42] = i >> 8;
      aad[43] = i;
      const unsigned n = i ? std::min(left, Block) : Manifest;
      if (!read(record.get(), n + Overhead) || !decrypt(config.key, aad, record.get(), n, plain.get()))
        return false;
      if (!i) {
        if (!manifest(plain.get())) return false;
      } else {
        if (!write(plain.get(), n)) return false;
        left -= n;
      }
    }
    return true;
  }

  using BookPath = char[192];
  bool publish(const RelayConfig& config, const Library* books, BookPath* verified = nullptr,
               bool* created = nullptr, bool* archived = nullptr) const {
    if (created) *created = false;
    if (verified) (*verified)[0] = 0;
    if (article) return saveArticle(archived);
    // Only locally chosen paths. Retain the phone's edition suffix and parser.
    BookJob job;
    job.bytes = bytes;
    strcpy(job.digest, digest);
    snprintf(job.url, sizeof(job.url), "%s/v1/reader/items/%s", config.origin, id);
    unsigned used = 0;
    for (auto p = title; *p && used < sizeof(job.title) - 1; ++p) {
      if (isalnum(static_cast<unsigned char>(*p)) || (used && strchr(" ._()-", *p))) job.title[used++] = *p;
    }
    if (!used) strcpy(job.title, "Book");
    int i = books ? BookShelf::find(*books, digest) : -1;
    if (i >= 0 && BookJob::verified(books->path(i), digest, bytes)) {
      if (!BookJob::verified(Stage, digest, bytes)) return false;
      if (verified) snprintf(*verified, sizeof(*verified), "%s", books->path(i));
      return true;
    }
    char name[144];
    job.destination(name);
    const bool existed = Storage.exists(name);
    if (!job.commit(Stage)) return false;
    if (!BookJob::verified(name, digest, bytes)) return false;
    if (created) *created = !existed;
    if (verified) snprintf(*verified, sizeof(*verified), "%s", name);
    return true;
  }

 private:
  bool saveArticle(bool* archived) const {
    if (!BookJob::verified(Stage, digest, bytes)) return false;
    HalFile file;
    auto text = HalMemory::allocatePsram(bytes);
    if (!text || !file.open(Stage, false) || file.read(text.get(), bytes) != int(bytes) || !file.close())
      return false;
    // Reuse the existing clip validator, catalogue, saved positions and deduplication.
    // Stable metadata keeps the exact record identical after a lost acknowledgement.
    folio::Arena arena;
    JsonDocument clip(&arena);
    clip["format"] = "folio.clip/2";
    clip["at"] = at;
    clip["title"] = title;
    if (*author) clip["author"] = author;
    if (*source) clip["source"] = source;
    auto parts = clip["parts"].to<JsonArray>();
    for (unsigned start = 0; start < bytes;) {
      unsigned end = start, units = 0;
      while (end < bytes) {
        uint8_t ch = text[end];
        unsigned width = (ch & 0xc0) == 0x80 ? 0u : ch >= 0xf0 ? 2u : 1u;
        if (units + width > 2048) break;
        units += width;
        ++end;
      }
      if (parts.size() >= 96 || end - start > 6144 ||
          !parts.add(JsonString(reinterpret_cast<const char*>(text.get() + start), end - start)))
        return false;
      start = end;
    }
    unsigned n = measureJson(clip);
    if (!n || n > 262144 || clip.overflowed()) return false;
    auto body = HalMemory::allocatePsram(n + 1);
    return body && serializeJson(clip, reinterpret_cast<char*>(body.get()), n + 1) == n &&
           !strcmp(Inbox::save(clip.as<folio::Value>(), body.get(), n, true, archived), "shared");
  }
};
}  // namespace core
