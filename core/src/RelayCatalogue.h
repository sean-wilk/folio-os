#pragma once
#include "HalMemory.h"
namespace core {
// Only decrypted while browsing. Nothing is cached on the card.
struct RelayCatalogue {
  struct Row {
    char id[33], title[145], author[145], digest[65];
  };
  HalMemory::PsramBuffer data;
  int count = 0;
  void reset() {
    data.reset();
    count = 0;
  }
  Row& at(int i) { return reinterpret_cast<Row*>(data.get())[i]; }
};
}  // namespace core
