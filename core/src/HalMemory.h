#pragma once
#include <cstdint>
#include <cstdlib>
#include <memory>
#ifdef ARDUINO
#include <esp_heap_caps.h>
#endif

// Folio's portable app interpreter and both reader profiles use this same port.
struct HalMemory {
  struct Release {
    void operator()(uint8_t* ptr) const { free(ptr); }
  };
  using PsramBuffer = std::unique_ptr<uint8_t[], Release>;
  static PsramBuffer allocatePsram(size_t bytes) {
#ifdef ARDUINO
    auto* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    auto* p = malloc(bytes);
#endif
    return PsramBuffer(static_cast<uint8_t*>(p));
  }
};
