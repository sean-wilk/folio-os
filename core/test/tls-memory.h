#pragma once
#include "TlsMemory.h"
#include <cassert>

static void testTlsMemory() {
  using core::TlsMemory;
  // Model a fragmented internal heap. There is enough total capacity, but
  // no internal block large enough for either full-size TLS record buffer.
  int external[2]{}, internal{};
  unsigned calls = 0, records = 0;
  size_t largest = 12288;
  auto alloc = [&](size_t n, size_t width, bool psram) -> void* {
    ++calls;
    if (psram) return records < 2 ? &external[records++] : nullptr;
    return n * width <= largest ? &internal : nullptr;
  };
  assert(TlsMemory::reserve(0, 1024, alloc) == nullptr);
  assert(TlsMemory::reserve(1, 0, alloc) == nullptr);
  assert(TlsMemory::reserve(SIZE_MAX / 2 + 1, 2, alloc) == nullptr);
  assert(calls == 0);
  assert(TlsMemory::reserve(1, 1024, alloc) == &internal);
  assert(calls == 1 && !records);
  assert(TlsMemory::reserve(1, TlsMemory::Record + 256, alloc) == &external[0]);
  assert(TlsMemory::reserve(16, 1024, alloc) == &external[1]);
  assert(calls == 3);
  // If PSRAM fills up, try internal memory and propagate a real allocation failure.
  assert(TlsMemory::reserve(1, TlsMemory::Record, alloc) == nullptr && calls == 5);
  largest = TlsMemory::Record;
  assert(TlsMemory::reserve(1, TlsMemory::Record, alloc) == &internal && calls == 7);
}
