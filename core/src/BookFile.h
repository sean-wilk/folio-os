#pragma once
#include "Chrome.h"
#include "Records.h"
namespace core {
class BookFile final : public fb::BookSource {
  HalFile file;
  uint64_t length = 0;

 public:
  bool open(const char* path) {
    if (!file.open(path, false) || file.isDirectory()) return false;
    length = file.fileSize64();
    return length > 0;
  }
  void close() {
    file.close();
    length = 0;
  }
  uint64_t size() const override { return length; }
  int32_t readAt(uint64_t off, void* dst, uint32_t len) override {
    if (off > length || !file.seek(off)) return -1;
    return file.read(dst, std::min<uint64_t>(len, length - off));
  }
  bool identity(const char* path, char (&id)[30], uint32_t& signature) {
    folio::Fingerprint name, data;
    name.write(reinterpret_cast<const uint8_t*>(path), strlen(path));
    snprintf(id, sizeof(id), "book_%08lx", static_cast<unsigned long>(name.code));
    data.write(reinterpret_cast<const uint8_t*>(&length), sizeof(length));
    uint8_t head[512];
    auto n = std::min<uint64_t>(sizeof(head), length);
    if (readAt(0, head, n) != int(n)) return false;
    data.write(head, n);
    signature = data.code;
    return true;
  }
};

}  // namespace core
