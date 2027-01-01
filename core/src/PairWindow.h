#pragma once
#include <cstdint>
namespace core {
// One explicit pairing window. A failed link can retry with fresh codes, but
// cannot keep advertising forever by repeatedly connecting and dropping.
struct PairWindow {
  enum class Phase : uint8_t { Waiting, Connecting, Verify, Compare, Ready, Lost, Failed, Restarting };
  // Discovery may finish before or after the Android pairing UI appears.
  // A failed attempt may be followed by an OS retry on the same connection.
  static constexpr bool secure(bool encrypted, bool authenticated, unsigned keySize) {
    return encrypted && authenticated && keySize == 16;
  }
  static constexpr Phase onDisplay(Phase current) {
    return current == Phase::Connecting || current == Phase::Failed ? Phase::Verify : current;
  }
  static constexpr Phase onRead(Phase current, bool verified) {
    return verified && current != Phase::Ready && current != Phase::Lost ? Phase::Compare : current;
  }
  uint32_t opened = 0, retryAt = 0;
  unsigned attempts = 0;
  void begin(uint32_t now) {
    opened = now;
    attempts = 0;
  }
  bool expired(uint32_t now) const { return now - opened >= 180000; }
  bool restart(uint32_t now) {
    retryAt = now;
    return !expired(now) && ++attempts <= 3;
  }
  bool settled(uint32_t now) const { return now - retryAt >= 350; }
  bool stuck(uint32_t now) const { return now - retryAt > 5000; }
};
}  // namespace core
