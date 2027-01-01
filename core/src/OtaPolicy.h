#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sodium.h>

// Used by the isolated A/B build and the host harness. Never included by
// either stock firmware profile. No secrets or account credentials here.
namespace core::ota {
constexpr uint32_t A = 0x10000, B = 0x400000, Capacity = B - A;
static_assert(B + Capacity == 0x7f0000);
inline bool stableBattery(int percent, int millivolts) {
  return percent >= 60 && percent <= 100 && millivolts >= 3700 && millivolts <= 4450;
}
struct Release {
  char version[21]{};
  char hash[65]{};
  uint32_t bytes = 0;
};
enum class Result {
  Available,
  Current,
  Refused,
  Network,
  Memory,
  Power,
  Layout,
  Download,
  Invalid,
  Write,
  Select,
  Restart,
  Busy
};

inline bool number(const char*& p, unsigned& out, int digits) {
  out = 0;
  const char* start = p;
  while (*p >= '0' && *p <= '9') {
    if (p - start >= digits) return false;
    out = out * 10 + unsigned(*p++ - '0');
  }
  return p > start && (p == start + 1 || *start != '0');
}
inline bool version(const char*& p, uint64_t& n) {
  n = 0;
  for (int i = 0; i < 3; ++i) {
    unsigned part;
    if (!number(p, part, 6) || (i < 2 && *p++ != '.')) return false;
    n = n * 1000000 + part;
  }
  return true;
}
inline bool take(const char*& p, const char* literal) {
  size_t n = strlen(literal);
  if (strncmp(p, literal, n)) return false;
  p += n;
  return true;
}
// Authenticate the exact bytes before parsing. Only canonical manifests,
// no duplicate fields, extra whitespace, redirects or server-chosen paths.
inline Result check(const uint8_t key[32], const char* installed, const uint8_t* data, size_t len,
                    const uint8_t* sig, size_t sigLen, Release& out) {
  out = {};
  if (!len || len > 256 || sigLen != crypto_sign_BYTES || memchr(data, 0, len) || sodium_init() < 0 ||
      crypto_sign_verify_detached(sig, data, len, key) != 0)
    return Result::Refused;
  char text[257]{};
  memcpy(text, data, len);
  const char* p = text;
  uint64_t newest, current;
  if (!version(installed, current) || *installed ||
      !take(p, "{\"format\":\"folio.release/1\",\"board\":\"x4c\",\"profile\":\"daily\",\"version\":\""))
    return Result::Refused;
  const char* first = p;
  Release next;
  if (!version(p, newest)) return Result::Refused;
  memcpy(next.version, first, size_t(p - first));
  unsigned size;
  if (!take(p, "\",\"bytes\":") || !number(p, size, 7) || size < 336 || size > Capacity ||
      !take(p, ",\"sha256\":\"") || strlen(p) != 66 || strspn(p, "0123456789abcdef") != 64 ||
      strcmp(p + 64, "\"}"))
    return Result::Refused;
  next.bytes = size;
  memcpy(next.hash, p, 64);
  if (newest == current) return Result::Current;
  if (newest < current) return Result::Refused;
  out = next;
  return Result::Available;
}

inline uint32_t le32(const uint8_t* b) {
  return uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
}
inline bool digest(const uint8_t* b, size_t n, const uint8_t* expected) {
  uint8_t hash[32];
  return !crypto_hash_sha256(hash, b, n) && sodium_memcmp(hash, expected, 32) == 0;
}
inline bool hashMatches(const uint8_t* b, size_t n, const Release& r) {
  uint8_t expected[32];
  return !sodium_hex2bin(expected, sizeof expected, r.hash, 64, nullptr, nullptr, nullptr) &&
         digest(b, n, expected);
}
// The installed prefix comes from the one embedded build identity. Do not
// introduce a second identity into the firmware by hardcoding a search string.
inline bool authenticImage(const Release& r, const uint8_t* b, size_t n, const char* identity,
                           const char* tag) {
  if (n != r.bytes || n < 336 || n > Capacity || b[0] != 0xe9 || !b[1] || b[1] > 16 || b[12] != 9 || b[13] ||
      b[23] != 1 || !hashMatches(b, n, r))
    return false;
  size_t pos = 24;
  uint8_t sum = 0xef;
  for (unsigned i = 0; i < b[1]; i++) {
    if (pos + 8 > n) return false;
    uint32_t length = le32(b + pos + 4);
    pos += 8;
    if (length % 4 || length > n - pos || (!i && (length < 256 || le32(b + pos) != 0xabcd5432))) return false;
    for (size_t j = 0; j < length; j++) sum ^= b[pos++];
  }
  if ((pos | size_t(15)) + 33 != n || b[n - 33] != sum || !digest(b, n - 32, b + n - 32)) return false;
  while (pos < n - 33)
    if (b[pos++]) return false;
  char marker[64];
  const size_t target = snprintf(marker, sizeof marker, "%.10s%s/x4c/daily", identity, r.version) + 1;
  const size_t binding = strlen(tag) + 1;
  bool found = false, bound = false;
  for (size_t i = 32; i + 10 <= n - 32; ++i) {
    if (b[i] == identity[0] && !memcmp(b + i, identity, 10)) {
      if (found || target > n - 32 - i || memcmp(b + i, marker, target)) return false;
      found = true;
    }
    if (!bound && b[i] == tag[0] && binding <= n - 32 - i && !memcmp(b + i, tag, binding)) bound = true;
  }
  return found && bound;
}

// Shared transaction. A failure after begin can destroy only the inactive
// copy. No boot selection unless the exact bytes read from flash verify.
template <class Device>
Result install(Device& d, const Release& r, const uint8_t* bytes, size_t n, const char* identity,
               const char* tag, bool approved) {
  if (!approved || !authenticImage(r, bytes, n, identity, tag)) return Result::Invalid;
  if (!d.safe()) return Result::Layout;
  if (!d.powered()) return Result::Power;
  if (!d.begin(n)) return Result::Write;
  for (size_t i = 0; i < n; i += 4096) {
    if (!d.powered()) {
      d.abort();
      return Result::Power;
    }
    if (!d.write(bytes + i, n - i < 4096 ? n - i : 4096)) {
      d.abort();
      return Result::Write;
    }
  }
  if (!d.finish() || !d.readback(r)) return Result::Write;
  if (!d.powered()) return Result::Power;
  if (!d.safe()) return Result::Layout;
  if (!d.powered()) return Result::Power;
  return d.select() ? Result::Restart : Result::Select;
}

struct Record {
  uint32_t sequence, state;
  bool validCrc;
};
// OTA sequence 1 boots A. An interrupted metadata write may leave the
// current image bootable but requires a USB inspection before another OTA.
inline bool records(const Record& current, const Record& other, uint32_t running, bool pending) {
  if ((running != A && running != B) || !current.validCrc || !other.validCrc || !current.sequence ||
      !other.sequence || current.sequence >= 0xfffffffc || other.sequence >= 0xfffffffc ||
      (current.sequence & 1u) != (running == A) || (other.sequence & 1u) == (current.sequence & 1u))
    return false;
  if (current.state != (pending ? 1u : 2u)) return false;
  if (other.state == 2) return current.sequence == other.sequence + 1;
  return !pending && (other.state == 3 || other.state == 4) && other.sequence == current.sequence + 1;
}

template <class Device>
bool validateTrial(Device& d, bool healthy) {
  if (!d.trial()) return true;
  if (healthy && d.safeTrial() && d.confirm()) return true;
  d.rollback();
  return false;
}
}  // namespace core::ota
