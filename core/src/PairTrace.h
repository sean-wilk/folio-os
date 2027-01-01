#pragma once
#include <cstdint>
#include <cstdio>
#include <mutex>

namespace core {
// Callback producers never print, allocate or wait for a USB host. Only event
// names and stack status values are permitted. Never enqueue a phone address,
// characteristic contents, a passkey, a phone check or a network setting.
class PairTrace {
 public:
  enum class Event : uint8_t {
    Listener,
    Advertising,
    Connected,
    Mtu,
    PairAction,
    DisplayRequested,
    Encryption,
    LinkFlags,
    Authenticated,
    Unverified,
    PhoneCheck,
    ReadDenied,
    WriteDenied,
    Receiving,
    InvalidFrame,
    ClockSaved,
    SyncSaved,
    SettingsSaved,
    SaveFailed,
    Disconnect,
    LinkLost,
    Retry,
    Close,
    Timeout,
    Unavailable,
    AppSaved,
    AgentSaved,
    ClipSaved,
    DownloadRead,
    Overflow
  };
  struct Record {
    uint32_t at;
    Event event;
    int status;
    void format(char* text, unsigned capacity) const {
      static constexpr const char* labels[] = {
          "listener",     "advertising", "connected",     "mtu",         "pair_action",   "display_requested",
          "encryption",   "link_flags",  "authenticated", "unverified",  "phone_check",   "read_denied",
          "write_denied", "receiving",   "invalid_frame", "clock_saved", "sync_saved",    "settings_saved",
          "save_failed",  "disconnect",  "link_lost",     "retry",       "close",         "timeout",
          "unavailable",  "app_saved",   "agent_saved",   "clip_saved",  "download_read", "overflow"};
      static_assert(sizeof(labels) / sizeof(*labels) == unsigned(Event::Overflow) + 1);
      std::snprintf(text, capacity, "BLE t=%u event=%s value=%d", unsigned(at), labels[unsigned(event)],
                    status);
    }
  };
  static constexpr unsigned capacity = 32;

  void push(uint32_t at, Event event, int value = 0) {
    std::lock_guard<std::mutex> lock(mutex);
    if (count == capacity) {
      ++dropped;
      lastDrop = at;
      return;
    }
    records[(first + count++) % capacity] = {at, event, value};
  }
  bool pop(Record& next) {
    std::lock_guard<std::mutex> lock(mutex);
    if (!count) return false;
    next = records[first];
    first = (first + 1) % capacity;
    --count;
    if (dropped) {
      records[(first + count++) % capacity] = {lastDrop, Event::Overflow, int(dropped)};
      dropped = 0;
    }
    return true;
  }

 private:
  std::mutex mutex;
  Record records[capacity]{};
  unsigned first = 0, count = 0, dropped = 0;
  uint32_t lastDrop = 0;
};
}  // namespace core
