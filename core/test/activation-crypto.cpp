// Host round trip of the reader's production mbedTLS implementation. The
// companion test uses synthetic keys only. No reader access is required.
#include "ActivationCrypto.h"
#include <cassert>
#include <iostream>
#include <string>
#include <sys/random.h>
#include <unistd.h>

static int randomBytes(void*, unsigned char* dst, size_t length) {
  return getentropy(dst, length);
}

int main() {
  core::ActivationCrypto unavailable([](void*, unsigned char*, size_t) { return -1; });
  assert(!unavailable.begin());
  assert(!*unavailable.code() && !*unavailable.pollSecret());
  core::ActivationCrypto activation(randomBytes);
  std::string previous;
  for (const char* mode : {"success", "changed-origin", "changed-tag", "wrong-reader", "short-output",
                           "truncated", "bad-hex", "bad-point", "oversize", "success"}) {
    assert(activation.begin());
    const std::string poll(activation.pollSecret());
    const std::string pub(activation.publicKey());
    const std::string code(activation.code());
    assert(poll.size() == 64 && pub.size() == 130 && pub != previous && code.size() == 10);
    assert(!*activation.comparison());
    previous = pub;
    std::cout << mode << ' ' << pub << ' ' << code << ' ' << activation.fingerprint() << std::endl;
    std::string box, comparison;
    assert(std::cin >> box >> comparison);
    const bool success = !strcmp(mode, "success");
    const char* origin = !strcmp(mode, "changed-origin") ? "https://other.example.test"
                                                       : "https://library.example.test";
    uint8_t out[512];
    const size_t capacity = !strcmp(mode, "short-output") ? 4 : sizeof(out);
    memset(out, 0xA5, sizeof(out));
    size_t written = sizeof(out);
    assert(activation.open(box.c_str(), origin, out, capacity, written) == success);
    assert(poll == activation.pollSecret() && code == activation.code());
    if (success) {
      assert(comparison == activation.comparison() && comparison.size() == 6);
      const std::string expected = std::string("{\"origin\":\"") + origin + "\",\"token\":\"" +
                                   std::string(64, 'a') + "\",\"key\":\"" + std::string(64, 'b') + "\"}";
      assert(written == expected.size() && !memcmp(expected.data(), out, written));
    } else {
      assert(!written && !*activation.comparison());
      for (size_t i = 0; i < capacity; ++i) assert(!out[i]);
    }
    // A failed or successful attempt consumes the ephemeral key.
    assert(!activation.open(box.c_str(), origin, out, sizeof(out), written));
    assert(!written);
    activation.clear();
    assert(!*activation.pollSecret() && !*activation.code() && !*activation.fingerprint() &&
           !*activation.publicKey() && !*activation.comparison());
  }
}
