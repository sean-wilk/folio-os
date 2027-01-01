#pragma once
#include <cstdint>
#include <cstring>

namespace core {
// No filenames or titles in a position. The anchor is the portable value.
// Page numbers are hints, since each reader can have a different layout.
struct ReadingPlace {
  uint16_t section = 0, page = 0;
  uint32_t anchor = 0;
  bool operator==(const ReadingPlace& other) const {
    return section == other.section && anchor == other.anchor;
  }
};
struct ReadingState {
  static constexpr uint8_t Articles = 1, Progress = 2;
  enum Decision { Undecided, Classic, Relay };
  struct Conflict {
    char kind = 0, title[192]{};
    uint8_t hash[32]{};
    uint32_t revision = 0, extent = 0;
    ReadingPlace local, remote;
    Decision decision = Undecided;
    bool matches(char type, const uint8_t* digest, uint32_t current, ReadingPlace here,
                 ReadingPlace there) const {
      return kind == type && revision == current && !memcmp(hash, digest, 32) && local == here &&
             remote == there;
    }
  } conflict;
  // Last successful full comparison, separate from delivery or Bluetooth.
  char checked[24]{};
  uint8_t consent = 0;
  const char* result = nullptr;
};
}  // namespace core
