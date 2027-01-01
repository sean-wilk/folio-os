#pragma once
#include <cstdint>

namespace core {
// Clocked by USB host frames, independently of whether a serial terminal is open.
// Keep a brief signal dropout from repainting the screen or starting sleep.
class Idle {
  static constexpr uint32_t Timeout = 5 * 60 * 1000;
  uint32_t lastActivity = 0, changedAt = 0;
  bool raw = false, host = false;

 public:
  void begin(uint32_t now, bool connected) {
    lastActivity = changedAt = now;
    raw = host = connected;
  }
  void activity(uint32_t now) { lastActivity = now; }
  void sample(uint32_t now, bool connected) {
    if (raw != connected) {
      raw = connected;
      changedAt = now;
    }
    if (raw != host && now - changedAt >= (raw ? 250u : 2000u)) {
      host = raw;
      activity(now);
    }
  }
  bool usb() const { return host; }
  bool shouldSleep(uint32_t now) const { return !host && !raw && now - lastActivity >= Timeout; }
};
}  // namespace core
