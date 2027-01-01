#pragma once
#include "Activation.h"
#include "RelayPull.h"
#include <atomic>

namespace core {
// A foreground-only request. The Wi-Fi worker publishes the public code,
// then the proposal, once and in order. Only the input loop may persist it.
struct ActivationTask {
  enum Stage { Starting, Scanning, Reviewing };
  enum Decision { Pending, Cancelled, Declined, Saved, WriteFailed, Expired };
  static constexpr const char* Expiry = "This code expired. Choose Retry to get a new one.";
  std::atomic<Stage> stage{Starting};
  std::atomic<Decision> decision{Pending};
  uint32_t since = 0, closingAt = 0;
  ActivationCode code;
  char comparison[7]{};
  PhonePacket packet;
  BookMode initialBooks = BookMode::Unknown;
  const char* error = "Could not join Wi-Fi. Open Menu > Wi-Fi to choose a network.";
  bool acknowledged = false;

  ~ActivationTask() { packet.reset(); }
  bool expired(uint32_t now) const { return now - since >= Activation::Lifetime; }

  template <class Store>
  Decision approve(Store& store, RelayConfig& config, const Activation& ui, uint32_t now) {
    if (stage.load() != Reviewing || decision.load() != Pending || !ui.accepts(now) || ui.since != since ||
        strcmp(ui.comparison, comparison) || ui.books != initialBooks || expired(now))
      return Declined;
    bool saved = RelayLink::save(store, packet, config);
    packet.reset();
    return saved ? Saved : WriteFailed;
  }

 private:
  bool reuse = false;
  template <class Link>
  int post(Link& link, const char* secret, const char* path, const char* body, folio::Packet* reply) {
    RelayLink::Scratch wire;
    auto* header = reinterpret_cast<char*>(wire.data);
    int n = snprintf(header, sizeof(wire.data),
                     "POST /v1/activation/%s HTTP/1.1\r\nHost: %s\r\nAuthorization: Bearer %s\r\n"
                     "Content-Type: application/json\r\nContent-Length: %u\r\nConnection: keep-alive\r\n\r\n",
                     path, Activation::Host, secret, unsigned(strlen(body)));
    bool shared = reuse;
    reuse = false;
    if (n <= 0 || unsigned(n) >= sizeof(wire.data) || !link.send(Activation::Host, header, n, shared) ||
        !link.write(reinterpret_cast<const uint8_t*>(body), strlen(body)))
      return 0;
    RelayResponse response;
    int status = response.headers([&](uint8_t* out, unsigned size) { return link.read(out, size); });
    if (status == 200) {
      if (!strcmp(path, "poll") && response.policy.valid() && response.policy.revision == 1 &&
          response.policy.ceiling == response.policy.mode)
        initialBooks = response.policy.mode;
      char json[1260];
      if (!reply || response.length > sizeof(json) ||
          !link.read(reinterpret_cast<uint8_t*>(json), response.length) ||
          !reply->parse(json, response.length))
        return -1;
    }
    reuse = response.reusable && (status == 200 || status == 204);
    return status;
  }

  template <class Crypto>
  bool propose(Crypto& crypto, folio::Value root) {
    auto box = root["box"].as<JsonString>();
    if (root.size() != 1 || !box || box.size() > 1210 || box.size() != strlen(box.c_str())) return false;
    RelayLink::Scratch plain;
    size_t size = 0;
    RelayConfig next;
    if (!crypto.open(box.c_str(), Activation::Origin, plain.data, sizeof(plain.data), size) ||
        !next.fromPhone(plain.data, size) || strcmp(next.origin, Activation::Origin))
      return false;
    packet.bytes = HalMemory::allocatePsram(size);
    if (!packet.bytes) return false;
    memcpy(packet.bytes.get(), plain.data, size);
    packet.kind = 'G';
    packet.length = packet.received = size;
    memcpy(comparison, crypto.comparison(), sizeof(comparison));
    return true;
  }

 public:
  template <class Crypto, class Link, class Clock, class Encode>
  void run(Crypto& crypto, Link& link, Clock& clock, Encode encode) {
    error = "Could not prepare sign-in on the Classic. Restart and retry.";
    if (decision.load() != Pending || !crypto.begin()) return;
    char body[160];
    snprintf(body, sizeof(body), "{\"publicKey\":\"%s\"}", crypto.publicKey());
    since = clock.now();
    {
      folio::Packet response;
      int status = post(link, crypto.pollSecret(), "start", body, &response);
      if (!status) {
        error = link.memoryFailure() ? "Low memory on Classic. Restart and retry sign-in."
                                     : "Wi-Fi joined. Could not reach Folio securely. Try another network.";
        return;
      }
      if (status == 429) {
        error = "Too many requests. Wait a few minutes before trying again.";
        return;
      }
      error = status >= 500 ? "Folio is unavailable. Try again later."
                            : "Could not verify the reply from Folio. Retry sign-in.";
      auto root = response.root();
      if (status != 200 || root.size() != 2 || !folio::number(root["expiresIn"], 300, 300) ||
          !RelayConfig::copy(root["code"], code.manual) || strcmp(code.manual, crypto.code()))
        return;
    }
    char url[106];
    snprintf(url, sizeof(url), "%s/link#%s", Activation::Origin, crypto.fingerprint());
    encode(code, url);  // Manual entry still works if QR generation runs out of memory.
    stage.store(Scanning);
    snprintf(body, sizeof(body), "{\"code\":\"%s\"}", code.manual);
    unsigned missed = 0;
    while (decision.load() == Pending) {
      auto last = clock.now();
      while (decision.load() == Pending && clock.now() - last < 3000 && !expired(clock.now())) clock.wait();
      if (decision.load() != Pending) break;
      if (expired(clock.now())) {
        error = Expiry;
        return;
      }
      folio::Packet response;
      const int status = post(link, crypto.pollSecret(), "poll", body, &response);
      if (decision.load() != Pending) break;
      if (status == 204) {
        missed = 0;
        continue;
      }
      // Keep-alive sockets may expire while the browser is being opened.
      if (!status && ++missed < 3) continue;
      if (status != 200) {
        error = status == 404   ? "This code is no longer active. Retry for a new code."
                : status == 429 ? "Too many checks. Wait a few minutes before retrying."
                                : "Lost contact with Folio. Check Wi-Fi and retry.";
        return;
      }
      if (!propose(crypto, response.root())) {
        error = "Could not verify this link. Start again from your own library.";
        break;
      }
      stage.store(Reviewing);
      // The foreground checks the deadline, including just before saving.
      // Do not free the proposal or expire it in the middle of a flash write.
      while (decision.load() == Pending) clock.wait();
      break;
    }
    const auto result = decision.load();
    const char* value = result == Saved                            ? "linked"
                        : result == Cancelled || result == Expired ? "cancelled"
                                                                   : "declined";
    snprintf(body, sizeof(body), "{\"code\":\"%s\",\"result\":\"%s\"}", code.manual, value);
    // A human comparison can outlast the HTTP server's idle socket timeout.
    reuse = false;
    acknowledged = post(link, crypto.pollSecret(), "finish", body, nullptr) == 204;
  }
};
}  // namespace core
