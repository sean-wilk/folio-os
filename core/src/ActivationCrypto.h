#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mbedtls/ecdh.h>
#include <mbedtls/gcm.h>
#include <mbedtls/hkdf.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/sha256.h>
#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
#include <esp_random.h>
#endif

namespace core {
// Single-use counterpart to folio-activation.mjs. Only finish needs the poll
// credential after open(). Keep this object in RAM, clear on every exit.
class ActivationCrypto final {
  static constexpr size_t Point = 65, Iv = 12, Tag = 16;
  static constexpr size_t Overhead = Point + Iv + Tag, MaxBox = Overhead + 512;
  static constexpr char Prefix[] = "folio.activation/1\n";
  static constexpr char Alphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
  using Fill = int (*)(void*, unsigned char*, size_t);
  Fill fill;
  mbedtls_mpi priv;
  uint8_t reader[Point]{}, salt[32]{};
  char pub[Point * 2 + 1]{}, digest[65]{}, poll[65]{}, ticket[11]{}, check[7]{};
  bool ready = false;

  struct Points {
    mbedtls_ecp_group group;
    mbedtls_ecp_point point;
    Points() {
      mbedtls_ecp_group_init(&group);
      mbedtls_ecp_point_init(&point);
    }
    ~Points() {
      mbedtls_ecp_point_free(&point);
      mbedtls_ecp_group_free(&group);
    }
    bool load() { return !mbedtls_ecp_group_load(&group, MBEDTLS_ECP_DP_SECP256R1); }
  };
  struct Material {
    mbedtls_mpi z;
    mbedtls_gcm_context cipher;
    uint8_t shared[32]{}, key[32]{};
    Material() {
      mbedtls_mpi_init(&z);
      mbedtls_gcm_init(&cipher);
    }
    ~Material() {
      mbedtls_gcm_free(&cipher);
      mbedtls_mpi_free(&z);
      mbedtls_platform_zeroize(shared, sizeof(shared));
      mbedtls_platform_zeroize(key, sizeof(key));
    }
  };
  static void hex(const uint8_t* src, size_t n, char* dst, bool upper = false) {
    const char* digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
      *dst++ = digits[src[i] >> 4];
      *dst++ = digits[src[i] & 15];
    }
    *dst = 0;
  }
  static int nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
  }
  bool decrypt(const char* boxHex, const char* origin, uint8_t* out, size_t capacity, size_t& written) {
    if (!boxHex || !origin || !out) return false;
    const size_t chars = strnlen(boxHex, 2 * MaxBox + 1);
    const size_t n = chars / 2;
    if (chars % 2 || n <= Overhead || n > MaxBox || n - Overhead > capacity) return false;
    const size_t host = strnlen(origin, 262);
    if (host > 261 || strncmp(origin, "https://", 8)) return false;
    uint8_t box[MaxBox];
    for (size_t i = 0; i < n; i++) {
      const int a = nibble(boxHex[i * 2]), b = nibble(boxHex[i * 2 + 1]);
      if (a < 0 || b < 0) return false;
      box[i] = uint8_t(a * 16 + b);
    }
    Points peer;
    if (box[0] != 4 || !peer.load() ||
        mbedtls_ecp_point_read_binary(&peer.group, &peer.point, box, Point) ||
        mbedtls_ecp_check_pubkey(&peer.group, &peer.point))
      return false;

    // Bind the origin and both raw public keys into HKDF and GCM.
    uint8_t info[sizeof(Prefix) + 261 + 2 * Point];
    size_t len = sizeof(Prefix) - 1;
    memcpy(info, Prefix, len);
    memcpy(info + len, origin, host);
    len += host;
    info[len++] = '\n';
    memcpy(info + len, reader, Point);
    len += Point;
    memcpy(info + len, box, Point);
    len += Point;

    Material m;
    const auto* sha = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    uint8_t hash[32];
    if (!sha || mbedtls_sha256(box, n, hash, 0) ||
        mbedtls_ecdh_compute_shared(&peer.group, &m.z, &peer.point, &priv, fill, nullptr) ||
        mbedtls_mpi_write_binary(&m.z, m.shared, sizeof(m.shared)) ||
        mbedtls_hkdf(sha, salt, sizeof(salt), m.shared, sizeof(m.shared), info, len, m.key, sizeof(m.key)) ||
        mbedtls_gcm_setkey(&m.cipher, MBEDTLS_CIPHER_ID_AES, m.key, 256) ||
        mbedtls_gcm_auth_decrypt(&m.cipher, n - Overhead, box + Point, Iv, info, len, box + n - Tag,
                                 Tag, box + Point + Iv, out))
      return false;
    hex(hash, 3, check, true);
    written = n - Overhead;
    return true;
  }

 public:
  // The ESP hardware RNG needs the radio enabled. Call begin() and open()
  // with Wi-Fi running, before the worker shuts down the radio.
#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
  ActivationCrypto() : fill([](void*, unsigned char* dst, size_t bytes) {
    esp_fill_random(dst, bytes);
    return 0;
  }) { mbedtls_mpi_init(&priv); }
#else
  explicit ActivationCrypto(Fill random) : fill(random) { mbedtls_mpi_init(&priv); }
#endif
  ActivationCrypto(const ActivationCrypto&) = delete;
  ActivationCrypto& operator=(const ActivationCrypto&) = delete;
  ~ActivationCrypto() { clear(); }

  void clear() {
    ready = false;
    mbedtls_mpi_free(&priv);
    mbedtls_platform_zeroize(poll, sizeof(poll));
    memset(reader, 0, sizeof(reader));
    memset(salt, 0, sizeof(salt));
    memset(pub, 0, sizeof(pub));
    memset(digest, 0, sizeof(digest));
    memset(check, 0, sizeof(check));
    memset(ticket, 0, sizeof(ticket));
  }
  bool begin() {
    clear();
    mbedtls_mpi_init(&priv);
    Points key;
    size_t bytes = 0;
    uint8_t secret[32]{};
    const bool ok = fill && key.load() &&
        !mbedtls_ecdh_gen_public(&key.group, &priv, &key.point, fill, nullptr) &&
        !mbedtls_ecp_point_write_binary(&key.group, &key.point, MBEDTLS_ECP_PF_UNCOMPRESSED,
                                        &bytes, reader, Point) &&
        bytes == Point && !mbedtls_sha256(reader, Point, salt, 0) &&
        !fill(nullptr, secret, sizeof(secret));
    if (ok) hex(secret, sizeof(secret), poll);
    mbedtls_platform_zeroize(secret, sizeof(secret));
    if (!ok) {
      clear();
      return false;
    }
    hex(reader, Point, pub);
    hex(salt, sizeof(salt), digest);
    for (unsigned bit = 0; bit < 50; bit += 5) {
      const unsigned offset = bit / 8, pair = (unsigned(salt[offset]) << 8) | salt[offset + 1];
      ticket[bit / 5] = Alphabet[(pair >> (11 - bit % 8)) & 31];
    }
    ready = true;
    return true;
  }
  bool open(const char* boxHex, const char* origin, uint8_t* out, size_t capacity, size_t& written) {
    written = 0;
    memset(check, 0, sizeof(check));
    const bool ok = ready && decrypt(boxHex, origin, out, capacity, written);
    ready = false;
    mbedtls_mpi_free(&priv);
    if (!ok && out && capacity) mbedtls_platform_zeroize(out, capacity);
    return ok;
  }
  const char* publicKey() const { return pub; }
  const char* code() const { return ticket; }
  const char* fingerprint() const { return digest; }
  const char* pollSecret() const { return poll; }
  const char* comparison() const { return check; }
};
}  // namespace core
