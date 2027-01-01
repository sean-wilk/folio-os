#pragma once
#include "BookJobs.h"
#include "PhonePacket.h"

namespace core {
// Card setup may include private Wi-Fi. Bluetooth setup must never include it.
struct RelayConfig {
  static constexpr const char* Path = "/Folio/relay.json";
  char origin[262]{}, token[65]{};
  uint8_t key[32]{};
  NetworkKey wifi;
  static constexpr const char* Hex = "0123456789abcdef";

  template <size_t N>
  static bool copy(folio::Value field, char (&dst)[N]) {
    auto s = field.as<JsonString>();
    if (!s || s.size() >= N || strlen(s.c_str()) != s.size()) return false;
    memcpy(dst, s.c_str(), s.size() + 1);
    return true;
  }
  bool validOrigin() const {
    if (strncmp(origin, "https://", 8)) return false;
    const char* host = origin + 8;
    if (!strchr(host, '.')) return false;
    for (;;) {
      auto n = strspn(host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-");
      if (!n || n > 63 || *host == '-' || host[n - 1] == '-') return false;
      if (!host[n]) return n >= 2 && isalpha(host[n - 1]);
      if (host[n] != '.') return false;
      host += n + 1;
    }
  }
  bool load() {
    folio::Packet doc;
    if (!doc.file(Path, 1024)) return false;
    return decode(doc.root(), true);
  }
  bool fromPhone(const uint8_t* bytes, unsigned n) {
    folio::Packet doc;
    return bytes && n && n <= 512 && doc.parse(reinterpret_cast<const char*>(bytes), n) &&
           decode(doc.root(), false);
  }
  bool decode(folio::Value v, bool card) {
    char secret[65]{};
    if (!copy(v["origin"], origin) || !validOrigin() || !copy(v["token"], token) || !BookJob::hex(token) ||
        !copy(v["key"], secret) || !BookJob::hex(secret) || !strcmp(secret, token))
      return false;
    for (unsigned i = 0; i < 32; i++)
      key[i] = (strchr(Hex, secret[2 * i]) - Hex) * 16 + (strchr(Hex, secret[2 * i + 1]) - Hex);
    wifi = {};
    if (v.size() == 3) return true;
    strcpy(wifi.token, "books");
    return card && v.size() == 5 && copy(v["ssid"], wifi.ssid) && copy(v["password"], wifi.password) &&
           wifi.valid();
  }
};

// A validated link is separate from Wi-Fi and phone policy. The active slot
// moves only after reading all bytes back, so an interrupted replacement
// cannot silently activate a partial credential.
struct RelayLink {
  static constexpr const char* Active = "relay-slot";
  static constexpr const char* Pause = "relay-pause";
  static constexpr const char* slot(unsigned i) { return i == 1 ? "relay-one" : "relay-two"; }
  struct Scratch {
    uint8_t data[512];
    ~Scratch() {
      volatile uint8_t* p = data;
      for (unsigned i = 0; i < sizeof(data); i++) p[i] = 0;
    }
  };
  template <class Store>
  static unsigned active(Store& store) {
    return store.isKey(Active) ? store.getUChar(Active, 255) : 0;
  }
  template <class Store>
  static bool load(Store& store, RelayConfig& cfg) {
    const unsigned i = active(store);
    if (!i || i > 2) return false;
    Scratch tmp;
    auto n = store.getBytesLength(slot(i));
    return n && n <= sizeof(tmp.data) && store.getBytes(slot(i), tmp.data, n) == n &&
           cfg.fromPhone(tmp.data, n);
  }
  template <class Store>
  static bool paused(Store& store) {
    return store.isKey(Pause) && store.getUChar(Pause, 1) != 0;
  }
  template <class Store>
  static bool pause(Store& store, bool stop) {
    return store.putUChar(Pause, stop) == 1 && store.getUChar(Pause, 255) == unsigned(stop);
  }
  template <class Store>
  static bool forget(Store& store) {
    if (!pause(store, true)) return false;
    for (const auto key : {slot(1), slot(2), Active})
      if (store.isKey(key) && (!store.remove(key) || store.isKey(key))) return false;
    return true;
  }
  template <class Store>
  static bool save(Store& store, const PhonePacket& packet, RelayConfig& cfg) {
    RelayConfig next;
    const auto n = packet.length;
    const auto* bytes = packet.bytes.get();
    if (packet.kind != 'G' || !packet.complete() || !next.fromPhone(bytes, n)) return false;
    const auto old = active(store);
    if (old > 2) return false;
    const unsigned dest = old == 1 ? 2 : 1;
    Scratch tmp;
    const char* key = slot(dest);
    if (store.putBytes(key, bytes, n) != n || store.getBytes(key, tmp.data, n) != n ||
        memcmp(bytes, tmp.data, n)) {
      store.remove(key);
      return false;
    }
    if (store.putUChar(Active, dest) != 1 || active(store) != dest) {
      // A readback error can follow a successful commit. Restore the pointer
      // first. If rollback cannot be verified, keep both complete copies.
      if (old)
        store.putUChar(Active, old);
      else if (store.isKey(Active))
        store.remove(Active);
      if (active(store) == old) store.remove(key);
      return false;
    }
    if (old == 1 || old == 2) store.remove(slot(old));
    cfg = next;
    return true;
  }
};

struct RelayReview {
  static constexpr uint32_t Limit = 45000;
  char host[254]{};
  bool pending = false, displayed = false;
  uint32_t since = 0, painted = 0;
  // An authenticated, bonded manual connection must own the clock exchange.
  static bool permitted(bool secure, bool bonded, bool foreground, bool clockAccepted, bool samePeer) {
    return secure && bonded && foreground && clockAccepted && samePeer;
  }
  bool present(const PhonePacket& packet, uint32_t now) {
    RelayConfig next;
    if (pending || packet.kind != 'G' || !packet.complete() ||
        !next.fromPhone(packet.bytes.get(), packet.length))
      return false;
    strcpy(host, next.origin + 8);
    since = now;
    pending = true;
    displayed = false;
    return true;
  }
  void shown(uint32_t now) {
    if (pending && !displayed) {
      painted = now;
      displayed = true;
    }
  }
  bool expired(uint32_t now) const { return now - since >= Limit; }
  bool accepts(uint32_t press) const {
    return pending && displayed && int32_t(press - painted) > 0 && !expired(press);
  }
  template <class Store>
  const char* decide(Store& store, RelayConfig& cfg, PhonePacket& packet, bool approve, bool trusted,
                     uint32_t now) {
    const bool consent = approve && trusted && pending && displayed && !expired(now);
    const bool saved = consent && RelayLink::save(store, packet, cfg);
    *this = {};
    packet.reset();
    return saved ? "relay" : consent ? "failed" : "declined";
  }
};
}  // namespace core
