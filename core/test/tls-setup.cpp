// Offline regression with mbedTLS 3.6.6 built with MBEDTLS_PLATFORM_MEMORY.
// Simulate the largest contiguous block, not a measured Classic heap layout.
#include "TlsMemory.h"
#include <mbedtls/platform.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>
#include <cassert>
#include <cstdio>
#include <cstdlib>

namespace {
enum Policy { InternalOnly, WithPsram, NoPsram };
Policy policy;
unsigned internalFailures, externalRecords, live;
void* reserve(size_t n, size_t width) {
  auto heap = [](size_t count, size_t bytes, bool external) -> void* {
    if (external && policy != WithPsram) return nullptr;
    if (!external && count * bytes > 12288) {
      ++internalFailures;
      return nullptr;
    }
    auto* p = std::calloc(count, bytes);
    if (p) {
      ++live;
      if (external && count * bytes >= core::TlsMemory::Record) ++externalRecords;
    }
    return p;
  };
  return policy == InternalOnly ? heap(n, width, false) : core::TlsMemory::reserve(n, width, heap);
}
void release(void* p) {
  if (p) {
    assert(live);
    --live;
  }
  std::free(p);
}
void check(Policy test) {
  policy = test;
  internalFailures = externalRecords = 0;
  mbedtls_ssl_context client;
  mbedtls_ssl_config config;
  mbedtls_ssl_init(&client);
  mbedtls_ssl_config_init(&config);
  assert(mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                     MBEDTLS_SSL_PRESET_DEFAULT) == 0);
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context random;
  mbedtls_entropy_init(&entropy);
  mbedtls_ctr_drbg_init(&random);
  assert(!mbedtls_ctr_drbg_seed(&random, mbedtls_entropy_func, &entropy, nullptr, 0));
  mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &random);
  const int status = mbedtls_ssl_setup(&client, &config);
  if (policy == WithPsram)
    assert(!status && externalRecords == 2 && !internalFailures);
  else
    assert(status == MBEDTLS_ERR_SSL_ALLOC_FAILED && internalFailures);
  mbedtls_ssl_free(&client);
  mbedtls_ssl_config_free(&config);
  mbedtls_ctr_drbg_free(&random);
  mbedtls_entropy_free(&entropy);
  assert(live == 0);
  std::printf("TLS setup result %d, external buffers %u, live allocations %u\n", status, externalRecords, live);
}
}  // namespace

int main() {
  assert(mbedtls_platform_set_calloc_free(reserve, release) == 0);
  check(InternalOnly);
  check(WithPsram);
  check(NoPsram);
}
