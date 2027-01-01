#pragma once
#include "Inbox.h"

namespace core {
// J packets always carry UUID, full length and CRC32 in network order.
// A single resumable transfer lives outside the article catalogue.
// The card, not a connection or a phone preference, owns the resume cursor.
class ArticleTransfer {
  static constexpr unsigned Id = 24, Header = 28, Max = 262144;
  static constexpr const char* File = "/Folio/article.partial";
  static constexpr const char* Tmp = "/Folio/article.partial.tmp";
  char receipt[20]{};
  static uint32_t get(const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
  }
  static uint32_t checksum(const uint8_t* p, unsigned n) {
    uint32_t value = ~0u;
    while (n--) {
      value ^= *p++;
      for (int bit = 0; bit < 8; ++bit) value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0u);
    }
    return ~value;
  }
  const char* next(unsigned offset) {
    snprintf(receipt, sizeof(receipt), "next:%u", offset);
    return receipt;
  }

 public:
  static void clear() {
    if (CardSnapshot::recover(File)) CardSnapshot{File, File, nullptr, 0}.removeStage();
  }
  const char* accept(const uint8_t* p, unsigned n, bool automatic) {
    if (!p || n < Header || n > Header + 8192) return "invalid";
    const unsigned total = get(p + 16), offset = get(p + 24), span = n - Header;
    const bool probe = offset == UINT32_MAX;
    if (!total || total > Max || (probe ? span != 0 : (!span || offset >= total || span > total - offset)))
      return "invalid";
    if (!Storage.ensureDirectoryExists("/Folio") || !CardSnapshot::recover(File)) return "card";
    HalFile file;
    unsigned saved = 0;
    if (offset && Storage.exists(File)) {
      if (!file.open(File, false) || file.isDirectory()) return "card";
      const auto size = file.fileSize64();
      uint8_t id[Id];
      if (size > Id && size < Id + total) {
        if (file.read(id, Id) != int(Id)) return "card";
        if (!memcmp(id, p, Id)) saved = size - Id;
      }
    }
    if (probe) return next(saved);
    if (offset != saved) return "invalid";
    const unsigned end = offset + span;
    auto bytes = HalMemory::allocatePsram(Id + end);
    if (!bytes) return "failed";
    memcpy(bytes.get(), p, Id);
    uint8_t* content = bytes.get() + Id;
    if (offset && (file.read(content, offset) != int(offset) || !file.close())) return "card";
    memcpy(content + offset, p + Header, span);
    if (end < total) {
      if (!CardSnapshot{File, Tmp, bytes.get(), Id + end}.publish()) return "card";
      return next(end);
    }
    if (checksum(content, total) != get(p + 20)) {
      clear();
      return "invalid";
    }
    folio::Packet doc(total > 32768);
    if (!doc.parse(reinterpret_cast<const char*>(content), total) ||
        !folio::same(folio::str(doc.root()["format"]), "folio.clip/2"))
      return "invalid";
    const char* result = Inbox::save(doc.root(), content, total, automatic);
    if (!strcmp(result, "shared")) clear();
    return result;
  }
};
}  // namespace core
