#pragma once
#include <cstddef>
#include <cstdint>
#ifdef ARDUINO
#include <esp_heap_caps.h>
#include <mbedtls/platform.h>
#endif

namespace core {
// The pinned IDF requests internal RAM even for the two full-size TLS record
// buffers. They may not fit side by side after BLE and Wi-Fi have both run.
// Keep the normal internal allocation for small objects and use the Classic's
// external RAM first for large requests. The same heap release handles both.
struct TlsMemory {
  static constexpr size_t Record = 16384;
  template <class Allocate>
  static void* reserve(size_t n, size_t size, Allocate allocate) {
    if (!n || !size || n > SIZE_MAX / size) return nullptr;
    if (n * size >= Record)
      if (auto* ptr = allocate(n, size, true)) return ptr;
    return allocate(n, size, false);
  }
#ifdef ARDUINO
  static void* zeroed(size_t n, size_t size) {
    return reserve(n, size, [](size_t count, size_t width, bool external) {
      const uint32_t caps = external ? MALLOC_CAP_SPIRAM : MALLOC_CAP_INTERNAL;
      return heap_caps_calloc(count, width, caps | MALLOC_CAP_8BIT);
    });
  }
  // This allocator is process-wide. Install it once in setup before starting
  // the radios. Never swap hooks under a live connection.
  static bool install() {
    static_assert(CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC && CONFIG_MBEDTLS_SSL_MAX_CONTENT_LEN == Record,
                  "Review the TLS buffer policy after an IDF configuration change");
    return mbedtls_platform_set_calloc_free(zeroed, heap_caps_free) == 0;
  }
#endif
};
}  // namespace core
