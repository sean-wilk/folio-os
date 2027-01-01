#pragma once
#include "BookJobs.h"
#include <mbedtls/gcm.h>
namespace core {
// Network owns the producer. Only the UI loop writes the SD card.
// One acknowledged 8 KiB block can be pending while the next one arrives.
struct BookPull final : Stream {
  static constexpr int Chunk = 8192;
  static constexpr const char* Stage = "/Folio/incoming.part";
  HalMemory::PsramBuffer buffers;
  HalFile file;
  std::atomic<unsigned> ready{0};
  std::atomic<bool> failed{false};
  unsigned used = 0, got = 0, total = 0;
  uint32_t since = 0;
  bool local = false;
  mbedtls_gcm_context aes{};
  bool opened = false;
  bool begin(const BookJob& job) {
    buffers = HalMemory::allocatePsram(3 * Chunk + 16);
    ready = 0;
    failed = false;
    used = got = 0;
    total = job.bytes;
    local = !!job.key[0];
    since = millis();
    if (!buffers || !Storage.ensureDirectoryExists("/Folio")) return false;
    CardSnapshot{Stage, Stage, nullptr, 0}.removeStage();
    if (!file.open(Stage, true)) return false;
    if (local) {
      uint8_t secret[32];
      for (unsigned i = 0; i < 32; i++)
        secret[i] = strtoul(String(job.key + 2 * i).substring(0, 2).c_str(), nullptr, 16);
      mbedtls_gcm_init(&aes);
      opened = true;
      if (mbedtls_gcm_setkey(&aes, MBEDTLS_CIPHER_ID_AES, secret, 256)) {
        close();
        return false;
      }
    }
    return true;
  }
  void close() {
    file.close();
    if (opened) mbedtls_gcm_free(&aes);
    opened = false;
    buffers.reset();
  }
  bool drain(BookJobs& jobs) {
    auto n = ready.load();
    if (!n) return false;
    if (file.write(buffers.get(), n) != n) failed = true;
    jobs.progress += n;
    ready = 0;
    return true;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* p, size_t length) override {
    auto* ptr = buffers.get() + Chunk;
    size_t left = length;
    while (left) {
      if (failed || got >= total || millis() - since > 180000) {
        failed = true;
        return 0;
      }
      unsigned plain = std::min<unsigned>(Chunk, total - got), target = plain + (local ? 16 : 0);
      auto take = std::min<size_t>(left, target - used);
      memcpy(ptr + used, p, take);
      p += take;
      left -= take;
      used += take;
      if (used < target) continue;
      while (ready && !failed && millis() - since < 180000) delay(2);
      if (ready || failed) return 0;
      if (local) {
        uint8_t iv[12] = {};
        auto block = got / Chunk;
        iv[10] = block >> 8;
        iv[11] = block;
        if (mbedtls_gcm_auth_decrypt(&aes, plain, iv, sizeof(iv), nullptr, 0, ptr + plain, 16, ptr,
                                     buffers.get())) {
          failed = true;
          return 0;
        }
      } else
        memcpy(buffers.get(), ptr, plain);
      ready = plain;
      got += plain;
      used = 0;
    }
    return length;
  }
  template <class TLS>
  int fetch(const BookJob& job) {
    if (!local) {
      String host(job.url + 8);
      host = host.substring(0, host.indexOf('/'));
      IPAddress ip;
      if (!Network.hostByName(host.c_str(), ip) || ip.type() != IPv4 || !ip[0] || ip[0] == 127 ||
          ip[0] == 10 || ip[0] >= 224 || (ip[0] == 169 && ip[1] == 254) ||
          (ip[0] == 172 && ip[1] >= 16 && ip[1] <= 31) || (ip[0] == 192 && ip[1] == 168) ||
          (ip[0] == 100 && ip[1] >= 64 && ip[1] <= 127))
        return -1;
    }
    TLS tls;
    NetworkClient plain;
    tls.setCACertBundle(_binary_x509_crt_bundle_start,
                        _binary_x509_crt_bundle_end - _binary_x509_crt_bundle_start);
    tls.setHandshakeTimeout(15);
    HTTPClient http;
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.setConnectTimeout(9000);
    http.setTimeout(14000);
    if (!http.begin(local ? plain : static_cast<NetworkClient&>(tls), String(job.url))) return -1;
    http.addHeader("Accept-Encoding", "identity");
    int code = http.GET();
    if (code == 200) {
      const int expected = total + (local ? ((total + Chunk - 1) / Chunk) * 16 : 0);
      if ((http.getSize() != -1 && http.getSize() != expected) || http.writeToStream(this) != expected ||
          got != total || failed)
        code = -1;
    }
    http.end();
    return code;
  }
};
}  // namespace core
