#pragma once
#include "ReadingState.h"
#include "RelayExport.h"

namespace core {
struct ReadingCodec {
  static constexpr unsigned MaxWire = 256 * 1024, MaxRows = 1000, Overhead = 36;
  struct Key {
    char kind = 0;
    uint8_t hash[32]{};
    bool operator==(const Key& other) const {
      return kind == other.kind && !memcmp(hash, other.hash, sizeof(hash));
    }
    void hex(char (&out)[65]) const {
      for (unsigned i = 0; i < 32; ++i) {
        out[2 * i] = RelayConfig::Hex[hash[i] >> 4];
        out[2 * i + 1] = RelayConfig::Hex[hash[i] & 15];
      }
      out[64] = 0;
    }
  };
  static bool digest(const void* bytes, unsigned n, uint8_t* into) {
    RelayExport::Sha hash;
    return hash.begin() && hash.add(bytes, n) && hash.end(into);
  }
  template <typename T>
  struct Rows {
    HalMemory::PsramBuffer data;
    unsigned count = 0;
    T& at(unsigned i) { return reinterpret_cast<T*>(data.get())[i]; }
    bool begin() {
      count = 0;
      data = HalMemory::allocatePsram(MaxRows * sizeof(T));
      return bool(data);
    }
    T* find(const Key& key) {
      for (unsigned i = 0; i < count; ++i)
        if (at(i).key == key) return &at(i);
      return nullptr;
    }
    T* append(const Key& key) {
      if (count >= MaxRows) return nullptr;
      auto* row = new (&at(count++)) T{};
      row->key = key;
      return row;
    }
  };
  struct Remote {
    Key key;
    ReadingPlace place;
  };
  Rows<Remote> remote;

  // Strictly canonical ASCII. Reject overflow, signs, whitespace, duplicate
  // editions, bad separators, extra fields and any trailing or missing bytes.
  static bool number(const char*& p, const char* end, char separator, uint32_t max, uint32_t& value) {
    if (p == end || *p < '0' || *p > '9') return false;
    if (*p == '0' && (end - p < 2 || p[1] != separator)) return false;
    value = 0;
    while (p < end && *p >= '0' && *p <= '9') {
      uint32_t digit = *p++ - '0';
      if (value > (max - digit) / 10) return false;
      value = value * 10 + digit;
    }
    return p < end && *p++ == separator;
  }
  bool parse(const char* p, unsigned size) {
    if (size < 5 || size > MaxWire - Overhead || memcmp(p, "FCP1\n", 5) || !remote.data) return false;
    const char* end = p + size;
    p += 5;
    remote.count = 0;
    while (p != end) {
      if (end - p < 73 || (*p != 'B' && *p != 'A') || p[1] != '|' || p[66] != '|') return false;
      Key key;
      key.kind = *p;
      p += 2;
      for (unsigned i = 0; i < 64; ++i) {
        auto ch = *p++;
        const char* digit = strchr(RelayConfig::Hex, ch);
        if (!ch || !digit) return false;
        key.hash[i / 2] = (key.hash[i / 2] << 4) | (digit - RelayConfig::Hex);
      }
      ++p;
      uint32_t section, page, anchor;
      if (!number(p, end, '|', 65535, section) || !section || !number(p, end, '|', 65535, page) ||
          !number(p, end, '\n', UINT32_MAX, anchor) || (key.kind == 'A' ? section != 1 : !page) ||
          remote.find(key))
        return false;
      Remote* row = remote.append(key);
      if (!row) return false;
      row->place = {uint16_t(section), uint16_t(page), anchor};
    }
    return true;
  }
  static uint32_t revision(const uint8_t* wire) {
    return uint32_t(wire[4]) << 24 | uint32_t(wire[5]) << 16 | uint32_t(wire[6]) << 8 | wire[7];
  }
  bool decode(const RelayConfig& cfg, const uint8_t* wire, unsigned length, uint32_t expected) {
    if (length < Overhead + 5 || length > MaxWire || memcmp(wire, "FCP1", 4) || expected < 2 ||
        revision(wire) != expected)
      return false;
    auto n = length - Overhead;
    auto plain = HalMemory::allocatePsram(n + 1);
    return plain && RelayItem::decrypt(cfg.key, wire, wire + 8, n, plain.get(), 8) &&
           parse((const char*)plain.get(), n);
  }
  struct Message {
    HalMemory::PsramBuffer data;
    unsigned n = 0;
    char* text() { return reinterpret_cast<char*>(data.get()); }
    bool begin(bool titles) {
      data = HalMemory::allocatePsram(MaxWire - Overhead);
      if (!data) return false;
      memcpy(text(), titles ? "FCA1\n" : "FCP1\n", 5);
      n = 5;
      return true;
    }
    bool add(const Key& key, const char* title, ReadingPlace place) {
      char hash[65];
      key.hex(hash);
      unsigned cap = MaxWire - Overhead - n;
      int used = title ? snprintf(text() + n, cap, "%s|%s\n", hash, title)
                       : snprintf(text() + n, cap, "%c|%s|%u|%u|%lu\n", key.kind, hash,
                                  unsigned(place.section), unsigned(place.page), (unsigned long)place.anchor);
      if (used < 1 || unsigned(used) >= cap) return false;
      n += used;
      return true;
    }
    bool encode(const RelayConfig& cfg, uint32_t current, HalMemory::PsramBuffer& wire) {
      if (!current || current >= UINT32_MAX - 1) return false;
      wire = HalMemory::allocatePsram(n + Overhead);
      if (!wire) return false;
      memcpy(wire.get(), text(), 4);
      for (unsigned i = 0; i < 4; ++i) wire[4 + i] = (current + 1) >> (24 - 8 * i);
      return RelayExport::encrypt(cfg.key, wire.get(), data.get(), n, wire.get() + 8, 8);
    }
  };
};
}  // namespace core
