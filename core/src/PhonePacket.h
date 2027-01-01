#pragma once
#include "FolioFiles.h"
#include <cstring>

namespace core {
struct NetworkKey {
  char ssid[33]{}, password[64]{}, token[65]{};
  bool booksOnly() const { return !strncmp(token, "books", sizeof(token)); }
  bool valid() const {
    auto n = strnlen(password, sizeof(password));
    if (!*ssid || ssid[32] || n < 8 || n > 63 || token[64] ||
        (!booksOnly() && strspn(token, "0123456789abcdef") != 64))
      return false;
    for (size_t i = 0; i < n; ++i)
      if (password[i] < 32 || password[i] > 126) return false;
    return true;
  }
  bool parse(const uint8_t* bytes, size_t len, const char* existingFeed = nullptr) {
    folio::Packet packet;
    if (!packet.parse(reinterpret_cast<const char*>(bytes), len)) return false;
    auto root = packet.root();
    auto copy = [&](const char* key, auto& field) {
      auto value = root[key].as<JsonString>();
      if (!value || value.size() == 0 || value.size() >= sizeof(field) ||
          value.size() != strlen(value.c_str()))
        return false;
      memcpy(field, value.c_str(), value.size() + 1);
      return true;
    };
    if (root.size() != 3 || !copy("ssid", ssid) || !copy("password", password) || !copy("token", token))
      return false;
    if (existingFeed && !strcmp(token, "keep")) {
      if (strnlen(existingFeed, sizeof(token)) >= sizeof(token)) return false;
      strcpy(token, existingFeed);
    }
    return valid();
  }
};
// ATT's minimum payload is 20 bytes. Writes are ordered, with a response for
// every chunk.
struct PhonePacket {
  HalMemory::PsramBuffer bytes;
  uint8_t kind = 0;
  unsigned length = 0, received = 0;
  void reset() {
    if (bytes) {
      volatile uint8_t* p = bytes.get();
      for (unsigned i = 0; i < received; ++i) p[i] = 0;
      bytes.reset();
    }
    kind = length = received = 0;
  }
  bool accept(const uint8_t* data, size_t n) {
    if (!data || n < 2 || n > 244) return false;
    if (!kind) {
      if (n != 3 || !data[0] || !strchr("CDTSANRPWBLHZMJKIG", data[0])) return false;
      unsigned size = data[1] * 256 + data[2];
      if (!size || size > (strchr("PMZ", data[0])  ? 1u
                           : data[0] == 'B'        ? 32768u
                           : data[0] == 'K'        ? 16538u
                           : data[0] == 'J'        ? 8220u
                           : data[0] == 'L'        ? 4096u
                           : data[0] == 'H'        ? 768u
                           : data[0] == 'W'        ? 2048u
                           : data[0] == 'T'        ? 128u
                           : strchr("CG", data[0]) ? 512u
                           : strchr("AI", data[0]) ? 16384u
                           : data[0] == 'N'        ? 4096u
                                                   : 32768u))
        return false;
      bytes = HalMemory::allocatePsram(size);
      if (!bytes) return false;
      kind = data[0];
      length = size;
    } else {
      if (*data != '+' || received + n - 1 > length) return false;
      memcpy(bytes.get() + received, data + 1, n - 1);
      received += n - 1;
    }
    return true;
  }
  bool complete() const { return kind && received == length; }
};
}  // namespace core
